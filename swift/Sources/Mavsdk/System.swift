import CMavsdk
import Foundation

/// A MAVLink system, typically a drone.
///
/// Plugins are properties. They are created on first use and live as long as the
/// ``Mavsdk`` they belong to, so what one `drone.offboard` sets is still there
/// for the next one:
///
/// ```swift
/// try drone.offboard.setVelocityNed(velocityNedYaw: .init())
/// try await drone.offboard.start()
/// ```
public struct System: Sendable, Hashable {
    let handle: NativeHandle<mavsdk_system_t>
    let mavsdk: Mavsdk

    public static func == (lhs: System, rhs: System) -> Bool {
        lhs.handle === rhs.handle
    }

    public func hash(into hasher: inout Hasher) {
        hasher.combine(ObjectIdentifier(handle))
    }

    // MARK: - Queries

    // Once the `Mavsdk` is closed, these answer as for a system that was never
    // connected.

    public var hasAutopilot: Bool {
        handle.use { mavsdk_system_has_autopilot($0) } ?? false
    }

    public var isStandalone: Bool {
        handle.use { mavsdk_system_is_standalone($0) } ?? false
    }

    /// Whether the system has a camera. Pass `nil` to ask about any camera.
    public func hasCamera(id: Int32? = nil) -> Bool {
        handle.use { mavsdk_system_has_camera($0, id ?? -1) } ?? false
    }

    public var hasGimbal: Bool {
        handle.use { mavsdk_system_has_gimbal($0) } ?? false
    }

    public var isConnected: Bool {
        handle.use { mavsdk_system_is_connected($0) } ?? false
    }

    public var systemID: UInt32 {
        handle.use { mavsdk_system_get_system_id($0) } ?? 0
    }

    public var componentIDs: [UInt8] {
        handle.use { raw in
            var count = 0
            guard let ids = mavsdk_system_component_ids(raw, &count) else { return [] }
            defer { mavsdk_system_free_component_ids(ids) }
            return Array(UnsafeBufferPointer(start: ids, count: count))
        } ?? []
    }

    public var autopilotType: Autopilot {
        handle.use { Autopilot(mavsdk_system_autopilot_type($0)) } ?? .unknown
    }

    public var vehicleType: Vehicle {
        handle.use { Vehicle(mavsdk_system_vehicle_type($0)) } ?? .unknown
    }

    // MARK: - Time synchronisation

    public func enableTimesync() {
        handle.use { mavsdk_system_enable_timesync($0) }
    }

    /// The state of the time synchronisation, see ``enableTimesync()``.
    public func currentTimesyncStatus() -> TimesyncStatus {
        handle.use { TimesyncStatus(mavsdk_system_timesync_status($0)) } ?? TimesyncStatus()
    }

    /// The state of the time synchronisation, for every answer of the system and
    /// when it disconnects.
    public var timesyncStatus: AsyncStream<TimesyncStatus> {
        handle.stream(keepingAlive: mavsdk) { raw, userData in
            let subscription = mavsdk_system_subscribe_timesync_status(
                raw,
                { status, userData in StreamBox.yield(userData, TimesyncStatus(status)) },
                userData
            )
            return { mavsdk_system_unsubscribe_timesync_status($0, subscription) }
        }
    }

    // MARK: - Subscriptions

    /// Connection state, emitted whenever it changes.
    public var connectionState: AsyncStream<Bool> {
        handle.stream(keepingAlive: mavsdk) { raw, userData in
            let subscription = mavsdk_system_subscribe_is_connected(
                raw,
                { isConnected, userData in StreamBox.yield(userData, isConnected) },
                userData
            )
            return { mavsdk_system_unsubscribe_is_connected($0, subscription) }
        }
    }

    /// Components as they are discovered.
    public var discoveredComponents: AsyncStream<ComponentType> {
        handle.stream(keepingAlive: mavsdk) { raw, userData in
            let subscription = mavsdk_system_subscribe_component_discovered(
                raw,
                { type, userData in StreamBox.yield(userData, ComponentType(type)) },
                userData
            )
            return { mavsdk_system_unsubscribe_component_discovered($0, subscription) }
        }
    }

    /// Components as they are discovered, with their component ID.
    public var discoveredComponentsWithID: AsyncStream<(ComponentType, UInt8)> {
        handle.stream(keepingAlive: mavsdk) { raw, userData in
            let subscription = mavsdk_system_subscribe_component_discovered_id(
                raw,
                { type, id, userData in StreamBox.yield(userData, (ComponentType(type), id)) },
                userData
            )
            return { mavsdk_system_unsubscribe_component_discovered_id($0, subscription) }
        }
    }
}

/// The state of the time synchronisation with a ``System``.
///
/// The time of the autopilot is the local time plus `offsetNs`.
public struct TimesyncStatus: Sendable, Equatable {
    public var synced = false
    public var offsetNs: Int64 = 0
    public var rttNs: Int64 = 0

    public init() {}

    init(_ c: mavsdk_timesync_status_t) {
        synced = c.synced
        offsetNs = c.offset_ns
        rttNs = c.rtt_ns
    }
}

/// A server-side component, used by the `*Server` plugins to answer requests
/// rather than send them.
///
/// As for ``System``, its plugins live as long as the ``Mavsdk``.
public struct ServerComponent: Sendable, Hashable {
    let handle: NativeHandle<mavsdk_server_component_t>
    let mavsdk: Mavsdk

    public static func == (lhs: ServerComponent, rhs: ServerComponent) -> Bool {
        lhs.handle === rhs.handle
    }

    public func hash(into hasher: inout Hasher) {
        hasher.combine(ObjectIdentifier(handle))
    }
}
