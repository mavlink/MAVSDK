import Foundation
import Mavsdk

/// Uploads a waypoint mission, runs it, pauses partway, resumes, and returns
/// to launch.
func flyMission(connectionURL: String) async throws {
    print("=== MAVSDK-Swift FlyMission ===\n")

    let (_, drone) = try await connect(to: connectionURL)
    let mission = drone.mission

    await waitUntilReadyToArm(drone)

    let plan = Mission.MissionPlan(missionItems: [
        missionItem(latitude: 47.398_170_327_054_473, longitude: 8.545_649_021_863_965_8),
        missionItem(
            latitude: 47.398_241_338_125_118,
            longitude: 8.545_536_011_457_443_2,
            gimbalPitchDeg: 0,
            gimbalYawDeg: -60,
            cameraAction: .takePhoto
        ),
        missionItem(
            latitude: 47.398_139_363_821_485,
            longitude: 8.545_384_615_659_713_7,
            gimbalPitchDeg: -45,
            cameraAction: .startPhotoInterval
        ),
        missionItem(
            latitude: 47.398_058_617_228_855,
            longitude: 8.545_461_803_674_697_9,
            gimbalPitchDeg: -90,
            gimbalYawDeg: 30,
            cameraAction: .stopPhotoInterval
        ),
        missionItem(
            latitude: 47.398_100_366_082_858,
            longitude: 8.545_696_914_196_014_4,
            gimbalPitchDeg: -45,
            gimbalYawDeg: -30,
            cameraAction: .startVideo
        ),
        missionItem(
            latitude: 47.398_001_890_458_097,
            longitude: 8.545_557_618_141_174_3,
            cameraAction: .stopVideo
        ),
    ])

    // The progress-reporting upload is a stream that ends when the transfer
    // completes, or throws if the vehicle rejects it.
    print("Uploading \(plan.missionItems.count) mission items...")
    for try await progress in mission.uploadMissionWithProgress(missionPlan: plan) {
        print("  upload: \((progress.progress * 100).formatted(0))%")
    }
    print("✓ Mission uploaded\n")

    print("Arming...")
    try await drone.action.arm()

    // Watch progress in the background so the mission can be paused partway.
    let reachedItemTwo = Reached()
    let progressReporter = Task {
        for await progress in mission.missionProgress {
            print("  mission: \(progress.current) / \(progress.total)")
            if progress.current >= 2 {
                await reachedItemTwo.signal()
            }
        }
    }

    print("Starting mission...")
    try await mission.startMission()

    await reachedItemTwo.wait()

    print("\nPausing...")
    try await mission.pauseMission()
    try await Task.sleep(for: .seconds(5))

    print("Resuming...")
    try await mission.startMission()

    while try !mission.isMissionFinished() {
        try await Task.sleep(for: .seconds(1))
    }
    progressReporter.cancel()

    print("\nReturning to launch...")
    try await drone.action.returnToLaunch()

    for await armed in drone.telemetry.armed where !armed {
        break
    }
    print("\n✓ Disarmed — done")
}

/// Most of a mission item is the same from waypoint to waypoint, so only the
/// parts that vary are spelled out at the call sites.
private func missionItem(
    latitude: Double,
    longitude: Double,
    gimbalPitchDeg: Float = 20,
    gimbalYawDeg: Float = 60,
    cameraAction: Mission.CameraAction = .none
) -> Mission.MissionItem {
    Mission.MissionItem(
        latitudeDeg: latitude,
        longitudeDeg: longitude,
        relativeAltitudeM: 10,
        speedMS: 5,
        isFlyThrough: false,
        gimbalPitchDeg: gimbalPitchDeg,
        gimbalYawDeg: gimbalYawDeg,
        cameraAction: cameraAction,
        loiterTimeS: 0,
        cameraPhotoIntervalS: 1,
        acceptanceRadiusM: 1,
        yawDeg: 0,
        cameraPhotoDistanceM: 0,
        vehicleAction: .none
    )
}

/// A one-shot latch, so the main flow can wait for something the progress
/// subscription noticed.
private actor Reached {
    private var isSignalled = false
    private var waiters: [CheckedContinuation<Void, Never>] = []

    func signal() {
        guard !isSignalled else { return }
        isSignalled = true
        for waiter in waiters {
            waiter.resume()
        }
        waiters.removeAll()
    }

    func wait() async {
        guard !isSignalled else { return }
        await withCheckedContinuation { continuation in
            waiters.append(continuation)
        }
    }
}
