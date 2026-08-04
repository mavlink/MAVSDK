// swift-tools-version: 6.0

import Foundation
import PackageDescription

// This manifest lives at the repository root because SwiftPM only recognises a
// package there; the sources it points at are under swift/.
//
// CMavsdk is the C API from c/, which Swift imports directly.
// Where its implementation comes from depends on how the package is being used:
//
//  1. MAVSDK_XCFRAMEWORK=/path/to/cmavsdk.xcframework: an explicit override,
//     useful when testing a locally packaged build.
//  2. swift/Frameworks/cmavsdk.xcframework: what a release drops in place.
//  3. Otherwise the headers in c/src/cmavsdk, which is enough to build and
//     typecheck the library. Linking then needs a locally built libcmavsdk.

// SwiftPM insists that a binary target's path be relative to the package root,
// so an absolute override is made relative before use.
func packageRelative(_ path: String) -> String {
    let root = Context.packageDirectory.hasSuffix("/")
        ? Context.packageDirectory : Context.packageDirectory + "/"
    return path.hasPrefix(root) ? String(path.dropFirst(root.count)) : path
}

let xcframeworkPath = packageRelative(
    ProcessInfo.processInfo.environment["MAVSDK_XCFRAMEWORK"]
        ?? "swift/Frameworks/cmavsdk.xcframework"
)

let cmavsdk: Target =
    FileManager.default.fileExists(
        atPath: Context.packageDirectory + "/" + xcframeworkPath + "/Info.plist"
    )
    ? .binaryTarget(name: "CMavsdk", path: xcframeworkPath)
    : .target(
        name: "CMavsdk",
        path: "swift/Sources/CMavsdk",
        sources: ["shim.c"],
        publicHeadersPath: "include"
    )

// Linking against a locally built libcmavsdk needs a search path, which SwiftPM
// only accepts as an unsafe flag. Unsafe flags would make this package
// unusable as a dependency, so they are added only when the variable is set —
// which is to say, never for anyone consuming a release.
//
// With a shared libcmavsdk:
//
//     MAVSDK_LIBRARY_PATH=$(pwd)/c/build/install/lib swift test
//
// With a static one, MAVSDK and its dependencies have to be named too; see
// swift/README.md for the full incantation:
//
//     MAVSDK_LINK_FLAGS="-L... -lmavsdk -lcurl ..." swift test
let environment = ProcessInfo.processInfo.environment
var localLinkFlags: [String] = []

if let libraryPath = environment["MAVSDK_LIBRARY_PATH"] {
    localLinkFlags += ["-L\(libraryPath)", "-lcmavsdk", "-Xlinker", "-rpath", "-Xlinker", libraryPath]
}
if let extraFlags = environment["MAVSDK_LINK_FLAGS"] {
    localLinkFlags += extraFlags.split(separator: " ").map(String.init)
}

let linkerSettings: [LinkerSetting] =
    localLinkFlags.isEmpty ? [] : [.unsafeFlags(localLinkFlags)]

let package = Package(
    name: "Mavsdk",
    platforms: [
        .iOS(.v16),
        .macOS(.v13),
    ],
    products: [
        .library(name: "Mavsdk", targets: ["Mavsdk"])
    ],
    targets: [
        cmavsdk,
        .target(
            name: "Mavsdk",
            dependencies: ["CMavsdk"],
            path: "swift/Sources/Mavsdk",
            // What the statically linked MAVSDK and its dependencies pull in:
            // the C++ runtime, zlib and the resolver for curl, and the system
            // frameworks curl reaches for on Apple platforms. LDAP is macOS
            // only — there is no such framework on iOS, where curl is built
            // without it.
            linkerSettings: [
                .linkedLibrary("c++"),
                .linkedLibrary("z"),
                .linkedLibrary("resolv"),
                .linkedFramework("Security"),
                .linkedFramework("CoreFoundation"),
                .linkedFramework("SystemConfiguration"),
                .linkedFramework("LDAP", .when(platforms: [.macOS])),
            ] + linkerSettings
        ),
        .testTarget(
            name: "MavsdkTests",
            dependencies: ["Mavsdk"],
            path: "swift/Tests/MavsdkTests"
        ),
    ]
)
