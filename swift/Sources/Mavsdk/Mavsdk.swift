import CMavsdk
import Foundation

/// Entry point to MAVSDK: owns the MAVLink connections and the systems found on them.
///
/// ```swift
/// let mavsdk = Mavsdk(componentType: .groundStation)
/// try await mavsdk.addAnyConnection("udpin://0.0.0.0:14540")
/// let drone = try await mavsdk.firstAutopilot()
/// try await drone.action.arm()
/// ```
///
/// Everything reachable from an instance keeps it running: ``System`` values,
/// plugins, and streams that are still being consumed. Once all of them are
/// gone, the connections are closed in the background. Call ``close()`` to do it
/// at a specific point instead, for example before reusing the same port.
public final class Mavsdk: Sendable {
    let handle: NativeHandle<mavsdk_t>

    /// The version of the underlying MAVSDK C++ library.
    public let version: String

    /// Creates an instance announcing itself as `componentType`.
    public convenience init(componentType: ComponentType) {
        self.init(configuration: Configuration(componentType: componentType))
    }

    public init(configuration: Configuration) {
        let instance = CallbackRegistry.makeID()
        let raw: mavsdk_t = mavsdk_create(configuration.handle)
        version = String(cString: mavsdk_version(raw))
        handle = NativeHandle(raw, instance: instance) { raw in
            mavsdk_destroy(raw)
            // MAVSDK has stopped its threads, so nothing else is coming.
            CallbackRegistry.closeAll(instance: instance)
        }
    }

    deinit {
        // Closing waits for the threads of MAVSDK. The last reference may go
        // away on one of them, or on the main thread, and neither should wait.
        let handle = self.handle
        DispatchQueue.global(qos: .utility).async { handle.close() }
    }

    /// Closes the connections and releases everything obtained from this instance.
    ///
    /// Returns when it is done. After that, streams end and calls fail with
    /// ``MavsdkError/closed`` or, for plugins, with a failure that has no
    /// result. It is safe to call this more than once.
    public func close() {
        handle.close()
    }

    // MARK: - Connections

    /// Adds a connection, e.g. `"udpin://0.0.0.0:14540"` or `"serial:///dev/ttyUSB0:57600"`.
    ///
    /// - Returns: A handle that can be passed to ``removeConnection(_:)``.
    /// - Throws: ``MavsdkError/connection(_:)`` if the connection could not be set up.
    @discardableResult
    public func addAnyConnection(
        _ connectionURL: String,
        forwardingOption: ForwardingOption = .off
    ) async throws(MavsdkError) -> ConnectionHandle {
        let added = await Blocking.run { [handle] in
            handle.use { raw -> Result<ConnectionHandle, MavsdkError> in
                let added = mavsdk_add_any_connection_with_handle_and_forwarding(
                    raw,
                    connectionURL,
                    forwardingOption.cValue
                )
                let result = ConnectionResult(added.result)
                guard result == .success else { return .failure(.connection(result)) }
                let id = CallbackRegistry.makeID()
                handle.addRelease(id) { mavsdk_remove_connection($0, added.handle) }
                return .success(ConnectionHandle(id: id))
            }
        }
        guard let added else { throw .closed }
        return try added.get()
    }

    /// Removes a connection. Does nothing if it was removed already.
    public func removeConnection(_ connection: ConnectionHandle) {
        handle.release(connection.id)
    }

    /// Errors reported by a connection after it was established.
    public var connectionErrors: AsyncStream<ConnectionError> {
        handle.stream(keepingAlive: self) { raw, userData in
            let subscription = mavsdk_subscribe_connection_errors(
                raw,
                { cError, userData in
                    StreamBox.yield(
                        userData,
                        ConnectionError(description: String(mavsdk: cError.error_description))
                    )
                },
                userData
            )
            return { mavsdk_unsubscribe_connection_errors($0, subscription) }
        }
    }

    // MARK: - Systems

    /// The systems discovered so far.
    public var systems: [System] {
        handle.systems().map { System(handle: $0, mavsdk: self) }
    }

    /// Waits for the first autopilot to show up.
    ///
    /// - Throws: ``MavsdkError/noSystem`` if none appears within `timeout`, and
    ///   ``MavsdkError/cancelled`` if the task is cancelled.
    public func firstAutopilot(timeout: Duration = .seconds(3)) async throws(MavsdkError) -> System
    {
        let wait = AutopilotWait(mavsdk: handle)
        let subscription = handle.subscribe(wait) { raw, userData in
            let pending = mavsdk_first_autopilot_async(
                raw,
                timeout.seconds,
                { system, userData in
                    if let wait = CallbackRegistry.find(userData, as: AutopilotWait.self) {
                        wait.finish(system)
                    } else {
                        mavsdk_system_destroy(system)
                    }
                },
                userData
            )
            return { mavsdk_cancel_first_autopilot($0, pending) }
        }
        let outcome = await withTaskCancellationHandler {
            await withCheckedContinuation { wait.outcome.attach($0) }
        } onCancel: {
            wait.outcome.resolve(.failure(.cancelled))
        }
        if let subscription { handle.release(subscription) }

        guard let outcome else { throw .closed }
        return System(handle: try outcome.get(), mavsdk: self)
    }

