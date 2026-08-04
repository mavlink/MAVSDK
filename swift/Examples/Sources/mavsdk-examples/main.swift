import Foundation
import Mavsdk

// Entry point for all the examples. Pick one by name:
//
//     swift run mavsdk-examples telemetry
//     swift run mavsdk-examples fly-mission udpin://0.0.0.0:14540
//
// Against the simulator:
//
//     docker run --rm -it jonasvautherin/px4-gazebo-headless:latest

struct Example {
    let run: (String) async throws -> Void
    /// Whether the example arms the vehicle and flies it. Only ever point
    /// those at a simulator unless you mean it.
    let flies: Bool
    let summary: String
}

let examples: [String: Example] = [
    "takeoff-and-land": Example(
        run: takeoffAndLand,
        flies: true,
        summary: "Arm, take off, hover, land"
    ),
    "telemetry": Example(
        run: telemetry,
        flies: true,
        summary: "Stream position while flying a short hop"
    ),
    "fly-mission": Example(
        run: flyMission,
        flies: true,
        summary: "Upload a waypoint mission, run it, pause, resume, RTL"
    ),
    "params": Example(
        run: params,
        flies: false,
        summary: "Read and write vehicle parameters"
    ),
    "calibrate": Example(
        run: calibrate,
        flies: false,
        summary: "Run the sensor calibrations (wants real hardware)"
    ),
    "camera-client": Example(
        run: cameraClient,
        flies: false,
        summary: "Drive a camera; pairs with camera-server"
    ),
    "camera-server": Example(
        run: cameraServer,
        flies: false,
        summary: "Act as a camera component; run this first"
    ),
]

// Top-level state is main-actor isolated under the Swift 6 language mode, so
// anything reading it has to be too.
@MainActor
func printUsage() {
    print("Usage: swift run mavsdk-examples <example> [connection-url]")
    print()
    print("Examples:")
    for name in examples.keys.sorted() {
        let example = examples[name]!
        let marker = example.flies ? " [flies]" : ""
        print(
            "  \(name.padding(toLength: 18, withPad: " ", startingAt: 0))\(example.summary)\(marker)"
        )
    }
    print()
    print("Anything marked [flies] arms the vehicle and takes off — simulator only.")
    print("The connection URL defaults to \(defaultConnectionURL).")
}

let arguments = CommandLine.arguments

guard arguments.count > 1 else {
    printUsage()
    exit(1)
}

let name = arguments[1]

guard let example = examples[name] else {
    print("Unknown example: \(name)")
    print()
    printUsage()
    exit(1)
}

let connectionURL = arguments.count > 2 ? arguments[2] : defaultConnectionURL

do {
    try await example.run(connectionURL)
} catch {
    print("✗ \(error)")
    exit(1)
}
