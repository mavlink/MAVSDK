import Foundation
import Mavsdk

/// Streams position during a short flight, and shows the cached accessors
/// alongside the subscriptions.
func telemetry(connectionURL: String) async throws {
    print("=== MAVSDK-Swift Telemetry ===\n")

    let (_, drone) = try await connect(to: connectionURL)

    await waitUntilReadyToArm(drone)

    let positionReporter = Task {
        for await position in drone.telemetry.position {
            print(
                "  position: lat=\(position.latitudeDeg.formatted(6))"
                    + " lon=\(position.longitudeDeg.formatted(6))"
                    + " alt=\(position.relativeAltitudeM.formatted(1))m"
            )
        }
    }

    print("Arming...")
    try await drone.action.arm()

    print("Taking off...")
    try await drone.action.takeoff()

    print("Flying for 10 seconds...\n")
    try await Task.sleep(for: .seconds(10))

    // The cached accessors return whatever arrived most recently, without
    // waiting for the next message.
    let position = drone.telemetry.currentPosition()
    print("\nLast known position:")
    print("  lat: \(position.latitudeDeg.formatted(6))")
    print("  lon: \(position.longitudeDeg.formatted(6))")
    print("  alt: \(position.relativeAltitudeM.formatted(1)) m")
    print("  battery: \(drone.telemetry.currentBattery().remainingPercent.formatted(2))")
    print("  flight mode: \(drone.telemetry.currentFlightMode())\n")

    print("Landing...")
    try await drone.action.land()

    print("Waiting for touchdown...")
    for await state in drone.telemetry.landedState {
        print("  landed state: \(state)")
        if state == .onGround {
            break
        }
    }

    positionReporter.cancel()
    print("\n✓ Flight complete")
}
