/// Errors raised by the core API.
///
/// Plugin calls do not throw this — each plugin declares its own error type
/// carrying that plugin's `Result` enum, so a `catch` can match on the specific
/// failure (`Action.Failure`, `Mission.Failure`, and so on).
public enum MavsdkError: Error, Sendable, Equatable {
    /// Adding a connection did not succeed.
    case connection(ConnectionResult)
    /// No autopilot appeared before the timeout elapsed.
    case noSystem
    /// A handle was used after the object owning it had been torn down.
    case invalidHandle
}

extension MavsdkError: CustomStringConvertible {
    public var description: String {
        switch self {
        case .connection(let result):
            return "Connection failed: \(result)"
        case .noSystem:
            return "No system found"
        case .invalidHandle:
            return "Invalid handle"
        }
    }
}
