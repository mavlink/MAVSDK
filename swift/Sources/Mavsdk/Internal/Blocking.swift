import Foundation

/// Runs blocking C calls off the Swift concurrency cooperative pool.
///
/// A handful of MAVSDK entry points block the calling thread — `first_autopilot`
/// waits for a heartbeat, `add_any_connection` may open a socket. Calling those
/// directly from an `async` function would occupy a cooperative thread for the
/// duration, which the runtime sizes to the core count and expects never to
/// block. This mirrors what the asyncio binding does with `run_in_executor`.
///
/// The plugin methods do not need this: they all have `_async` variants that
/// return immediately and call back on a MAVSDK thread.
enum Blocking {
    private static let queue = DispatchQueue(
        label: "io.mavsdk.blocking",
        attributes: .concurrent
    )

    /// Generic over the error type so a typed `throws` survives the hop onto
    /// the queue and back. The result is carried through a non-throwing
    /// continuation, because the throwing one only ever produces `any Error`.
    static func run<Value: Sendable, Failure: Error & Sendable>(
        _ body: @escaping @Sendable () throws(Failure) -> Value
    ) async throws(Failure) -> Value {
        let outcome: Result<Value, Failure> = await withCheckedContinuation { continuation in
            queue.async {
                continuation.resume(returning: Result { () throws(Failure) -> Value in try body() })
            }
        }
        return try outcome.get()
    }
}
