import CMavsdk
import Foundation

/// Entry point to MAVSDK: owns the MAVLink connections and the systems found on them.
///
/// ```swift
/// let mavsdk = Mavsdk(componentType: .groundStation)
/// try await mavsdk.addAnyConnection("udp://:14540")
/// let drone = try await mavsdk.firstAutopilot()
/// try await drone.action.arm()
/// ```
///
/// Everything reachable from an instance — ``System`` values, plugins, and any
/// stream still being consumed — keeps it alive, so there is nothing to close:
/// the connections are torn down once the last reference goes away.
public final class Mavsdk: @unchecked Sendable {
    let handle: mavsdk_t

    // Every lookup in the C API mints a fresh handle for the same underlying
    // vehicle or component, so without these two a second lookup would produce
    // an object with its own plugin cache — and a second set of plugins on the
    // same target. For a server plugin that means two of them answering the
    // same request.
    private var systemCache: [UInt32: Weak<System>] = [:]
    private var serverComponentCache: [ServerComponentKey: Weak<ServerComponent>] = [:]
    private let cacheLock = NSLock()

    private struct ServerComponentKey: Hashable {
        /// `nil` for the by-instance lookup, which does not name a type.
        let componentType: ComponentType?
        let instance: UInt32
    }

    /// Creates an instance announcing itself as `componentType`.
    public convenience init(componentType: ComponentType) {
        self.init(configuration: Configuration(componentType: componentType))
    }

    public init(configuration: Configuration) {
        handle = mavsdk_create(configuration.handle)
    }

    deinit {
        mavsdk_destroy(handle)
    }

    /// The version of the underlying MAVSDK C++ library.
    public var version: String {
        String(cString: mavsdk_version(handle))
    }

    // MARK: - Connections

    /// Adds a connection, e.g. `"udp://:14540"` or `"serial:///dev/ttyUSB0:57600"`.
    ///
    /// - Throws: ``MavsdkError/connection(_:)`` if the connection could not be set up.
    public func addAnyConnection(
        _ connectionURL: String,
        forwardingOption: ForwardingOption = .off
    ) async throws(MavsdkError) {
        let handle = UnsafeSendable(self.handle)
        try await Blocking.run { () throws(MavsdkError) in
            let result = connectionURL.withCString { url in
                mavsdk_add_any_connection_with_forwarding(
                    handle.value,
                    url,
                    forwardingOption.cValue
                )
            }
            let connectionResult = ConnectionResult(result)
            guard connectionResult == .success else {
                throw MavsdkError.connection(connectionResult)
            }
        }
    }

    /// Adds a connection and returns a handle that can be passed to
    /// ``removeConnection(_:)`` to take it down again.
    @discardableResult
    public func addAnyConnectionWithHandle(
        _ connectionURL: String,
        forwardingOption: ForwardingOption = .off
    ) async throws(MavsdkError) -> ConnectionHandle {
        let handle = UnsafeSendable(self.handle)
        return try await Blocking.run { () throws(MavsdkError) -> ConnectionHandle in
            let result = connectionURL.withCString { url in
                mavsdk_add_any_connection_with_handle_and_forwarding(
                    handle.value,
                    url,
                    forwardingOption.cValue
                )
            }
            let connectionResult = ConnectionResult(result.result)
            guard connectionResult == .success else {
                throw MavsdkError.connection(connectionResult)
            }
            return ConnectionHandle(result.handle)
        }
    }

    public func removeConnection(_ connection: ConnectionHandle) {
        mavsdk_remove_connection(handle, connection.raw)
    }

    /// Errors reported by a connection after it was established.
    public var connectionErrors: AsyncStream<ConnectionError> {
        AsyncStream { continuation in
            let box = StreamBox<ConnectionError>(continuation)
            let userData = UnsafeSendable(box.retainedPointer())
            let subscription = UnsafeSendable(
                mavsdk_subscribe_connection_errors(
                    handle,
                    { cError, userData in
                        StreamBox<ConnectionError>.borrow(userData)?.yield(
                            ConnectionError(
                                description: String(mavsdk: cError.error_description),
                                connection: ConnectionHandle(cError.connection_handle)
                            )
                        )
                    },
                    userData.value
                )
            )
            continuation.onTermination = { [self] _ in
                mavsdk_unsubscribe_connection_errors(handle, subscription.value)
                StreamBox<ConnectionError>.release(userData.value)
            }
        }
    }

    // MARK: - Systems

    /// The number of systems discovered so far.
    public var systemCount: Int {
        mavsdk_system_count(handle)
    }

