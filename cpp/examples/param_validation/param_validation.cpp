//
// Example to demonstrate how to check a parameter value against the autopilot's parameter
// metadata before setting it.
//
// The metadata (type, range, allowed values, units, description) is fetched from the autopilot
// with the component metadata plugin, so an invalid value is rejected locally, without a round
// trip to the vehicle. This needs an autopilot that provides component metadata, such as PX4.
//

#include <mavsdk/mavsdk.hpp>
#include <mavsdk/plugins/component_metadata/component_metadata.hpp>
#include <mavsdk/plugins/param/param.hpp>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <iostream>
#include <limits>
#include <optional>
#include <string>

using namespace mavsdk;
using json = nlohmann::json;

void usage(const std::string& bin_name)
{
    std::cerr << "Usage : " << bin_name << " <connection_url> <param name> <value>\n"
              << "Connection URL format should be :\n"
              << " For TCP server: tcpin://<our_ip>:<port>\n"
              << " For TCP client: tcpout://<remote_ip>:<port>\n"
              << " For UDP server: udpin://<our_ip>:<port>\n"
              << " For UDP client: udpout://<remote_ip>:<port>\n"
              << " For Serial : serial://</path/to/serial/dev>:<baudrate>]\n"
              << "For example, to connect to the simulator use URL: udpin://0.0.0.0:14540\n";
}

std::optional<json> fetch_parameter_metadata(ComponentMetadata& component_metadata)
{
    std::promise<void> promise;
    auto future = promise.get_future();
    auto handle = component_metadata.subscribe_metadata_available(
        [&promise](ComponentMetadata::MetadataUpdate update) {
            if (update.type == ComponentMetadata::MetadataType::AllCompleted) {
                promise.set_value();
            }
        });

    std::cout << "Requesting parameter metadata from autopilot...\n";
    component_metadata.request_autopilot_component();

    // The metadata is downloaded via MAVLink FTP (or HTTP), which can take a while.
    const bool completed = future.wait_for(std::chrono::seconds(60)) == std::future_status::ready;
    component_metadata.unsubscribe_metadata_available(handle);
    if (!completed) {
        std::cerr << "Timed out waiting for metadata\n";
        return std::nullopt;
    }

    const auto [result, data] = component_metadata.get_metadata(
        1, // MAV_COMP_ID_AUTOPILOT1
        ComponentMetadata::MetadataType::Parameter);
    if (result != ComponentMetadata::Result::Success) {
        std::cerr << "No parameter metadata available: " << result << '\n';
        return std::nullopt;
    }

    auto metadata = json::parse(data.json_metadata, nullptr, false);
    if (metadata.is_discarded() || !metadata.contains("parameters")) {
        std::cerr << "Could not parse parameter metadata\n";
        return std::nullopt;
    }
    return metadata;
}

std::optional<json> find_parameter(const json& metadata, const std::string& name)
{
    for (const auto& parameter : metadata["parameters"]) {
        if (parameter.value("name", "") == name) {
            return std::optional<json>{std::in_place, parameter};
        }
    }
    return std::nullopt;
}

bool is_float_type(const json& parameter)
{
    const auto type = parameter.value("type", "");
    return type == "Float" || type == "float" || type == "Real32";
}

void print_parameter(const json& parameter)
{
    std::cout << parameter.value("name", "") << ": " << parameter.value("shortDesc", "") << '\n'
              << "  type:    " << parameter.value("type", "?") << '\n';
    if (parameter.contains("units")) {
        std::cout << "  units:   " << parameter["units"].get<std::string>() << '\n';
    }
    if (parameter.contains("default")) {
        std::cout << "  default: " << parameter["default"] << '\n';
    }
    if (parameter.contains("min") || parameter.contains("max")) {
        std::cout << "  range:   " << parameter.value("min", json("-")) << " .. "
                  << parameter.value("max", json("-")) << '\n';
    }
    if (parameter.contains("values")) {
        std::cout << "  values:\n";
        for (const auto& value : parameter["values"]) {
            std::cout << "    " << value["value"] << ": " << value.value("description", "") << '\n';
        }
    }
    if (parameter.contains("bitmask")) {
        std::cout << "  bits:\n";
        for (const auto& bit : parameter["bitmask"]) {
            std::cout << "    " << bit["index"] << ": " << bit.value("description", "") << '\n';
        }
    }
}

