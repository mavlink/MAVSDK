import Foundation

/// Carries a pending `async` call across the C boundary.
///
/// The outcome is `nil` if the `Mavsdk` was closed before the call finished.
/// It is a `Result` rather than a thrown error so that the error type stays
/// concrete: `withCheckedThrowingContinuation` erases it to `any Error`.
final class OneShot<Value: Sendable, Failure: Error>: CallbackBox, @unchecked Sendable {
    typealias Outcome = Result<Value, Failure>?

    private let lock = NSLock()
    private var continuation: CheckedContinuation<Outcome, Never>?
    private var outcome: Outcome?

    /// Sets who waits for the outcome, which may already be there.
    func attach(_ continuation: CheckedContinuation<Outcome, Never>) {
        lock.lock()
        if let outcome {
            lock.unlock()
            continuation.resume(returning: outcome)
        } else {
            self.continuation = continuation
            lock.unlock()
        }
    }

    /// Delivers the outcome. Only the first one counts.
    func resolve(_ outcome: Outcome) {
        lock.lock()
        guard self.outcome == nil else {
            lock.unlock()
            return
        }
        self.outcome = .some(outcome)
        let waiting = continuation
        continuation = nil
        lock.unlock()
        waiting?.resume(returning: outcome)
    }

    func close() {
        resolve(nil)
    }

    static func finish(_ userData: UnsafeMutableRawPointer?, _ result: Result<Value, Failure>) {
        CallbackRegistry.take(userData, as: Self.self)?.resolve(result)
    }
}

/// Carries the continuation of a subscription across the C boundary.
final class StreamBox<Element: Sendable>: CallbackBox {
    private let continuation: AsyncStream<Element>.Continuation

    init(_ continuation: AsyncStream<Element>.Continuation) {
        self.continuation = continuation
    }

    func close() {
        continuation.finish()
    }

    static func yield(_ userData: UnsafeMutableRawPointer?, _ element: Element) {
        CallbackRegistry.find(userData, as: Self.self)?.continuation.yield(element)
    }
}

/// Carries the continuation of a call that reports progress until it finishes.
final class ThrowingStreamBox<Element: Sendable>: CallbackBox {
    private let continuation: AsyncThrowingStream<Element, Error>.Continuation
    private let closedError: any Error

    init(_ continuation: AsyncThrowingStream<Element, Error>.Continuation, closedError: any Error) {
        self.continuation = continuation
        self.closedError = closedError
    }

    func close() {
        continuation.finish(throwing: closedError)
    }

    static func yield(_ userData: UnsafeMutableRawPointer?, _ element: Element) {
        CallbackRegistry.find(userData, as: Self.self)?.continuation.yield(element)
    }

    static func finish(_ userData: UnsafeMutableRawPointer?, throwing error: (any Error)?) {
        CallbackRegistry.take(userData, as: Self.self)?.continuation.finish(throwing: error)
    }
}
