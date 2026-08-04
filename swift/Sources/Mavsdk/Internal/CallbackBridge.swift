import CMavsdk
import Foundation

/// Carries a pending `async` call across the C boundary.
///
/// The C API takes a `void* user_data` that it stores but never owns, so the
/// Swift side is responsible for keeping the box alive for exactly as long as
/// callbacks can still arrive. The box is handed over with a +1 retain and that
/// retain is consumed by whichever callback delivers the final result.
///
/// Some MAVSDK calls report progress before they finish (a `Result` of
/// `IN_PROGRESS` or `NEXT`), so a callback may fire several times for one call.
/// Those intermediate invocations must `borrow` the box; only the terminal one
/// may `finish` it.
///
/// The continuation carries a `Result` rather than throwing, so the error type
/// stays concrete: `withCheckedThrowingContinuation` erases to `any Error`,
/// which would defeat the typed `throws` on the generated methods.
final class OneShot<Value: Sendable, Failure: Error & Sendable>: @unchecked Sendable {
    private var continuation: CheckedContinuation<Result<Value, Failure>, Never>?
    private let lock = NSLock()

    /// The plugin the call was made on.
    ///
    /// Plugins are cached weakly, so one that the caller does not hold on to
    /// would otherwise be free to deallocate — and destroy the handle MAVSDK
    /// is about to call back on — while the call is still in flight.
    private let keepAlive: AnyObject?

    init(
        _ continuation: CheckedContinuation<Result<Value, Failure>, Never>,
        keepAlive: AnyObject? = nil
    ) {
        self.continuation = continuation
        self.keepAlive = keepAlive
    }

    /// Hands the box to C with a +1 retain.
    func retainedPointer() -> UnsafeMutableRawPointer {
        Unmanaged.passRetained(self).toOpaque()
    }

    /// Delivers the result and consumes the retain taken by `retainedPointer()`.
    ///
    /// Safe to call more than once only in the sense that the second call would
    /// over-release, so callers must ensure exactly one terminal invocation —
    /// which is what the `isTerminal` check in the generated code guarantees.
    static func finish(_ userData: UnsafeMutableRawPointer?, _ result: Result<Value, Failure>) {
        guard let userData else { return }
        let box = Unmanaged<OneShot<Value, Failure>>.fromOpaque(userData).takeRetainedValue()
        box.deliver(result)
    }

    private func deliver(_ result: Result<Value, Failure>) {
        lock.lock()
        let pending = continuation
        continuation = nil
        lock.unlock()
        // Resuming twice traps, so the continuation is cleared under the lock
        // before it is used.
        pending?.resume(returning: result)
    }
}

/// Carries an `AsyncStream` continuation across the C boundary.
///
/// Subscriptions live until the consumer stops iterating, so unlike `OneShot`
/// the box is released explicitly from `onTermination` — after the C
/// unsubscribe call has returned.
final class StreamBox<Element: Sendable>: @unchecked Sendable {
    private let continuation: AsyncStream<Element>.Continuation

    init(_ continuation: AsyncStream<Element>.Continuation) {
        self.continuation = continuation
    }

    func retainedPointer() -> UnsafeMutableRawPointer {
        Unmanaged.passRetained(self).toOpaque()
    }

    /// Looks the box up without touching its retain count.
    static func borrow(_ userData: UnsafeMutableRawPointer?) -> StreamBox<Element>? {
        guard let userData else { return nil }
        return Unmanaged<StreamBox<Element>>.fromOpaque(userData).takeUnretainedValue()
    }

    func yield(_ element: Element) {
        continuation.yield(element)
    }

    func finish() {
        continuation.finish()
    }

    /// Balances `retainedPointer()`. Must not be called before the matching
    /// unsubscribe has returned.
    static func release(_ userData: UnsafeMutableRawPointer?) {
        guard let userData else { return }
        Unmanaged<StreamBox<Element>>.fromOpaque(userData).release()
    }
}

/// Carries a payload-free callback across the C boundary.
///
/// Some subscriptions signal that something happened without saying what — the
/// new-system notification, for one — so the reaction has to be a closure that
/// captured whatever context it needs, rather than a value to be yielded.
final class EventBox: @unchecked Sendable {
    private let handler: () -> Void

    init(_ handler: @escaping () -> Void) {
        self.handler = handler
    }

    func retainedPointer() -> UnsafeMutableRawPointer {
        Unmanaged.passRetained(self).toOpaque()
    }

    static func fire(_ userData: UnsafeMutableRawPointer?) {
        guard let userData else { return }
        Unmanaged<EventBox>.fromOpaque(userData).takeUnretainedValue().handler()
    }

    /// Balances `retainedPointer()`. Must not be called before the matching
    /// unsubscribe has returned.
    static func release(_ userData: UnsafeMutableRawPointer?) {
        guard let userData else { return }
        Unmanaged<EventBox>.fromOpaque(userData).release()
    }
}

/// Carries an `AsyncThrowingStream` continuation across the C boundary.
///
/// Used by the calls that stream progress and then terminate on their own
/// (mission upload, calibration, and friends). There is no unsubscribe for
/// these, so the box is released by the terminal callback.
final class ThrowingStreamBox<Element: Sendable>: @unchecked Sendable {
    private let continuation: AsyncThrowingStream<Element, Error>.Continuation

    /// Keeps the plugin alive for the duration, as `OneShot` does.
    private let keepAlive: AnyObject?

    init(
        _ continuation: AsyncThrowingStream<Element, Error>.Continuation,
        keepAlive: AnyObject? = nil
    ) {
        self.continuation = continuation
        self.keepAlive = keepAlive
    }

    func retainedPointer() -> UnsafeMutableRawPointer {
        Unmanaged.passRetained(self).toOpaque()
    }

    static func borrow(_ userData: UnsafeMutableRawPointer?) -> ThrowingStreamBox<Element>? {
        guard let userData else { return nil }
        return Unmanaged<ThrowingStreamBox<Element>>.fromOpaque(userData).takeUnretainedValue()
    }

    func yield(_ element: Element) {
        continuation.yield(element)
    }

    /// Ends the stream and consumes the retain taken by `retainedPointer()`.
    static func finish(_ userData: UnsafeMutableRawPointer?, throwing error: Error?) {
        guard let userData else { return }
        let box = Unmanaged<ThrowingStreamBox<Element>>.fromOpaque(userData).takeRetainedValue()
        box.continuation.finish(throwing: error)
    }
}