// Returns an empty string if the value is valid, otherwise the reason why it is not.
std::string validate(const json& parameter, double value)
{
    if (!std::isfinite(value)) {
        return "value is not a finite number";
    }

    if (!is_float_type(parameter)) {
        if (value != std::floor(value)) {
            return "parameter is an integer";
        }
        if (value < std::numeric_limits<int32_t>::min() ||
            value > std::numeric_limits<int32_t>::max()) {
            return "value does not fit into an int32";
        }
    }

    if (parameter.contains("min") && value < parameter["min"].get<double>()) {
        return "value is below the minimum of " + parameter["min"].dump();
    }
    if (parameter.contains("max") && value > parameter["max"].get<double>()) {
        return "value is above the maximum of " + parameter["max"].dump();
    }

    if (parameter.contains("values")) {
        bool found = false;
        for (const auto& allowed : parameter["values"]) {
            if (allowed["value"].get<double>() == value) {
                found = true;
                break;
            }
        }
        if (!found) {
            return "value is not one of the allowed values";
        }
    }

    if (parameter.contains("bitmask")) {
        uint32_t known_bits = 0;
        for (const auto& bit : parameter["bitmask"]) {
            known_bits |= 1u << bit["index"].get<unsigned>();
        }
        const auto bits = static_cast<uint32_t>(static_cast<int64_t>(value));
        if ((bits & ~known_bits) != 0) {
            return "value sets bits that are not defined";
        }
    }

    return {};
}

int main(int argc, char** argv)
{
    if (argc != 4) {
        usage(argv[0]);
        return 1;
    }

    const std::string name = argv[2];
    const std::string value_str = argv[3];

    char* end = nullptr;
    const double value = std::strtod(value_str.c_str(), &end);
    if (value_str.empty() || *end != '\0') {
        std::cerr << "'" << value_str << "' is not a number\n";
        return 1;
    }

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    ConnectionResult connection_result = mavsdk.add_any_connection(argv[1]);

    if (connection_result != ConnectionResult::Success) {
        std::cerr << "Connection failed: " << connection_result << '\n';
        return 1;
    }

    auto system = mavsdk.first_autopilot(10.0);
    if (!system) {
        std::cerr << "Timed out waiting for system\n";
        return 1;
    }

    auto component_metadata = ComponentMetadata{system.value()};
    const auto metadata = fetch_parameter_metadata(component_metadata);
    if (!metadata) {
        return 1;
    }

    const auto parameter = find_parameter(*metadata, name);
    if (!parameter) {
        std::cerr << "Unknown parameter: " << name << '\n';
        return 1;
    }

    print_parameter(*parameter);

    const auto error = validate(*parameter, value);
    if (!error.empty()) {
        std::cerr << "Not setting " << name << " to " << value_str << ": " << error << '\n';
        return 1;
    }

    // The metadata tells us the type, so there is no need to guess it from the value.
    auto param = Param{system.value()};
    const auto result = is_float_type(*parameter) ?
                            param.set_param_float(name, static_cast<float>(value)) :
                            param.set_param_int(name, static_cast<int32_t>(value));
    if (result != Param::Result::Success) {
        std::cerr << "Setting " << name << " failed: " << result << '\n';
        return 1;
    }

    std::cout << "Set " << name << " to " << value_str << '\n';
    if (parameter->value("rebootRequired", false)) {
        std::cout << "The autopilot needs a reboot for this change to take effect.\n";
    }
    return 0;
}
