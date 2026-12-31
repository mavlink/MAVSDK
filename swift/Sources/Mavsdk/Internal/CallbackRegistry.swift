import Foundation

/// Something waiting for callbacks from the C API.
protocol CallbackBox: AnyObject, Sendable {
    /// Called when the owning `Mavsdk` is closed, so that whoever is waiting
    /// for a callback that will not come any more gets an answer.
    func close()
}

/// Maps the `void* user_data` of the C API to Swift objects.
///
/// What goes through C is a number rather than a pointer to the box. A callback
/// that comes late, or a second time, then finds nothing instead of reading
/// freed memory.
enum CallbackRegistry {
    typealias ID = UInt

    private struct Entry {
        let instance: UInt
        let box: any CallbackBox
    }

    private static let lock = NSLock()
    nonisolated(unsafe) private static var entries: [ID: Entry] = [:]
    nonisolated(unsafe) private static var lastID: UInt = 0

    /// A number that was not used before, never 0.
    static func makeID() -> UInt {
        lock.withLock {
            lastID += 1
            return lastID
        }
    }

    static func add(_ box: any CallbackBox, instance: UInt) -> ID {
        lock.withLock {
            lastID += 1
            entries[lastID] = Entry(instance: instance, box: box)
            return lastID
        }
    }

    static func userData(_ id: ID) -> UnsafeMutableRawPointer? {
        UnsafeMutableRawPointer(bitPattern: id)
    }

    /// The box for a callback that may be called again.
    static func find<Box: CallbackBox>(
        _ userData: UnsafeMutableRawPointer?, as type: Box.Type
    ) -> Box? {
        let id = UInt(bitPattern: userData)
        return lock.withLock { entries[id]?.box } as? Box
    }

    /// The box for the last callback of a call.
    static func take<Box: CallbackBox>(
        _ userData: UnsafeMutableRawPointer?, as type: Box.Type
    ) -> Box? {
        remove(UInt(bitPattern: userData)) as? Box
    }

    @discardableResult
    static func remove(_ id: ID) -> (any CallbackBox)? {
        lock.withLock { entries.removeValue(forKey: id) }?.box
    }

    /// Closes everything that still waits for a callback from `instance`.
    static func closeAll(instance: UInt) {
        let boxes = lock.withLock {
            let ids = entries.filter { $0.value.instance == instance }.map(\.key)
            return ids.compactMap { entries.removeValue(forKey: $0)?.box }
        }
        boxes.forEach { $0.close() }
    }
}