    /// Systems as they are discovered, starting with those that are already connected.
    public var newSystems: AsyncStream<System> {
        AsyncStream { continuation in
            let box = NewSystemsBox(mavsdk: self, continuation: continuation)
            let subscription = handle.subscribe(box) { raw, userData in
                let subscription = mavsdk_subscribe_on_new_system(
                    raw,
                    { CallbackRegistry.find($0, as: NewSystemsBox.self)?.update() },
                    userData
                )
                return { mavsdk_unsubscribe_on_new_system($0, subscription) }
            }
            if let subscription {
                continuation.onTermination = { [self] _ in
                    handle.releaseInBackground(subscription, keepingAlive: self)
                }
            }
        }
    }

    // MARK: - Server components

    /// A server component of the type this instance was created with, for the
    /// server-side plugins.
    ///
    /// - Parameter instance: Zero-based, for more than one component of the same type.
    /// - Throws: ``MavsdkError/invalidServerComponent`` if there can't be such a component.
    public func serverComponent(instance: UInt32 = 0) throws(MavsdkError) -> ServerComponent {
        try serverComponent { mavsdk_server_component($0, instance) }
    }

    /// A server component of a specific type.
    public func serverComponent(
        componentType: ComponentType,
        instance: UInt32 = 0
    ) throws(MavsdkError) -> ServerComponent {
        try serverComponent {
            mavsdk_server_component_by_type($0, componentType.cValue, instance)
        }
    }

    /// A server component with a specific MAVLink component ID.
    public func serverComponent(componentID: UInt8) throws(MavsdkError) -> ServerComponent {
        try serverComponent { mavsdk_server_component_by_id($0, componentID) }
    }

    private func serverComponent(
        _ get: (mavsdk_t) -> mavsdk_server_component_t?
    ) throws(MavsdkError) -> ServerComponent {
        let component = handle.use { raw -> NativeHandle<mavsdk_server_component_t>? in
            guard let component = get(raw) else { return nil }
            return handle.adopt(
                component,
                key: ServerComponentKey(id: mavsdk_server_component_id(component)),
                destroy: { mavsdk_server_component_destroy($0) }
            )
        }
        guard let component else { throw .closed }
        guard let component else { throw .invalidServerComponent }
        return ServerComponent(handle: component, mavsdk: self)
    }

    // MARK: - Settings

    /// Changes the configuration.
    public func setConfiguration(_ configuration: Configuration) {
        handle.use { mavsdk_set_configuration($0, configuration.handle) }
    }

    /// Sets the timeout used for MAVLink command acknowledgements.
    public func setTimeout(_ timeout: Duration) {
        handle.use { mavsdk_set_timeout_s($0, timeout.seconds) }
    }

    // MARK: - Signing

    /// Signs all outgoing MAVLink 2 messages, and drops incoming ones without a
    /// valid signature. Applies to all connections.
    ///
    /// - Parameter secretKey: The 32 bytes shared with the other systems.
    /// - Throws: ``MavsdkError/invalidSigningKey`` if the key has another length.
    public func enableSigning(secretKey: Data) throws(MavsdkError) {
        guard secretKey.count == Int(MAVSDK_SIGNING_KEY_LENGTH) else { throw .invalidSigningKey }
        let key = Array(secretKey)
        guard handle.use({ mavsdk_enable_signing($0, key) }) != nil else { throw .closed }
    }

    /// Stops signing messages, and accepts unsigned ones again.
    public func disableSigning() {
        handle.use { mavsdk_disable_signing($0) }
    }

    public var isSigningEnabled: Bool {
        handle.use { mavsdk_is_signing_enabled($0) } ?? false
    }

    // MARK: - Messages

    /// All MAVLink messages that are received.
    public var incomingMessages: AsyncStream<MavlinkMessage> {
        handle.stream(keepingAlive: self) { raw, userData in
            let subscription = mavsdk_subscribe_incoming_messages_json(
                raw,
                { message, userData in
                    StreamBox.yield(userData, MavlinkMessage(message))
                    return 1  // Don't drop it.
                },
                userData
            )
            return { mavsdk_unsubscribe_incoming_messages_json($0, subscription) }
        }
    }

    /// All MAVLink messages that are sent.
    public var outgoingMessages: AsyncStream<MavlinkMessage> {
        handle.stream(keepingAlive: self) { raw, userData in
            let subscription = mavsdk_subscribe_outgoing_messages_json(
                raw,
                { message, userData in
                    StreamBox.yield(userData, MavlinkMessage(message))
                    return 1  // Don't drop it.
                },
                userData
            )
            return { mavsdk_unsubscribe_outgoing_messages_json($0, subscription) }
        }
    }

    // MARK: - Raw connection

