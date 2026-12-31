/// Errors raised by the core API.
///
/// Plugin calls do not throw this. Each plugin has its own error type with that
/// plugin's `Result`, e.g. `Action.Failure`.
public enum MavsdkError: Error, Sendable, Equatable {
    /// Adding a connection did not succeed.
    case connection(ConnectionResult)
    /// No autopilot appeared before the timeout elapsed.
    case noSystem
    /// The task was cancelled while waiting.
    case cancelled
    /// The ``Mavsdk`` was closed.
    case closed
    /// There can't be a server component with the given instance or ID.
    case invalidServerComponent
    /// The signing key is not 32 bytes long.
    case invalidSigningKey
}

extension MavsdkError: CustomStringConvertible {
    public var description: String {
        switch self {
        case .connection(let result): "Connection failed: \(result)"
        case .noSystem: "No system found"
        case .cancelled: "Cancelled"
        case .closed: "Mavsdk is closed"
        case .invalidServerComponent: "Invalid server component"
        case .invalidSigningKey: "The signing key has to be 32 bytes long"
        }
    }
}
