import CMavsdk

/// The kind of component this MAVSDK instance presents itself as.
public enum ComponentType: UInt32, Sendable, CaseIterable {
    case autopilot = 0
    case groundStation = 1
    case companionComputer = 2
    case camera = 3
    case gimbal = 4
    case remoteID = 5
    case custom = 6

    init(_ c: mavsdk_component_type_t) {
        self = ComponentType(rawValue: c.rawValue) ?? .custom
    }

    var cValue: mavsdk_component_type_t {
        mavsdk_component_type_t(rawValue)
    }
}

/// Whether messages arriving on one connection are forwarded to the others.
public enum ForwardingOption: UInt32, Sendable, CaseIterable {
    case off = 0
    case on = 1

    var cValue: mavsdk_forwarding_option_t {
        mavsdk_forwarding_option_t(rawValue)
    }
}

/// Outcome of adding a connection.
public enum ConnectionResult: UInt32, Sendable, CaseIterable {
    case success = 0
    case timeout = 1
    case socketError = 2
    case bindError = 3
    case socketConnectionError = 4
    case connectionError = 5
    case notImplemented = 6
    case systemNotConnected = 7
    case systemBusy = 8
    case commandDenied = 9
    case destinationIPUnknown = 10
    case connectionsExhausted = 11
    case connectionURLInvalid = 12
    case baudrateUnknown = 13

    init(_ c: mavsdk_connection_result_t) {
        self = ConnectionResult(rawValue: c.rawValue) ?? .connectionError
    }
}

/// The autopilot firmware a system is running.
public enum Autopilot: UInt32, Sendable, CaseIterable {
    case unknown = 0
    case px4 = 1
    case ardupilot = 2
    case generic = 3

    init(_ c: mavsdk_autopilot_t) {
        self = Autopilot(rawValue: c.rawValue) ?? .unknown
    }
}

/// The airframe class of a system.
public enum Vehicle: UInt32, Sendable, CaseIterable {
    case unknown = 0
    case generic = 1
    case fixedWing = 2
    case multicopter = 3
    case rover = 4
    case submarine = 5

    init(_ c: mavsdk_vehicle_t) {
        self = Vehicle(rawValue: c.rawValue) ?? .unknown
    }
}
