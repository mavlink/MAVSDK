import Foundation
import Mavsdk

/// Pretends to be a camera component, answering the commands a ground station
/// sends. Run this first, then `camera-client` in another terminal.
func cameraServer(connectionURL: String) async throws {
    print("=== MAVSDK-Swift CameraServer ===\n")

    let url = connectionURL == defaultConnectionURL ? cameraServerURL : connectionURL

    // This process is the camera, so it announces itself as one.
    let mavsdk = Mavsdk(componentType: .camera)
    print("Binding to \(url)...")
    try await mavsdk.addAnyConnection(url)
    print("✓ Listening\n")

    let server = try mavsdk.serverComponent().cameraServer
    let state = CameraState()

    // Every handler has to be in place before the camera is advertised,
    // otherwise a client can ask something nobody is listening for.
    let handlers = subscribe(to: server, state: state)

    try server.setInProgress(inProgress: false)

    try server.setInformation(
        information: CameraServer.Information(
            vendorName: "MAVSDK",
            modelName: "Example Camera Server",
            firmwareVersion: "1.0.0",
            focalLengthMm: 3.0,
            horizontalSensorSizeMm: 3.68,
            verticalSensorSizeMm: 2.76,
            horizontalResolutionPx: 3280,
            verticalResolutionPx: 2464,
            lensId: 0,
            definitionFileVersion: 0,
            definitionFileUri: "",
            imageInVideoModeSupported: false,
            videoInImageModeSupported: false
        )
    )
    print("✓ Camera advertised — ready for clients\n")

    print("Serving — Ctrl+C to stop")
    for await _ in AsyncStream<Never>.never {}
    handlers.forEach { $0.cancel() }
}

private let cameraServerURL = "udpin://0.0.0.0:14030"

/// What the fake camera pretends to be doing.
private actor CameraState {
    private(set) var imageCount: Int32 = 0
    private(set) var isCapturing = false
    private(set) var isRecording = false
    private var recordingStarted: Date?

    func beginCapture() { isCapturing = true }
    func endCapture() {
        isCapturing = false
        imageCount += 1
    }

    func startRecording() {
        isRecording = true
        recordingStarted = Date()
    }
    func stopRecording() {
        isRecording = false
        recordingStarted = nil
    }

    var recordingSeconds: Float {
        guard let recordingStarted else { return 0 }
        return Float(Date().timeIntervalSince(recordingStarted))
    }
}

private func subscribe(to server: CameraServer, state: CameraState) -> [Task<Void, Never>] {
    var tasks: [Task<Void, Never>] = []

    tasks.append(
        Task {
            for await index in server.takePhoto {
                print("Taking photo \(index)")
                await state.beginCapture()
                try? server.setInProgress(inProgress: true)
                try? await Task.sleep(for: .milliseconds(500))
                await state.endCapture()
                try? server.setInProgress(inProgress: false)

                try? server.respondTakePhoto(
                    takePhotoFeedback: .ok,
                    captureInfo: CameraServer.CaptureInfo(
                        position: CameraServer.Position(
                            latitudeDeg: 0,
                            longitudeDeg: 0,
                            absoluteAltitudeM: 0,
                            relativeAltitudeM: 0
                        ),
                        attitudeQuaternion: CameraServer.Quaternion(w: 1, x: 0, y: 0, z: 0),
                        timeUtcUs: UInt64(Date().timeIntervalSince1970 * 1_000_000),
                        isSuccess: true,
                        index: index,
                        fileUrl: ""
                    )
                )
            }
        })

    tasks.append(
        Task {
            for await _ in server.startVideo {
                print("Start recording")
                await state.startRecording()
                try? server.respondStartVideo(startVideoFeedback: .ok)
            }
        })

    tasks.append(
        Task {
            for await _ in server.stopVideo {
                print("Stop recording")
                await state.stopRecording()
                try? server.respondStopVideo(stopVideoFeedback: .ok)
            }
        })

    tasks.append(
        Task {
            for await streamId in server.startVideoStreaming {
                print("Start streaming \(streamId)")
                try? server.respondStartVideoStreaming(startVideoStreamingFeedback: .ok)
            }
        })

    tasks.append(
        Task {
            for await streamId in server.stopVideoStreaming {
                print("Stop streaming \(streamId)")
                try? server.respondStopVideoStreaming(stopVideoStreamingFeedback: .ok)
            }
        })

    tasks.append(
        Task {
            for await mode in server.setMode {
                print("Set mode \(mode)")
                try? server.respondSetMode(setModeFeedback: .ok)
            }
        })

    tasks.append(
        Task {
            for await _ in server.storageInformation {
                let totalMib: Float = 4 * 1024 * 1024
                try? server.respondStorageInformation(
                    storageInformationFeedback: .ok,
                    storageInformation: CameraServer.StorageInformation(
                        usedStorageMib: 100,
                        availableStorageMib: totalMib - 100,
                        totalStorageMib: totalMib,
                        storageStatus: .formatted,
                        storageId: 1,
                        storageType: .microsd,
                        readSpeedMibS: 0,
                        writeSpeedMibS: 0
                    )
                )
            }
        })

    tasks.append(
        Task {
            for await _ in server.captureStatus {
                let isRecording = await state.isRecording
                try? server.respondCaptureStatus(
                    captureStatusFeedback: .ok,
                    captureStatus: CameraServer.CaptureStatus(
                        imageIntervalS: 0,
                        recordingTimeS: await state.recordingSeconds,
                        availableCapacityMib: 0,
                        imageStatus: await state.isCapturing ? .captureInProgress : .idle,
                        videoStatus: isRecording ? .captureInProgress : .idle,
                        imageCount: await state.imageCount
                    )
                )
            }
        })

    tasks.append(
        Task {
            for await storageId in server.formatStorage {
                print("Format storage \(storageId)")
                try? server.respondFormatStorage(formatStorageFeedback: .ok)
            }
        })

    tasks.append(
        Task {
            for await _ in server.resetSettings {
                print("Reset settings")
                try? server.respondResetSettings(resetSettingsFeedback: .ok)
            }
        })

    return tasks
}

extension AsyncStream where Element == Never {
    /// A stream that never produces anything, for waiting indefinitely.
    static var never: AsyncStream<Never> {
        AsyncStream { _ in }
    }
}
