import Foundation
import XCTest

@testable import Mavsdk

/// A ground station and an autopilot in this process, connected over UDP.
///
/// Nothing is mocked, so tests should check what the other side received. Server
/// plugins have to be created in `setUp`, before the connection is there:
/// MAVSDK advertises them when the autopilot is discovered.
///
/// Ports are hard-coded, as in the tests of the other languages. Every test
/// needs its own.
struct Link {
    let groundStation: Mavsdk
    let autopilot: Mavsdk
    let drone: System

    init(
        port: Int,
        groundStation: Mavsdk = Mavsdk(componentType: .groundStation),
        autopilot: Mavsdk = Mavsdk(componentType: .autopilot),
        setUp: (ServerComponent) throws -> Void = { _ in }
    ) async throws {
        self.groundStation = groundStation
        self.autopilot = autopilot
        try setUp(try autopilot.serverComponent())
        try await groundStation.addAnyConnection("udpin://0.0.0.0:\(port)")
        try await autopilot.addAnyConnection("udpout://127.0.0.1:\(port)")
        drone = try await groundStation.firstAutopilot(timeout: .seconds(10))
    }

    func close() {
        groundStation.close()
        autopilot.close()
    }
}

struct TimeoutError: Error {}

/// Fails with a `TimeoutError` if `body` takes too long.
func withTimeout<Value: Sendable>(
    _ timeout: Duration = .seconds(10),
    _ body: @escaping @Sendable () async throws -> Value
) async throws -> Value {
    try await withThrowingTaskGroup(of: Value.self) { group in
        group.addTask { try await body() }
        group.addTask {
            try await Task.sleep(for: timeout)
            throw TimeoutError()
        }
        defer { group.cancelAll() }
        return try await group.next()!
    }
}

/// Publishes a position until `body` is done.
func whilePublishingPosition<Value>(
    from autopilot: Mavsdk,
    _ body: () async throws -> Value
) async throws -> Value {
    let server = try autopilot.serverComponent().telemetryServer
    let publisher = Task {
        while !Task.isCancelled {
            try? server.publishPosition(
                position: testPosition,
                velocityNed: .init(northMS: 0, eastMS: 0, downMS: 0),
                heading: .init(headingDeg: 90)
            )
            try? await Task.sleep(for: .milliseconds(50))
        }
    }
    defer { publisher.cancel() }
    return try await body()
}

let testPosition = TelemetryServer.Position(
    latitudeDeg: 47.398, longitudeDeg: 8.546, absoluteAltitudeM: 500, relativeAltitudeM: 10)
