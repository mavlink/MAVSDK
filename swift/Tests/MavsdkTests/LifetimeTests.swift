import XCTest

@testable import Mavsdk

/// The orders in which Swift can let go of things. MAVSDK aborts if a system or
/// a plugin outlives the `Mavsdk` it came from, so most of these fail by
/// crashing.
final class LifetimeTests: XCTestCase {

    // MARK: - Identity

    func testServerComponentIsShared() throws {
        let mavsdk = Mavsdk(componentType: .camera)
        let component = try mavsdk.serverComponent()
        XCTAssertEqual(component, try mavsdk.serverComponent())
        XCTAssertEqual(component, try mavsdk.serverComponent(componentType: .camera))
        XCTAssertEqual(component, try mavsdk.serverComponent(componentID: 100))
        XCTAssertNotEqual(component, try mavsdk.serverComponent(instance: 1))
        // Two plugins would both answer every request.
        XCTAssertTrue(
            component.cameraServer.handle === (try mavsdk.serverComponent()).cameraServer.handle)
    }

    func testInvalidServerComponent() {
        let mavsdk = Mavsdk(componentType: .autopilot)
        XCTAssertThrowsError(try mavsdk.serverComponent(instance: 1)) {
            XCTAssertEqual($0 as? MavsdkError, .invalidServerComponent)
        }
    }

    func testSystemIsShared() async throws {
        let link = try await Link(port: 17130)
        defer { link.close() }
        XCTAssertEqual(link.groundStation.systems, [link.drone])
        XCTAssertTrue(
            link.drone.telemetry.handle === link.groundStation.systems[0].telemetry.handle)
        let new = try await withTimeout {
            await link.groundStation.newSystems.first { _ in true }
        }
        XCTAssertEqual(new, link.drone)
    }

    // MARK: - Closing

    func testUseAfterClose() async throws {
        let link = try await Link(port: 17131)
        let action = link.drone.action
        let telemetry = link.drone.telemetry
        link.close()
        link.close()

        do {
            try await action.arm()
            XCTFail("armed after close")
        } catch {
            XCTAssertNil(error.result)
            XCTAssertEqual(error.description, "Action.arm failed: Mavsdk is closed")
        }
        // The plugin was not used before.
        do {
            try link.drone.offboard.setVelocityNed(velocityNedYaw: .init())
            XCTFail("set a setpoint after close")
        } catch {
            XCTAssertNil(error.result)
        }
        do {
            for try await _ in link.drone.calibration.calibrateGyro() {}
            XCTFail("calibrated after close")
        } catch {
            XCTAssertNotNil(error as? Calibration.Failure)
        }
        XCTAssertTrue(telemetry.currentPosition().latitudeDeg.isNaN)
        let position = try await withTimeout { await telemetry.position.first { _ in true } }
        XCTAssertNil(position)

        XCTAssertFalse(link.drone.isConnected)
        XCTAssertEqual(link.groundStation.systems, [])
        XCTAssertThrowsError(try link.groundStation.serverComponent()) {
            XCTAssertEqual($0 as? MavsdkError, .closed)
        }
        do {
            try await link.groundStation.addAnyConnection("udpin://0.0.0.0:17131")
            XCTFail("connected after close")
        } catch {
            XCTAssertEqual(error, .closed)
        }
    }

    func testCloseEndsStreams() async throws {
        let link = try await Link(port: 17132)
        let drone = link.drone
        let groundStation = link.groundStation
        let consumers = [
            Task { for await _ in drone.telemetry.position {} },
            Task { for await _ in drone.connectionState {} },
            Task { for await _ in groundStation.newSystems {} },
            Task { for await _ in groundStation.incomingMessages {} },
        ]
        try await Task.sleep(for: .milliseconds(200))
        link.close()
        try await withTimeout { for consumer in consumers { await consumer.value } }
    }

    /// Nobody answers the calibration.
    func testCloseEndsPendingCalls() async throws {
        let link = try await Link(port: 17133)
        let drone = link.drone
        let calls = [
            Task { () -> Bool in
                do {
                    try await drone.action.takeoff()
                    return false
                } catch { return true }
            },
            Task { () -> Bool in
                do {
                    for try await _ in drone.calibration.calibrateGyro() {}
                    return false
                } catch { return true }
            },
        ]
        try await Task.sleep(for: .milliseconds(100))
        link.close()
        for call in calls {
            let failed = try await withTimeout { await call.value }
            XCTAssertTrue(failed)
        }
    }

    func testCloseWhileWaitingForAutopilot() async throws {
        let mavsdk = Mavsdk(componentType: .groundStation)
        let wait = Task { () -> MavsdkError? in
            do {
                _ = try await mavsdk.firstAutopilot(timeout: .seconds(60))
                return nil
            } catch { return error as? MavsdkError }
        }
        try await Task.sleep(for: .milliseconds(100))
        mavsdk.close()
        let error = try await withTimeout { await wait.value }
        XCTAssertEqual(error, .closed)
    }

