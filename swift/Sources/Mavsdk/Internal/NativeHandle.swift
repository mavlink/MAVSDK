import CMavsdk
import Foundation

protocol ClosableHandle: AnyObject {
    func close()
}

/// Owns a handle of the C API, and everything that was created from it.
///
/// The handles form a tree: `Mavsdk` owns its systems and server components,
/// and those own their plugins. The C++ core aborts if a system or a plugin
/// outlives the `Mavsdk` it came from, so closing goes from the leaves to the
/// root. Nothing here points back up, so there are no retain cycles.
final class NativeHandle<Raw>: ClosableHandle, @unchecked Sendable {
    /// Identifies the `Mavsdk` this belongs to in the `CallbackRegistry`.
    let instance: UInt

    private let destroy: (Raw) -> Void

    // Guards `raw` and `users`.
    private let lifecycle = NSCondition()
    private var raw: Raw?
    private var users = 0

    // Guards the collections.
    private let lock = NSLock()
    private var children: [(key: AnyHashable, handle: any ClosableHandle)] = []
    private var releases: [CallbackRegistry.ID: (Raw) -> Void] = [:]

    /// `raw` is `nil` for a handle that is closed from the start.
    init(_ raw: Raw?, instance: UInt, destroy: @escaping (Raw) -> Void) {
        self.raw = raw
        self.instance = instance
        self.destroy = destroy
    }

    /// Runs `body` with the C handle, which stays valid until it returns.
    ///
    /// Returns `nil` without running it once closed. That is also the case
    /// while `close()` is still waiting for others, so a callback never blocks
    /// here.
    func use<Value>(_ body: (Raw) -> Value) -> Value? {
        lifecycle.lock()
        guard let raw else {
            lifecycle.unlock()
            return nil
        }
        users += 1
        lifecycle.unlock()

        defer {
            lifecycle.lock()
            users -= 1
            if users == 0 { lifecycle.broadcast() }
            lifecycle.unlock()
        }
        return body(raw)
    }

    /// Closes the children, ends the subscriptions and destroys the C handle.
    func close() {
        lifecycle.lock()
        guard let raw else {
            lifecycle.unlock()
            return
        }
        self.raw = nil
        while users > 0 { lifecycle.wait() }
        lifecycle.unlock()

        // Nobody gets past `use` any more, so these can't change.
        let (children, releases) = lock.withLock {
            defer {
                self.children = []
                self.releases = [:]
            }
            return (self.children, self.releases)
        }
        children.reversed().forEach { $0.handle.close() }
        for (id, release) in releases {
            release(raw)
            CallbackRegistry.remove(id)?.close()
        }
        destroy(raw)
    }

    // MARK: - Children

    /// Returns the child for `key`, creating it the first time.
    ///
    /// Only to be called from within `use`.
    func child<Child>(
        _ key: AnyHashable,
        destroy: @escaping (Child) -> Void,
        create: () -> Child?
    ) -> NativeHandle<Child>? {
        lock.withLock {
            if let existing = children.first(where: { $0.key == key }) {
                return existing.handle as? NativeHandle<Child>
            }
            guard let raw = create() else { return nil }
            let child = NativeHandle<Child>(raw, instance: instance, destroy: destroy)
            children.append((key, child))
            return child
        }
    }

    /// Returns the plugin of the given type, creating it the first time. It is
    /// closed already if this is.
    func plugin<Plugin, Child>(
        _ type: Plugin.Type,
        create: (Raw) -> Child?,
        destroy: @escaping (Child) -> Void
    ) -> NativeHandle<Child> {
        let plugin = use { raw in
            child(ObjectIdentifier(type), destroy: destroy) { create(raw) }
        }
        return (plugin ?? nil)
            ?? NativeHandle<Child>(nil, instance: instance, destroy: destroy)
    }

    // MARK: - Things to release

    /// Registers something that has to be released once, at the latest when
    /// closing. Only to be called from within `use`.
    func addRelease(_ id: CallbackRegistry.ID, _ release: @escaping (Raw) -> Void) {
        lock.withLock { releases[id] = release }
    }

    /// Releases what was registered for `id`, unless that already happened.
    func release(_ id: CallbackRegistry.ID) {
        _ = use { raw in
            // Not called with the lock held: unsubscribing waits for a running
            // callback, which may need the lock.
            let release = lock.withLock { releases.removeValue(forKey: id) }
            release?(raw)
        }
        CallbackRegistry.remove(id)
    }

    /// Like `release`, for `onTermination` of a stream.
    ///
    /// Swift holds a lock of the task that gets cancelled when it calls that. A
    /// callback in `yield` needs the same lock, so waiting for the callback, as
    /// unsubscribing does, would be a deadlock.
    func releaseInBackground(_ id: CallbackRegistry.ID, keepingAlive mavsdk: Mavsdk) {
        CallbackRegistry.remove(id)
        DispatchQueue.global(qos: .utility).async { [self] in
            release(id)
            withExtendedLifetime(mavsdk) {}
        }
    }

    // MARK: - Calls

    /// Subscribes `box`. `start` returns how to unsubscribe again.
    ///
    /// Returns `nil` after closing the box if this is closed.
    @discardableResult
    func subscribe(
        _ box: any CallbackBox,
        _ start: (Raw, UnsafeMutableRawPointer?) -> (Raw) -> Void
    ) -> CallbackRegistry.ID? {
        let id = CallbackRegistry.add(box, instance: instance)
        let started: Void? = use { raw in
            addRelease(id, start(raw, CallbackRegistry.userData(id)))
        }
        if started == nil {
            CallbackRegistry.remove(id)?.close()
            return nil
        }
        return id
    }

    /// Starts a call that ends with a last callback, which takes the box out of
    /// the `CallbackRegistry`.
    private func begin(_ box: any CallbackBox, _ start: (Raw, UnsafeMutableRawPointer?) -> Void) {
        let id = CallbackRegistry.add(box, instance: instance)
        if use({ start($0, CallbackRegistry.userData(id)) }) == nil {
            CallbackRegistry.remove(id)?.close()
        }
    }

    /// Makes a call and waits for its result, `nil` if closed in the meantime.
    func call<Value: Sendable, Failure: Error>(
        _ start: (Raw, UnsafeMutableRawPointer?) -> Void
    ) async -> Result<Value, Failure>? {
        await withCheckedContinuation { continuation in
            let box = OneShot<Value, Failure>()
            box.attach(continuation)
            begin(box, start)
        }
    }

    /// A subscription that lasts until the consumer stops iterating.
    func stream<Element: Sendable>(
        keepingAlive mavsdk: Mavsdk,
        _ start: (Raw, UnsafeMutableRawPointer?) -> (Raw) -> Void
    ) -> AsyncStream<Element> {
        AsyncStream { continuation in
            if let id = subscribe(StreamBox(continuation), start) {
                continuation.onTermination = { [self] _ in
                    releaseInBackground(id, keepingAlive: mavsdk)
                }
            }
        }
    }

    /// A call that reports progress until it finishes by itself.
    func progressStream<Element: Sendable>(
        keepingAlive mavsdk: Mavsdk,
        closedError: any Error,
        _ start: (Raw, UnsafeMutableRawPointer?) -> Void
    ) -> AsyncThrowingStream<Element, Error> {
        AsyncThrowingStream { continuation in
            continuation.onTermination = { _ in withExtendedLifetime(mavsdk) {} }
            begin(ThrowingStreamBox(continuation, closedError: closedError), start)
        }
    }
}
