import CMavsdk
import Foundation

/// A MAVLink system — typically a drone.
///
/// Plugins are reached as properties, each created on first use and reused
/// afterwards, so `drone.telemetry` refers to the same instance every time and
/// subscriptions taken from it share one underlying MAVSDK plugin:
///
/// ```swift
/// try await drone.action.arm()
/// for await position in drone.telemetry.position { ... }
/// ```
public final class System: @unchecked Sendable {
    let handle: mavsdk_system_t

    /// Keeps the owning instance alive: a system handle is only meaningful for
    /// as long as the `Mavsdk` that produced it exists.
    private let mavsdk: Mavsdk

    private var plugins: [ObjectIdentifier: Weak<AnyObject>] = [:]
    private let pluginLock = NSLock()

    init(handle: mavsdk_system_t, mavsdk: Mavsdk) {
        self.handle = handle
        self.mavsdk = mavsdk
    }

    deinit {
        // Plugins hold a reference back to this system, so by the time deinit
        // runs they have all been released and their handles destroyed.
        mavsdk_system_destroy(handle)
    }

    /// Returns the plugin of the given type, creating it on first access.
    func plugin<Plugin: AnyObject>(_ make: (System) -> Plugin) -> Plugin {
        pluginLock.lock()
        defer { pluginLock.unlock() }

        let key = ObjectIdentifier(Plugin.self)
        if let existing = plugins[key]?.value as? Plugin {
            return existing
        }
        let created = make(self)
        plugins[key] = Weak(created)
        return created
    }

    // MARK: - Queries

    public var hasAutopilot: Bool {
        mavsdk_system_has_autopilot(handle)
    }

    public var isStandalone: Bool {
        mavsdk_system_is_standalone(handle)
    }

    /// Whether the system has a camera. Pass `nil` to ask about any camera.
    public func hasCamera(id: Int32? = nil) -> Bool {
        mavsdk_system_has_camera(handle, id ?? -1)
    }

    public var hasGimbal: Bool {
        mavsdk_system_has_gimbal(handle)
    }

    public var isConnected: Bool {
        mavsdk_system_is_connected(handle)
    }

    public var systemID: UInt32 {
        mavsdk_system_get_system_id(handle)
    }

    public var componentIDs: [UInt8] {
        var count = 0
        guard let ids = mavsdk_system_component_ids(handle, &count) else { return [] }
        defer { mavsdk_system_free_component_ids(ids) }
        return Array(UnsafeBufferPointer(start: ids, count: count))
    }

    public var autopilotType: Autopilot {
        Autopilot(mavsdk_system_autopilot_type(handle))
    }

    public var vehicleType: Vehicle {
        Vehicle(mavsdk_system_vehicle_type(handle))
    }

    public func enableTimesync() {
        mavsdk_system_enable_timesync(handle)
    }

    // MARK: - Subscriptions

    /// Connection state, emitted whenever it changes.
    public var connectionState: AsyncStream<Bool> {
        AsyncStream { continuation in
            let box = StreamBox<Bool>(continuation)
            let userData = UnsafeSendable(box.retainedPointer())
            let subscription = UnsafeSendable(
                mavsdk_system_subscribe_is_connected(
                    handle,
                    { isConnected, userData in
                        StreamBox<Bool>.borrow(userData)?.yield(isConnected)
                    },
                    userData.value
                )
            )
            continuation.onTermination = { [self] _ in
                mavsdk_system_unsubscribe_is_connected(handle, subscription.value)
                StreamBox<Bool>.release(userData.value)
            }
        }
    }

    /// Components as they are discovered.
    public var discoveredComponents: AsyncStream<ComponentType> {
        AsyncStream { continuation in
            let box = StreamBox<ComponentType>(continuation)
            let userData = UnsafeSendable(box.retainedPointer())
            let subscription = UnsafeSendable(
                mavsdk_system_subscribe_component_discovered(
                    handle,
                    { componentType, userData in
                        StreamBox<ComponentType>.borrow(userData)?
                            .yield(ComponentType(componentType))
                    },
                    userData.value
                )
            )
            continuation.onTermination = { [self] _ in
                mavsdk_system_unsubscribe_component_discovered(handle, subscription.value)
                StreamBox<ComponentType>.release(userData.value)
            }
        }
    }

    /// Components as they are discovered, with their component ID.
    public var discoveredComponentsWithID: AsyncStream<(ComponentType, UInt8)> {
        AsyncStream { continuation in
            let box = StreamBox<(ComponentType, UInt8)>(continuation)
            let userData = UnsafeSendable(box.retainedPointer())
            let subscription = UnsafeSendable(
                mavsdk_system_subscribe_component_discovered_id(
                    handle,
                    { componentType, componentID, userData in
                        StreamBox<(ComponentType, UInt8)>.borrow(userData)?
                            .yield((ComponentType(componentType), componentID))
                    },
                    userData.value
                )
            )
            continuation.onTermination = { [self] _ in
                mavsdk_system_unsubscribe_component_discovered_id(handle, subscription.value)
                StreamBox<(ComponentType, UInt8)>.release(userData.value)
            }
        }
    }
}

/// A server-side component, used by the `*Server` plugins to answer requests
/// rather than send them.
public final class ServerComponent: @unchecked Sendable {
    let handle: mavsdk_server_component_t

    /// Keeps the owning instance alive; the handle belongs to it.
    private let mavsdk: Mavsdk

    private var plugins: [ObjectIdentifier: Weak<AnyObject>] = [:]
    private let pluginLock = NSLock()

    init(handle: mavsdk_server_component_t, mavsdk: Mavsdk) {
        self.handle = handle
        self.mavsdk = mavsdk
    }

    deinit {
        mavsdk_server_component_destroy(handle)
    }

    /// Returns the plugin of the given type, creating it on first access.
    func plugin<Plugin: AnyObject>(_ make: (ServerComponent) -> Plugin) -> Plugin {
        pluginLock.lock()
        defer { pluginLock.unlock() }

        let key = ObjectIdentifier(Plugin.self)
        if let existing = plugins[key]?.value as? Plugin {
            return existing
        }
        let created = make(self)
        plugins[key] = Weak(created)
        return created
    }
}
