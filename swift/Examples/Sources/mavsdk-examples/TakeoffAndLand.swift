import Foundation
import Mavsdk

/// Arms, takes off, hovers, and lands again.
func takeoffAndLand(connectionURL: String) async throws {
    print("=== MAVSDK-Swift TakeoffAndLand ===\n")

    let (mavsdk, drone) = try await connect(to: connectionURL)
    print("MAVSDK \(mavsdk.version)\n")

    await waitUntilReadyToArm(drone)

    // Report altitude for as long as the flight lasts. Cancelling the task
    // ends the subscription.
    let altitudeReporter = Task {
        for await position in drone.telemetry.position {
            print("  altitude: \(position.relativeAltitudeM.formatted(1)) m")
        }
    }

    print("Arming...")
    try await drone.action.arm()

    print("Taking off...")
    try await drone.action.takeoff()
    try await Task.sleep(for: .seconds(10))

    print("Landing...")
    try await drone.action.land()

    // The vehicle's own view of whether it is flying beats guessing how long
    // the descent takes.
    for await inAir in drone.telemetry.inAir where !inAir {
        break
    }

    altitudeReporter.cancel()
    print("\n✓ Landed")
}
