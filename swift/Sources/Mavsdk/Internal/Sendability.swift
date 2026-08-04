/// Carries a C handle across a concurrency boundary.
///
/// MAVSDK's handles are opaque pointers, and Swift refuses to consider pointers
/// `Sendable` because it cannot know what they point at or how it is
/// synchronised. Here we do know: the handles are owned by the C++ core, which
/// guards its own state, and Swift only ever passes them back verbatim.
///
/// The alternative — capturing the owning object and reading `.handle` inside
/// the closure — would keep that object alive for as long as the closure, which
/// for a subscription's termination handler is precisely the lifetime we are
/// trying not to extend.
struct UnsafeSendable<Value>: @unchecked Sendable {
    let value: Value

    init(_ value: Value) {
        self.value = value
    }
}
