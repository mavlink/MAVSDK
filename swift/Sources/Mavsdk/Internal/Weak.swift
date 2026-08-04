/// A cache entry that does not keep its value alive.
///
/// The caches that give `System`, `ServerComponent` and the plugins stable
/// identity all point *down* the ownership chain, while each of those objects
/// holds a strong reference back *up* it — a plugin keeps its system alive,
/// which keeps the `Mavsdk` alive, because their handles are only valid for
/// that long. Holding the cache entries strongly as well would close the loop
/// and nothing would ever be released.
///
/// Weak entries give exactly what is wanted: as long as somebody is using an
/// object, everyone asking for it gets the same one; once nobody is, it goes
/// away and the next request builds a fresh one.
struct Weak<Value: AnyObject> {
    weak var value: Value?

    init(_ value: Value) {
        self.value = value
    }
}
