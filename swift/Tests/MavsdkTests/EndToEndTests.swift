import XCTest

@testable import Mavsdk

final class EndToEndTests: XCTestCase {

    func testPositionArrives() async throws {
        let link = try await Link(port: 17110) { _ = $0.telemetryServer }
        defer { link.close() }
        XCTAssertEqual(link.drone.systemID, 1)

        let received = try await whilePublishingPosition(from: link.autopilot) {
            try await withTimeout { await link.drone.telemetry.position.first { _ in true } }
        }
        let position = try XCTUnwrap(received)
        XCTAssertEqual(position.latitudeDeg, 47.398, accuracy: 1e-6)
        XCTAssertEqual(position.longitudeDeg, 8.546, accuracy: 1e-6)
        XCTAssertEqual(position.relativeAltitudeM, 10, accuracy: 1e-3)
        XCTAssertEqual(
            link.drone.telemetry.currentPosition().latitudeDeg, 47.398, accuracy: 1e-6)
    }

    /// More than one item: with a single one, a wrong count can look right.
    private let mission = [
        missionItem(seq: 0, command: 22, latitude: 47.398, longitude: 8.546, altitude: 10),
        missionItem(seq: 1, command: 16, latitude: 47.399, longitude: 8.547, altitude: 10),
        missionItem(seq: 2, command: 16, latitude: 47.400, longitude: 8.548, altitude: 20),
    ]

    func testMissionUpload() async throws {
        let incoming = Incoming()
        let link = try await Link(port: 17111) {
            incoming.stream = $0.missionRawServer.incomingMission
        }
        defer { link.close() }

        try await link.drone.missionRaw.uploadMission(missionItems: mission)

        let stream = try XCTUnwrap(incoming.stream)
        let plan = try await withTimeout { await stream.first { _ in true } }
        assertReceived(plan, mission)
    }

    func testMissionUploadWithProgress() async throws {
        let incoming = Incoming()
        let link = try await Link(port: 17112) {
            incoming.stream = $0.missionRawServer.incomingMission
        }
        defer { link.close() }

        var progress: [Float] = []
        let updates = link.drone.missionRaw.uploadMissionWithProgress(
            missionPlan: .init(missionItems: mission))
        for try await update in updates {
            progress.append(update.progress)
        }
        XCTAssertFalse(progress.isEmpty)
        XCTAssertEqual(progress, progress.sorted())

        let stream = try XCTUnwrap(incoming.stream)
        let plan = try await withTimeout { await stream.first { _ in true } }
        assertReceived(plan, mission)
    }

    /// `start` needs the setpoint from the line before.
    func testPluginKeepsItsState() async throws {
        let link = try await Link(port: 17113)
        defer { link.close() }

        do {
            try await link.drone.offboard.start()
            XCTFail("started without a setpoint")
        } catch {
            XCTAssertEqual(error.result, .noSetpointSet)
        }

        try link.drone.offboard.setVelocityNed(
            velocityNedYaw: .init(northMS: 0, eastMS: 0, downMS: 0, yawDeg: 0))
        do {
            try await link.drone.offboard.start()
        } catch {
            // Nothing here switches the mode, but the setpoint was there.
            XCTAssertNotEqual(error.result, .noSetpointSet)
        }
    }

    func testMessagesAreIntercepted() async throws {
        let link = try await Link(port: 17114)
        defer { link.close() }

        let message = try await withTimeout {
            await link.groundStation.incomingMessages.first { $0.messageName == "HEARTBEAT" }
        }
        XCTAssertEqual(message?.systemID, 1)
        XCTAssertTrue(message?.fieldsJSON.contains("autopilot") ?? false)
    }

    func testSigning() async throws {
        let key = Data(0..<32)
        let groundStation = Mavsdk(componentType: .groundStation)
        let autopilot = Mavsdk(componentType: .autopilot)
        XCTAssertFalse(groundStation.isSigningEnabled)
        try groundStation.enableSigning(secretKey: key)
        try autopilot.enableSigning(secretKey: key)
        XCTAssertTrue(groundStation.isSigningEnabled)

        let link = try await Link(port: 17115, groundStation: groundStation, autopilot: autopilot)
        link.close()
    }