    /// The systems discovered so far.
    public var systems: [System] {
        var count = 0
        guard let array = mavsdk_get_systems(handle, &count) else { return [] }
        defer { mavsdk_free_systems_array(array) }
        return UnsafeBufferPointer(start: array, count: count).compactMap { systemHandle in
            systemHandle.map { system(adopting: $0) }
        }
    }

    /// Wraps a freshly returned system handle, reusing the existing `System`
    /// when this vehicle is already known.
    ///
    /// Takes ownership of `systemHandle`: it is released here when a cached
    /// object already owns one for the same vehicle.
    private func system(adopting systemHandle: mavsdk_system_t) -> System {
        let systemID = mavsdk_system_get_system_id(systemHandle)

        cacheLock.lock()
        defer { cacheLock.unlock() }

        if let existing = systemCache[systemID]?.value {
            mavsdk_system_destroy(systemHandle)
            return existing
        }

        let system = System(handle: systemHandle, mavsdk: self)
        systemCache = systemCache.filter { $0.value.value != nil }
        systemCache[systemID] = Weak(system)
        return system
    }

    /// Waits for the first autopilot to show up.
    ///
    /// - Throws: ``MavsdkError/noSystem`` if none appears within `timeout`.
    public func firstAutopilot(timeout: Duration = .seconds(3)) async throws(MavsdkError) -> System
    {
        let handle = UnsafeSendable(self.handle)
        let seconds = timeout.seconds
        let systemHandle = await Blocking.run {
            UnsafeSendable(mavsdk_first_autopilot(handle.value, seconds))
        }
        guard let found = systemHandle.value else { throw MavsdkError.noSystem }
        return system(adopting: found)
    }

    /// Systems as they are discovered.
    ///
    /// The underlying callback carries no payload, so each notification is
    /// answered by re-reading the system list and emitting the newest entry.
    public var newSystems: AsyncStream<System> {
        AsyncStream { continuation in
            let box = EventBox { [self] in
                if let newest = systems.last {
                    continuation.yield(newest)
                }
            }
            let userData = UnsafeSendable(box.retainedPointer())
            let subscription = UnsafeSendable(
                mavsdk_subscribe_on_new_system(
                    handle,
                    { userData in EventBox.fire(userData) },
                    userData.value
                )
            )
            continuation.onTermination = { [self] _ in
                mavsdk_unsubscribe_on_new_system(handle, subscription.value)
                EventBox.release(userData.value)
            }
        }
    }

    /// A server component, for the server-side plugins.
    public func serverComponent(instance: UInt32 = 0) -> ServerComponent {
        serverComponent(ServerComponentKey(componentType: nil, instance: instance)) {
            mavsdk_server_component(handle, instance)
        }
    }

    /// A server component of a specific type.
    public func serverComponent(
        componentType: ComponentType,
        instance: UInt32 = 0
    ) -> ServerComponent {
        serverComponent(ServerComponentKey(componentType: componentType, instance: instance)) {
            mavsdk_server_component_by_type(handle, componentType.cValue, instance)
        }
    }

    /// Returns the component for `key`, asking the C API for it only when there
    /// is not already one in use.
    private func serverComponent(
        _ key: ServerComponentKey,
        make: () -> mavsdk_server_component_t?
    ) -> ServerComponent {
        cacheLock.lock()
        defer { cacheLock.unlock() }

        if let existing = serverComponentCache[key]?.value {
            return existing
        }

        // MAVSDK creates the component on demand, so this only comes back empty
        // if something is badly wrong; failing loudly beats handing back a
        // component whose handle is null.
        guard let componentHandle = make() else {
            preconditionFailure("MAVSDK returned no server component for \(key)")
        }

        let component = ServerComponent(handle: componentHandle, mavsdk: self)
        serverComponentCache = serverComponentCache.filter { $0.value.value != nil }
        serverComponentCache[key] = Weak(component)
        return component
    }

    /// Sets the timeout used for MAVLink command acknowledgements.
    public func setTimeout(_ timeout: Duration) {
        mavsdk_set_timeout_s(handle, timeout.seconds)
    }
}

/// Identifies a connection added with ``Mavsdk/addAnyConnectionWithHandle(_:forwardingOption:)``.
public struct ConnectionHandle: @unchecked Sendable, Equatable {
    let raw: mavsdk_connection_handle_t?

    init(_ raw: mavsdk_connection_handle_t?) {
        self.raw = raw
    }
}

/// An error reported by an established connection.
public struct ConnectionError: Sendable, Equatable {
    public let description: String
    public let connection: ConnectionHandle
}

extension Duration {
    /// The duration in seconds, as the C API expects it.
    var seconds: Double {
        let (seconds, attoseconds) = components
        return Double(seconds) + Double(attoseconds) * 1e-18
    }
}