    func testCancelWaitingForAutopilot() async throws {
        let mavsdk = Mavsdk(componentType: .groundStation)
        let wait = Task { () -> MavsdkError? in
            do {
                _ = try await mavsdk.firstAutopilot(timeout: .seconds(60))
                return nil
            } catch { return error as? MavsdkError }
        }
        try await Task.sleep(for: .milliseconds(100))
        wait.cancel()
        let error = try await withTimeout { await wait.value }
        XCTAssertEqual(error, .cancelled)
    }

    func testPortIsFreeAfterClose() async throws {
        for _ in 0..<3 {
            let mavsdk = Mavsdk(componentType: .groundStation)
            try await mavsdk.addAnyConnection("udpin://0.0.0.0:17134")
            mavsdk.close()
        }
    }

    func testRemoveConnectionTwice() async throws {
        let mavsdk = Mavsdk(componentType: .groundStation)
        let connection = try await mavsdk.addAnyConnection("udpin://0.0.0.0:17135")
        mavsdk.removeConnection(connection)
        mavsdk.removeConnection(connection)
        try await mavsdk.addAnyConnection("udpin://0.0.0.0:17135")
        mavsdk.close()
        mavsdk.removeConnection(connection)
    }

    // MARK: - Dropping references

    /// A plugin alone keeps the connection up.
    func testPluginKeepsMavsdkAlive() async throws {
        let autopilot = Mavsdk(componentType: .autopilot)
        defer { autopilot.close() }
        weak var groundStation: Mavsdk?

        func connect() async throws -> Telemetry {
            let link = try await Link(port: 17136, autopilot: autopilot) { _ = $0.telemetryServer }
            groundStation = link.groundStation
            return link.drone.telemetry
        }
        let telemetry = try await connect()
        let position = try await whilePublishingPosition(from: autopilot) {
            try await withTimeout { await telemetry.position.first { _ in true } }
        }
        XCTAssertNotNil(position)
        XCTAssertNotNil(groundStation)
        withExtendedLifetime(telemetry) {}
    }

    func testDroppedMavsdkIsReleased() async throws {
        weak var groundStation: Mavsdk?
        do {
            let link = try await Link(port: 17137) { _ = $0.telemetryServer }
            groundStation = link.groundStation
            _ = try await whilePublishingPosition(from: link.autopilot) {
                try await withTimeout { await link.drone.telemetry.position.first { _ in true } }
            }
            _ = link.groundStation.newSystems
        }
        for _ in 0..<100 where groundStation != nil {
            try await Task.sleep(for: .milliseconds(20))
        }
        XCTAssertNil(groundStation)
    }

    /// Swift locks the task while it is cancelled, and a callback that delivers to
    /// the task needs that lock too.
    func testCancelWhileReceiving() async throws {
        let mavsdk = Mavsdk(componentType: .groundStation)
        defer { mavsdk.close() }
        try await mavsdk.addAnyConnection("raw://")
        let sender = Task.detached {
            while !Task.isCancelled {
                mavsdk.receiveRawBytes(FakeAutopilot.heartbeat)
                try? await Task.sleep(for: .microseconds(20))
            }
        }
        defer { sender.cancel() }
        let first = try await withTimeout {
            await mavsdk.incomingMessages.first { _ in true }
        }
        XCTAssertEqual(first?.messageName, "HEARTBEAT")

        for _ in 0..<500 {
            let consumers = (0..<4).map { _ in
                Task { for await _ in mavsdk.incomingMessages {} }
            }
            try await Task.sleep(for: .microseconds(200))
            consumers.forEach { $0.cancel() }
            for consumer in consumers { await consumer.value }
        }
    }

    /// Subscribes, cancels and closes at the same time, to run into the races.
    func testConcurrentClose() async throws {
        for _ in 0..<15 {
            let link = try await Link(port: 17138) { _ = $0.telemetryServer }
            let drone = link.drone
            try await whilePublishingPosition(from: link.autopilot) {
                try await withTimeout {
                    await withTaskGroup(of: Void.self) { group in
                        for _ in 0..<8 {
                            group.addTask {
                                for _ in 0..<50 {
                                    _ = drone.telemetry.position
                                    _ = drone.telemetry.currentPosition()
                                    _ = link.groundStation.newSystems
                                    try? await drone.action.setTakeoffAltitude(altitude: 5)
                                    if !drone.isConnected { return }
                                }
                            }
                        }
                        group.addTask {
                            try? await Task.sleep(for: .milliseconds(20))
                            link.close()
                        }
                    }
                }
            }
        }
    }
}