    func testSigningWithAnotherKey() async throws {
        let groundStation = Mavsdk(componentType: .groundStation)
        let autopilot = Mavsdk(componentType: .autopilot)
        defer {
            groundStation.close()
            autopilot.close()
        }
        try groundStation.enableSigning(secretKey: Data(0..<32))
        try autopilot.enableSigning(secretKey: Data(1..<33))
        try await groundStation.addAnyConnection("udpin://0.0.0.0:17116")
        try await autopilot.addAnyConnection("udpout://127.0.0.1:17116")

        do {
            _ = try await groundStation.firstAutopilot(timeout: .seconds(3))
            XCTFail("discovered an autopilot with another key")
        } catch {
            XCTAssertEqual(error, .noSystem)
        }
    }

    func testTimesync() async throws {
        let groundStation = Mavsdk(componentType: .groundStation)
        defer { groundStation.close() }
        try await groundStation.addAnyConnection("raw://")
        let autopilot = FakeAutopilot()
        let running = Task { await autopilot.run(connectedTo: groundStation) }
        defer { running.cancel() }

        let drone = try await groundStation.firstAutopilot(timeout: .seconds(10))
        XCTAssertFalse(drone.currentTimesyncStatus().synced)
        let updates = drone.timesyncStatus
        drone.enableTimesync()
        let update = try await withTimeout { await updates.first { $0.synced } }
        let status = try XCTUnwrap(update)
        XCTAssertLessThan(abs(status.offsetNs - autopilot.expectedOffsetNs), 10_000_000)
        XCTAssertTrue(drone.currentTimesyncStatus().synced)
    }

    /// The two sides are only connected by passing on the bytes here.
    func testRawConnection() async throws {
        let groundStation = Mavsdk(componentType: .groundStation)
        let autopilot = Mavsdk(componentType: .autopilot)
        defer {
            groundStation.close()
            autopilot.close()
        }
        let fromGroundStation = groundStation.rawBytesToSend
        let fromAutopilot = autopilot.rawBytesToSend
        let forwarding = [
            Task { for await bytes in fromGroundStation { autopilot.receiveRawBytes(bytes) } },
            Task { for await bytes in fromAutopilot { groundStation.receiveRawBytes(bytes) } },
        ]
        defer { forwarding.forEach { $0.cancel() } }
        try await groundStation.addAnyConnection("raw://")
        try await autopilot.addAnyConnection("raw://")

        let drone = try await groundStation.firstAutopilot(timeout: .seconds(10))
        XCTAssertEqual(drone.systemID, 1)
    }
}

/// Hands the stream from the set up of a `Link` to the test.
private final class Incoming {
    var stream: AsyncStream<MissionRawServer.MissionPlan>?
}

/// The client and the server plugin have a type each for the same thing.
private func assertReceived(
    _ received: MissionRawServer.MissionPlan?, _ sent: [MissionRaw.MissionItem],
    line: UInt = #line
) {
    let received = (received?.missionItems ?? []).map {
        MissionRaw.MissionItem(
            seq: $0.seq, frame: $0.frame, command: $0.command, current: $0.current,
            autocontinue: $0.autocontinue, param1: $0.param1, param2: $0.param2,
            param3: $0.param3, param4: $0.param4, x: $0.x, y: $0.y, z: $0.z,
            missionType: $0.missionType)
    }
    XCTAssertEqual(received, sent, line: line)
}

private func missionItem(
    seq: UInt32, command: UInt32, latitude: Double, longitude: Double, altitude: Float
) -> MissionRaw.MissionItem {
    MissionRaw.MissionItem(
        seq: seq, frame: 3, command: command, current: seq == 0 ? 1 : 0, autocontinue: 1,
        param1: 0, param2: 0, param3: 0, param4: 0,
        x: Int32(latitude * 1e7), y: Int32(longitude * 1e7), z: altitude, missionType: 0)
}
