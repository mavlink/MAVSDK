import Foundation
import Mavsdk

/// `udpin://` needs an explicit interface — `udpin://:14540` is rejected.
let defaultConnectionURL = "udpin://0.0.0.0:14540"

/// Connects and waits for an autopilot, which is how nearly every example starts.
///
/// The system keeps the connection up, so there is no need to return the
/// `Mavsdk` as well.
func connect(
    to connectionURL: String,
    as componentType: ComponentType = .groundStation,
    timeout: Duration = .seconds(10)
) async throws -> System {
    let mavsdk = Mavsdk(componentType: componentType)

    print("Connecting to \(connectionURL)...")
    try await mavsdk.addAnyConnection(connectionURL)

    print("Waiting for an autopilot...")
    let drone = try await mavsdk.firstAutopilot(timeout: timeout)
    print("✓ Autopilot found (system \(drone.systemID))\n")

    return drone
}

/// Waits until the vehicle is happy to be armed.
///
/// Arming is refused until there is a position estimate, so waiting on the
/// health report beats retrying the arm command and hoping.
func waitUntilReadyToArm(_ drone: System) async {
    if drone.telemetry.currentHealthAllOk() {
        return
    }

    print("Waiting for the vehicle to be ready to arm...")
    for await health in drone.telemetry.health
    where health.isGlobalPositionOk && health.isHomePositionOk {
        break
    }
    print("✓ Ready\n")
}

extension Double {
    /// Fixed-point formatting, to keep the output readable.
    func formatted(_ decimals: Int) -> String {
        String(format: "%.\(decimals)f", self)
    }
}

extension Float {
    func formatted(_ decimals: Int) -> String {
        String(format: "%.\(decimals)f", self)
    }
}
