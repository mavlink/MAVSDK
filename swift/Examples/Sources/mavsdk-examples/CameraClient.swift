import Foundation
import Mavsdk

/// Drives a camera from the ground-station side.
///
/// Pairs with `camera-server`: start that first, then run this. The default
/// URL is the camera port rather than the autopilot one.
func cameraClient(connectionURL: String) async throws {
    print("=== MAVSDK-Swift CameraClient ===\n")

    let url = connectionURL == defaultConnectionURL ? cameraClientURL : connectionURL

    let mavsdk = Mavsdk(componentType: .groundStation)
    print("Connecting to \(url)...")
    try await mavsdk.addAnyConnection(url)

    // A camera is a component rather than an autopilot, so wait for a system
    // that reports one instead of using firstAutopilot.
    print("Waiting for a camera system...")
    var cameraSystem: System?
    for await system in mavsdk.newSystems where system.hasCamera() {
        cameraSystem = system
        break
    }
    guard let drone = cameraSystem else {
        print("✗ No camera system appeared")
        return
    }
    print("✓ Camera system found (system \(drone.systemID))\n")

    let camera = drone.camera

    let storageReporter = Task {
        for await update in camera.storage {
            print(
                "  [storage] total=\(update.storage.totalStorageMib.formatted(0)) MiB"
                    + " used=\(update.storage.usedStorageMib.formatted(0)) MiB"
                    + " available=\(update.storage.availableStorageMib.formatted(0)) MiB"
            )
        }
    }

    // The camera list arrives on a subscription; give it a moment before
    // falling back to the conventional first-camera component ID.
    var componentId: Int32 = 100
    let discovered = await firstCameraList(from: camera, within: .seconds(5))
    if let list = discovered, let first = list.cameras.first {
        print("Cameras discovered (\(list.cameras.count)):")
        for information in list.cameras {
            print("  \(information.vendorName) \(information.modelName)")
        }
        componentId = first.componentId
    } else {
        print("No camera list within 5s, assuming component \(componentId)")
    }
    print("Using component \(componentId)\n")

    try await operate(camera, componentId: componentId)

    print("\nListening for storage updates — Ctrl+C to stop")
    try await Task.sleep(for: .seconds(30))
    storageReporter.cancel()
}

private let cameraClientURL = "udpout://127.0.0.1:14030"

/// Waits for the first non-empty camera list, giving up after `timeout`.
///
/// Racing the subscription against a sleep is the usual way to put a deadline
/// on an `AsyncSequence`; cancelling the group ends the subscription, which
/// unsubscribes.
private func firstCameraList(
    from camera: Camera,
    within timeout: Duration
) async -> Camera.CameraList? {
    await withTaskGroup(of: Camera.CameraList?.self) { group in
        group.addTask {
            for await list in camera.cameraList where !list.cameras.isEmpty {
                return list
            }
            return nil
        }
        group.addTask {
            try? await Task.sleep(for: timeout)
            return nil
        }

        let first = await group.next() ?? nil
        group.cancelAll()
        return first
    }
}

private func operate(_ camera: Camera, componentId: Int32) async throws {
    print("Photo mode...")
    try await camera.setMode(componentId: componentId, mode: .photo)

    print("Taking a photo...")
    try await camera.takePhoto(componentId: componentId)

    print("Video mode...")
    try await camera.setMode(componentId: componentId, mode: .video)

    print("Recording...")
    try await camera.startVideo(componentId: componentId)
    try await Task.sleep(for: .seconds(2))
    try await camera.stopVideo(componentId: componentId)

    print("Streaming...")
    try await camera.startVideoStreaming(componentId: componentId, streamId: 0)
    try await camera.stopVideoStreaming(componentId: componentId, streamId: 0)

    print("Formatting storage...")
    try await camera.formatStorage(componentId: componentId, storageId: 0)

    print("Resetting settings...")
    try await camera.resetSettings(componentId: componentId)
}
