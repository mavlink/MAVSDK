// swift-tools-version: 6.0

import PackageDescription

// One executable with a subcommand per example, mirroring kt/examples/cli-jvm.
// Kept separate from the library's own manifest so that stays free of
// executable targets. See ../README.md for how to point it at a libcmavsdk.
let package = Package(
    name: "mavsdk-examples",
    platforms: [
        .macOS(.v13)
    ],
    dependencies: [
        .package(path: "../..")
    ],
    targets: [
        .executableTarget(
            name: "mavsdk-examples",
            dependencies: [.product(name: "Mavsdk", package: "mavsdk")],
            path: "Sources/mavsdk-examples"
        )
    ]
)
