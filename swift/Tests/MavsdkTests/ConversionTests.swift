import CMavsdk
import XCTest

@testable import Mavsdk

/// Checks the boundary between Swift and the C API. These need a MAVSDK
/// library to link against but no vehicle, so they exercise the type
/// conversions rather than any MAVLink behaviour.
final class ConversionTests: XCTestCase {

    // MARK: - Enums

    /// The generated enums hard-code the ordinals from the proto file. If a
    /// value were ever inserted rather than appended, the Swift and C sides
    /// would silently disagree — so compare them against the real constants.
    func testEnumsMatchCConstants() {
        XCTAssertEqual(Action.Result.success.rawValue, MAVSDK_ACTION_RESULT_SUCCESS.rawValue)
        XCTAssertEqual(Action.Result.noSystem.rawValue, MAVSDK_ACTION_RESULT_NO_SYSTEM.rawValue)
        XCTAssertEqual(
            Action.Result.commandDenied.rawValue,
            MAVSDK_ACTION_RESULT_COMMAND_DENIED.rawValue
        )
        XCTAssertEqual(
            Telemetry.FixType.rtkFixed.rawValue,
            MAVSDK_TELEMETRY_FIX_TYPE_RTK_FIXED.rawValue
        )
        XCTAssertEqual(
            ComponentType.groundStation.rawValue, MAVSDK_COMPONENT_TYPE_GROUND_STATION.rawValue)
        XCTAssertEqual(
            Telemetry.MavFrame.bodyNed.rawValue,
            MAVSDK_TELEMETRY_ODOMETRY_MAV_FRAME_BODY_NED.rawValue)
        XCTAssertEqual(Telemetry.MavFrame.bodyNed.rawValue, 8)
        XCTAssertEqual(Vehicle.multicopter.rawValue, MAVSDK_VEHICLE_MULTICOPTER.rawValue)
    }

    /// An unrecognised value must not trap — a newer vehicle may report one.
    func testUnknownEnumValueFallsBack() {
        let outOfRange = mavsdk_action_result_t(9999)
        XCTAssertEqual(Action.Result(outOfRange), .unknown)
    }

    func testEnumRoundTripsThroughC() {
        for result in Telemetry.FixType.allCases {
            XCTAssertEqual(Telemetry.FixType(result.cValue), result)
        }
    }

    // MARK: - Structs

    func testPlainStructRoundTrip() {
        let position = Telemetry.Position(
            latitudeDeg: 47.397_742,
            longitudeDeg: 8.545_594,
            absoluteAltitudeM: 488.5,
            relativeAltitudeM: 12.25
        )

        let scope = CScope()
        XCTAssertEqual(Telemetry.Position(position.toC(scope)), position)
    }

    /// Strings are the interesting case: `toC` allocates them and the scope
    /// frees them, so the round trip has to copy on the way back out.
    func testStructWithStringRoundTrip() {
        let statusText = Telemetry.StatusText(type: .warning, text: "Preflight check failed")

        let scope = CScope()
        let restored = Telemetry.StatusText(statusText.toC(scope))

        XCTAssertEqual(restored.text, "Preflight check failed")
        XCTAssertEqual(restored.type, .warning)
    }

    /// The same defaults as in C++.
    func testStructDefaults() {
        XCTAssertTrue(Telemetry.Position().latitudeDeg.isNaN)
        XCTAssertEqual(Telemetry.StatusText(), .init(type: .debug, text: ""))
        XCTAssertFalse(Telemetry.Health().isArmable)
        XCTAssertEqual(Mission.MissionPlan().missionItems, [])
        XCTAssertEqual(Mission.MissionItem().cameraAction, .none)
    }

    func testStructWithArrayRoundTrip() {
        let plan = Mission.MissionPlan(missionItems: [
            missionItem(latitude: 47.1, longitude: 8.1),
            missionItem(latitude: 47.2, longitude: 8.2),
            missionItem(latitude: 47.3, longitude: 8.3),
        ])

        let scope = CScope()
        let restored = Mission.MissionPlan(plan.toC(scope))

        XCTAssertEqual(restored.missionItems.count, 3)
        XCTAssertEqual(restored.missionItems.map(\.latitudeDeg), [47.1, 47.2, 47.3])
        XCTAssertEqual(restored, plan)
    }

    func testEmptyArrayRoundTrip() {
        let scope = CScope()
        let restored = Mission.MissionPlan(Mission.MissionPlan(missionItems: []).toC(scope))
        XCTAssertEqual(restored.missionItems, [])
    }

    /// A null `char*` is what MAVSDK gives us for an unset string field.
    func testNullStringBecomesEmpty() {
        XCTAssertEqual(String(mavsdk: nil), "")
    }

    func testNullArrayBecomesEmpty() {
        XCTAssertEqual(Array<Float>(mavsdk: nil, count: 0), [])
        XCTAssertEqual(Array<Float>(mavsdk: nil, count: 7), [])
    }

    // MARK: - Core

    func testVersionIsReported() {
        let mavsdk = Mavsdk(componentType: .groundStation)
        XCTAssertFalse(mavsdk.version.isEmpty)
    }

    func testConfigurationProperties() {
        let configuration = Configuration(
            systemID: 42,
            componentID: 190,
            alwaysSendHeartbeats: true
        )

        XCTAssertEqual(configuration.systemID, 42)
        XCTAssertEqual(configuration.componentID, 190)
        XCTAssertTrue(configuration.alwaysSendHeartbeats)

        configuration.systemID = 7
        XCTAssertEqual(configuration.systemID, 7)
    }

    func testNoSystemsBeforeConnecting() {
        let mavsdk = Mavsdk(componentType: .groundStation)
        XCTAssertTrue(mavsdk.systems.isEmpty)
    }

    func testFirstAutopilotTimesOut() async {
        let mavsdk = Mavsdk(componentType: .groundStation)
        do {
            _ = try await mavsdk.firstAutopilot(timeout: .milliseconds(200))
            XCTFail("Expected no system to be found")
        } catch {
            XCTAssertEqual(error, .noSystem)
        }
    }

    /// Connecting to a URL that cannot be parsed should throw rather than trap.
    func testInvalidConnectionURLThrows() async {
        let mavsdk = Mavsdk(componentType: .groundStation)
        do {
            try await mavsdk.addAnyConnection("not-a-valid-url")
            XCTFail("Expected the connection to be rejected")
        } catch {
            guard case .connection = error else {
                return XCTFail("Unexpected error: \(error)")
            }
        }
    }

    // MARK: - Helpers

    private func missionItem(latitude: Double, longitude: Double) -> Mission.MissionItem {
        Mission.MissionItem(
            latitudeDeg: latitude,
            longitudeDeg: longitude,
            relativeAltitudeM: 10,
            speedMS: 5,
            isFlyThrough: true,
            gimbalPitchDeg: 0,
            gimbalYawDeg: 0,
            cameraAction: .none,
            loiterTimeS: 0,
            cameraPhotoIntervalS: 0,
            acceptanceRadiusM: 1,
            yawDeg: 0,
            cameraPhotoDistanceM: 0,
            vehicleAction: .none
        )
    }
}
