import Foundation
import Mavsdk

/// Runs the sensor calibrations.
///
/// Best pointed at real hardware: PX4 SITL reports calibration as unsupported,
/// which the example prints rather than treating as a crash.
func calibrate(connectionURL: String) async throws {
    print("=== MAVSDK-Swift Calibrate ===\n")

    let (_, drone) = try await connect(to: connectionURL)
    let calibration = drone.calibration

    await run("gyro", calibration.calibrateGyro())
    await run("accelerometer", calibration.calibrateAccelerometer())
    await run("magnetometer", calibration.calibrateMagnetometer())
}

/// Calibration reports progress until it finishes, so it is a stream that
/// either completes or throws.
private func run(
    _ name: String,
    _ progress: AsyncThrowingStream<Calibration.ProgressData, Error>
) async {
    print("Calibrating \(name)...")
    do {
        for try await update in progress {
            if update.hasProgress {
                print("  progress: \((update.progress * 100).formatted(0))%")
            }
            if update.hasStatusText {
                print("  \(update.statusText)")
            }
        }
        print("✓ \(name) calibration succeeded\n")
    } catch let error as Calibration.Failure {
        print("✗ \(name) calibration failed: \(error.result)\n")
    } catch {
        print("✗ \(name) calibration failed: \(error)\n")
    }
}
