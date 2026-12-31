import CMavsdk

/// Identity this MAVSDK instance announces on the MAVLink network.
///
/// Most applications want ``init(componentType:)``; the manual initialiser is
/// for the rarer case of pinning a specific system and component ID.
public final class Configuration: @unchecked Sendable {
    let handle: mavsdk_configuration_t

    public init(componentType: ComponentType) {
        handle = mavsdk_configuration_create_with_component_type(componentType.cValue)
    }

    public init(systemID: UInt32, componentID: UInt8, alwaysSendHeartbeats: Bool) {
        handle = mavsdk_configuration_create_manual(
            systemID,
            componentID,
            alwaysSendHeartbeats ? 1 : 0
        )
    }

    deinit {
        mavsdk_configuration_destroy(handle)
    }

    public var systemID: UInt32 {
        get { mavsdk_configuration_get_system_id(handle) }
        set { mavsdk_configuration_set_system_id(handle, newValue) }
    }

    public var componentID: UInt8 {
        get { mavsdk_configuration_get_component_id(handle) }
        set { mavsdk_configuration_set_component_id(handle, newValue) }
    }

    public var alwaysSendHeartbeats: Bool {
        get { mavsdk_configuration_get_always_send_heartbeats(handle) != 0 }
        set { mavsdk_configuration_set_always_send_heartbeats(handle, newValue ? 1 : 0) }
    }

    public var componentType: ComponentType {
        get { ComponentType(mavsdk_configuration_get_component_type(handle)) }
        set { mavsdk_configuration_set_component_type(handle, newValue.cValue) }
    }

    public var mavType: UInt8 {
        get { mavsdk_configuration_get_mav_type(handle) }
        set { mavsdk_configuration_set_mav_type(handle, newValue) }
    }
}
