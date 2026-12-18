//
// Example demonstrating how to configure Open Drone ID (Remote ID)
// operator details and monitor arming readiness.
//

#include <chrono>
#include <iostream>
#include <mavsdk/mavsdk.hpp>
#include <mavsdk/plugins/remote_id/remote_id.hpp>
#include <string>
#include <thread>

using namespace mavsdk;
using std::chrono::seconds;
using std::this_thread::sleep_for;

void usage(const std::string& bin_name)
{
    std::cerr << "Usage : " << bin_name << " <connection_url> <operator_id>\n"
              << "Connection URL format should be :\n"
              << " For TCP server: tcpin://<our_ip>:<port>\n"
              << " For TCP client: tcpout://<remote_ip>:<port>\n"
              << " For UDP server: udpin://<our_ip>:<port>\n"
              << " For UDP client: udpout://<remote_ip>:<port>\n"
              << " For Serial : serial://</path/to/serial/dev>:<baudrate>\n"
              << "For example: " << bin_name << " udpin://0.0.0.0:14540 FIN87astrdge12k8\n";
}

int main(int argc, char** argv)
{
    if (argc != 3) {
        usage(argv[0]);
        return 1;
    }

    Mavsdk mavsdk{Mavsdk::Configuration{ComponentType::GroundStation}};
    const ConnectionResult connection_result = mavsdk.add_any_connection(argv[1]);
    if (connection_result != ConnectionResult::Success) {
        std::cerr << "Connection failed: " << connection_result << '\n';
        return 1;
    }

    auto system = mavsdk.first_autopilot(3.0);
    if (!system) {
        std::cerr << "Timed out waiting for system\n";
        return 1;
    }

    auto remote_id = RemoteId{system.value()};

    auto handle = remote_id.subscribe_arm_status([](RemoteId::ArmStatusInfo status) {
        std::cout << "Remote ID arm status: " << status.status;
        if (!status.error.empty()) {
            std::cout << " (" << status.error << ')';
        }
        std::cout << '\n';
    });

    RemoteId::OperatorId operator_id{};
    operator_id.operator_id_type = RemoteId::OperatorIdType::Caa;
    operator_id.operator_id = argv[2];
    const auto op_result = remote_id.set_operator_id(operator_id);
    if (op_result != RemoteId::Result::Success) {
        std::cerr << "set_operator_id failed: " << op_result << '\n';
        remote_id.unsubscribe_arm_status(handle);
        return 1;
    }

    RemoteId::OperatorLocation location{};
    location.location_type = RemoteId::OperatorLocationType::LiveGnss;
    location.latitude_deg = 47.397742;
    location.longitude_deg = 8.545594;
    location.altitude_geodetic_m = 488.0f;
    const auto loc_result = remote_id.set_operator_location(location);
    if (loc_result != RemoteId::Result::Success) {
        std::cerr << "set_operator_location failed: " << loc_result << '\n';
        remote_id.unsubscribe_arm_status(handle);
        return 1;
    }

    std::cout << "Streaming Remote ID data (waiting 5 s for arm status updates)...\n";
    sleep_for(seconds(5));

    remote_id.unsubscribe_arm_status(handle);
    return 0;
}
