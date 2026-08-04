import CMavsdk
import Foundation

// Helpers shared by the generated plugin code for moving values across the C
// boundary. Output values are copied out of MAVSDK-owned memory so the caller
// can hand the C struct straight to its `_destroy` function; input values are
// allocated by us and freed by `CScope`.

extension String {
    /// Copies a MAVSDK-owned string. A null pointer becomes an empty string,
    /// matching how the other bindings treat unset string fields.
    init(mavsdk pointer: UnsafeMutablePointer<CChar>?) {
        guard let pointer else {
            self = ""
            return
        }
        self = String(cString: pointer)
    }
}

extension Array {
    /// Copies a MAVSDK-owned array laid out as a pointer plus an element count.
    init(mavsdk pointer: UnsafeMutablePointer<Element>?, count: Int) {
        guard let pointer, count > 0 else {
            self = []
            return
        }
        self = Array(UnsafeBufferPointer(start: pointer, count: count))
    }

    /// Copies a MAVSDK-owned array, converting each element on the way out.
    init<C>(
        mavsdk pointer: UnsafeMutablePointer<C>?,
        count: Int,
        transform: (C) -> Element
    ) {
        guard let pointer, count > 0 else {
            self = []
            return
        }
        self = UnsafeBufferPointer(start: pointer, count: count).map(transform)
    }
}

extension Data {
    init(mavsdk pointer: UnsafeMutablePointer<UInt8>?, count: Int) {
        guard let pointer, count > 0 else {
            self = Data()
            return
        }
        self = Data(bytes: pointer, count: count)
    }
}

/// Owns the C memory backing the arguments of a single call.
///
/// MAVSDK copies string and array arguments into C++ types before the wrapper
/// returns — including for the `_async` entry points, which forward to the C++
/// plugin synchronously — so everything allocated here can be freed as soon as
/// the call completes. Declaring a `CScope` local to the calling function does
/// exactly that.
final class CScope {
    private var allocations: [UnsafeMutableRawPointer] = []

    /// Returns a NUL-terminated copy of `string`, owned by this scope.
    func cString(_ string: String) -> UnsafeMutablePointer<CChar> {
        let utf8 = Array(string.utf8CString)
        let buffer = UnsafeMutablePointer<CChar>.allocate(capacity: utf8.count)
        buffer.update(from: utf8, count: utf8.count)
        allocations.append(UnsafeMutableRawPointer(buffer))
        return buffer
    }

    /// Returns a copy of `elements` as a C array, owned by this scope.
    /// An empty array yields `nil`, which the C API reads as a zero-length array.
    func array<Element>(_ elements: [Element]) -> UnsafeMutablePointer<Element>? {
        guard !elements.isEmpty else { return nil }
        let buffer = UnsafeMutablePointer<Element>.allocate(capacity: elements.count)
        buffer.update(from: elements, count: elements.count)
        allocations.append(UnsafeMutableRawPointer(buffer))
        return buffer
    }

    /// Returns a copy of `data` as a C byte buffer, owned by this scope.
    func bytes(_ data: Data) -> UnsafeMutablePointer<UInt8>? {
        array(Array(data))
    }

    // Struct fields are plain `char*`/`T*` while function parameters are
    // `const`-qualified, and Swift will not silently convert an optional
    // mutable pointer to an optional immutable one. These are the same
    // allocations, typed for the argument position.

    func constCString(_ string: String) -> UnsafePointer<CChar> {
        UnsafePointer(cString(string))
    }

    func constArray<Element>(_ elements: [Element]) -> UnsafePointer<Element>? {
        array(elements).map { UnsafePointer($0) }
    }

    deinit {
        for allocation in allocations {
            allocation.deallocate()
        }
    }
}