    /// Passes on bytes that were received over a custom transport.
    ///
    /// This needs a `raw://` connection. A chunk may contain part of a message,
    /// or several of them.
    public func receiveRawBytes(_ bytes: Data) {
        let bytes = Array(bytes)
        handle.use { mavsdk_pass_received_raw_bytes($0, bytes, bytes.count) }
    }

    /// The bytes to send over a custom transport.
    ///
    /// This needs a `raw://` connection.
    public var rawBytesToSend: AsyncStream<Data> {
        handle.stream(keepingAlive: self) { raw, userData in
            let subscription = mavsdk_subscribe_raw_bytes_to_be_sent(
                raw,
                { bytes, length, userData in
                    StreamBox.yield(
                        userData, bytes.map { Data(bytes: $0, count: length) } ?? Data())
                },
                userData
            )
            return { mavsdk_unsubscribe_raw_bytes_to_be_sent($0, subscription) }
        }
    }
}

/// Identifies a connection added with ``Mavsdk/addAnyConnection(_:forwardingOption:)``.
public struct ConnectionHandle: Sendable, Hashable {
    let id: UInt
}

/// An error reported by an established connection.
public struct ConnectionError: Sendable, Equatable {
    public let description: String
}

/// A MAVLink message with its fields as JSON.
public struct MavlinkMessage: Sendable, Equatable {
    public let messageName: String
    public let systemID: UInt32
    public let componentID: UInt32
    public let targetSystemID: UInt32
    public let targetComponentID: UInt32
    public let fieldsJSON: String

    init(_ c: mavsdk_message_t) {
        messageName = String(mavsdk: c.message_name)
        systemID = c.system_id
        componentID = c.component_id
        targetSystemID = c.target_system_id
        targetComponentID = c.target_component_id
        fieldsJSON = String(mavsdk: c.fields_json)
    }
}

// MARK: - Discovery

private struct SystemKey: Hashable { let id: UInt32 }
private struct ServerComponentKey: Hashable { let id: UInt8 }

extension NativeHandle {
    /// Every lookup in the C API returns a new handle for the same thing. This
    /// keeps the first one, and destroys the others.
    ///
    /// Only to be called from within `use`.
    fileprivate func adopt<Child>(
        _ raw: Child,
        key: AnyHashable,
        destroy: @escaping (Child) -> Void
    ) -> NativeHandle<Child>? {
        var isNew = false
        let adopted = child(key, destroy: destroy) {
            isNew = true
            return raw
        }
        if !isNew { destroy(raw) }
        return adopted
    }
}

extension NativeHandle where Raw == mavsdk_t {
    /// Takes ownership of `system`. Returns `nil` if closed.
    fileprivate func adopt(system: mavsdk_system_t) -> NativeHandle<mavsdk_system_t>? {
        let adopted = use { _ in
            adopt(
                system,
                key: SystemKey(id: mavsdk_system_get_system_id(system)),
                destroy: { mavsdk_system_destroy($0) }
            )
        }
        guard let adopted else {
            mavsdk_system_destroy(system)
            return nil
        }
        return adopted
    }

    fileprivate func systems() -> [NativeHandle<mavsdk_system_t>] {
        use { raw in
            var count = 0
            guard let array = mavsdk_get_systems(raw, &count) else { return [] }
            defer { mavsdk_free_systems_array(array) }
            return UnsafeBufferPointer(start: array, count: count)
                .compactMap { $0 }
                .compactMap { adopt(system: $0) }
        } ?? []
    }
}

private final class AutopilotWait: CallbackBox {
    let outcome = OneShot<NativeHandle<mavsdk_system_t>, MavsdkError>()
    private let mavsdk: NativeHandle<mavsdk_t>

    init(mavsdk: NativeHandle<mavsdk_t>) {
        self.mavsdk = mavsdk
    }

    func finish(_ system: mavsdk_system_t?) {
        guard let system else { return outcome.resolve(.failure(.noSystem)) }
        outcome.resolve(mavsdk.adopt(system: system).map { .success($0) })
    }

    func close() {
        outcome.close()
    }
}

private final class NewSystemsBox: CallbackBox, @unchecked Sendable {
    private weak var mavsdk: Mavsdk?
    private let continuation: AsyncStream<System>.Continuation
    // Only used in the callback, which MAVSDK does not run concurrently.
    private var seen: Set<System> = []

    init(mavsdk: Mavsdk, continuation: AsyncStream<System>.Continuation) {
        self.mavsdk = mavsdk
        self.continuation = continuation
    }

    /// The callback does not say which system is new.
    func update() {
        guard let mavsdk else { return }
        for system in mavsdk.systems where seen.insert(system).inserted {
            continuation.yield(system)
        }
    }

    func close() {
        continuation.finish()
    }
}

extension Duration {
    /// The duration in seconds, as the C API expects it.
    var seconds: Double {
        let (seconds, attoseconds) = components
        return Double(seconds) + Double(attoseconds) * 1e-18
    }
}
