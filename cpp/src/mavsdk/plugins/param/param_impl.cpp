#include <functional>
#include <limits>
#include "param_impl.hpp"
#include "system.hpp"
#include "unused.hpp"

namespace mavsdk {

ParamImpl::ParamImpl(System& system) : PluginImplBase(system)
{
    _system_impl->register_plugin(this);
}

ParamImpl::ParamImpl(std::shared_ptr<System> system) : PluginImplBase(std::move(system))
{
    _system_impl->register_plugin(this);
}

ParamImpl::~ParamImpl()
{
    _system_impl->unregister_plugin(this);
}

void ParamImpl::init() {}

void ParamImpl::deinit() {}

void ParamImpl::enable() {}

void ParamImpl::disable() {}

std::pair<Param::Result, int32_t> ParamImpl::get_param_int(const std::string& name)
{
    std::pair<MavlinkParameterClient::Result, int32_t> result = _system_impl->get_param_int(
        name, _component_id, _protocol_version == Param::ProtocolVersion::Ext);
    return std::make_pair<>(
        result_from_mavlink_parameter_client_result(result.first), result.second);
}

Param::Result ParamImpl::set_param_int(const std::string& name, int32_t value)
{
    MavlinkParameterClient::Result result = _system_impl->set_param_int(
        name, value, _component_id, _protocol_version == Param::ProtocolVersion::Ext);
    return result_from_mavlink_parameter_client_result(result);
}

std::pair<Param::Result, float> ParamImpl::get_param_float(const std::string& name)
{
    std::pair<MavlinkParameterClient::Result, float> result = _system_impl->get_param_float(
        name, _component_id, _protocol_version == Param::ProtocolVersion::Ext);
    return std::make_pair<>(
        result_from_mavlink_parameter_client_result(result.first), result.second);
}

Param::Result ParamImpl::set_param_float(const std::string& name, float value)
{
    MavlinkParameterClient::Result result = _system_impl->set_param_float(
        name, value, _component_id, _protocol_version == Param::ProtocolVersion::Ext);
    return result_from_mavlink_parameter_client_result(result);
}

std::pair<Param::Result, std::string> ParamImpl::get_param_custom(const std::string& name)
{
    auto result = _system_impl->get_param_custom(name, _component_id);
    return std::make_pair<>(
        result_from_mavlink_parameter_client_result(result.first), result.second);
}

Param::Result ParamImpl::set_param_custom(const std::string& name, const std::string& value)
{
    auto result = _system_impl->set_param_custom(name, value, _component_id);
    return result_from_mavlink_parameter_client_result(result);
}

Param::AllParams ParamImpl::get_all_params()
{
    auto tmp = _system_impl->get_all_params(
        _component_id, _protocol_version == Param::ProtocolVersion::Ext);

    if (tmp.first != MavlinkParameterClient::Result::Success) {
        return {};
    }

    const auto& defaults = tmp.second.defaults;

    Param::AllParams res{};
    for (auto const& [name, value] : tmp.second.values) {
        const auto it = defaults.find(name);
        const ParamValue* default_value = (it != defaults.end()) ? &it->second : nullptr;

        if (value.is<float>()) {
            Param::FloatParam tmp_param;
            tmp_param.name = name;
            tmp_param.value = value.get<float>();
            if (default_value && default_value->is<float>()) {
                tmp_param.default_value = default_value->get<float>();
                tmp_param.has_default_value = true;
            }
            res.float_params.push_back(tmp_param);
        } else if (value.is<int32_t>() || value.is<int16_t>() || value.is<int8_t>()) {
            Param::IntParam tmp_param;
            tmp_param.name = name;
            tmp_param.value = value.get_int().value();
            if (default_value && (default_value->is<int32_t>() || default_value->is<int16_t>() ||
                                  default_value->is<int8_t>())) {
                tmp_param.default_value = default_value->get_int().value();
                tmp_param.has_default_value = true;
            }
            res.int_params.push_back(tmp_param);
        } else if (value.is<std::string>()) {
            Param::CustomParam tmp_param;
            tmp_param.name = name;
            tmp_param.value = value.get<std::string>();
            res.custom_params.push_back(tmp_param);
        }
    }

    return res;
}

Param::Result
ParamImpl::select_component(int32_t component_id, Param::ProtocolVersion protocol_version)
{
    if (component_id < 0 || component_id > std::numeric_limits<uint8_t>::max()) {
        return Param::Result::ComponentNotFound;
    }

    _component_id = static_cast<uint8_t>(component_id);
    _protocol_version = protocol_version;
    return Param::Result::Success;
}

Param::Result ParamImpl::clear_cache()
{
    _system_impl->clear_param_cache(
        _component_id, _protocol_version == Param::ProtocolVersion::Ext);
    return Param::Result::Success;
}

Param::Result
ParamImpl::result_from_mavlink_parameter_client_result(MavlinkParameterClient::Result result)
{
    switch (result) {
        case MavlinkParameterClient::Result::Success:
            return Param::Result::Success;
        case MavlinkParameterClient::Result::Timeout:
            return Param::Result::Timeout;
        case MavlinkParameterClient::Result::ConnectionError:
            return Param::Result::ConnectionError;
        case MavlinkParameterClient::Result::WrongType:
            return Param::Result::WrongType;
        case MavlinkParameterClient::Result::ParamNameTooLong:
            return Param::Result::ParamNameTooLong;
        case MavlinkParameterClient::Result::NotFound:
            LogWarn("NotFound");
            return Param::Result::Unknown; // TODO fix - no corresponding proto Result yet
        case MavlinkParameterClient::Result::ValueUnsupported:
            LogWarn("ValueUnsupported");
            return Param::Result::Unknown; // TODO fix - no corresponding proto Result yet
        case MavlinkParameterClient::Result::Failed:
            return Param::Result::Failed;
        case MavlinkParameterClient::Result::ParamValueTooLong:
            return Param::Result::ParamValueTooLong;
        case MavlinkParameterClient::Result::StringTypeUnsupported:
            LogWarn("StringTypeUnsupported");
            return Param::Result::Unknown; // TODO fix - no corresponding proto Result yet
        case MavlinkParameterClient::Result::InconsistentData:
            LogWarn("InconsistentData");
            return Param::Result::Unknown; // TODO fix - no corresponding proto Result yet
        case MavlinkParameterClient::Result::UnknownError:
            return Param::Result::Unknown;
        // New PARAM_ERROR codes
        case MavlinkParameterClient::Result::DoesNotExist:
            return Param::Result::DoesNotExist;
        case MavlinkParameterClient::Result::ValueOutOfRange:
            return Param::Result::ValueOutOfRange;
        case MavlinkParameterClient::Result::PermissionDenied:
            return Param::Result::PermissionDenied;
        case MavlinkParameterClient::Result::ComponentNotFound:
            return Param::Result::ComponentNotFound;
        case MavlinkParameterClient::Result::ReadOnly:
            return Param::Result::ReadOnly;
        case MavlinkParameterClient::Result::TypeUnsupported:
            return Param::Result::TypeUnsupported;
        case MavlinkParameterClient::Result::TypeMismatch:
            return Param::Result::TypeMismatch;
        case MavlinkParameterClient::Result::ReadFail:
            return Param::Result::ReadFail;
        default:
            LogErr("Unknown param error{}", (int)result);
            return Param::Result::Unknown;
    }
}

} // namespace mavsdk
