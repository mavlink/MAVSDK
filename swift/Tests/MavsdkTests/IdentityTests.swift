import XCTest

@testable import Mavsdk

/// The C API returns a fresh handle for the same vehicle or component on every
/// lookup. These check that the Swift side collapses those back onto one
/// object, so plugins are shared rather than duplicated — and that nothing in
/// the resulting graph keeps itself alive.
final class IdentityTests: XCTestCase {

    // MARK: - Server components (no vehicle needed)

    func testSameServerComponentIsReused() {
        let mavsdk = Mavsdk(componentType: .camera)
        XCTAssertTrue(mavsdk.serverComponent() === mavsdk.serverComponent())
        XCTAssertTrue(mavsdk.serverComponent(instance: 2) === mavsdk.serverComponent(instance: 2))
    }

    func testDifferentServerComponentsAreDistinct() {
        let mavsdk = Mavsdk(componentType: .camera)
        XCTAssertFalse(mavsdk.serverComponent(instance: 1) === mavsdk.serverComponent(instance: 2))
        XCTAssertFalse(
            mavsdk.serverComponent(instance: 1)
                === mavsdk.serverComponent(componentType: .camera, instance: 1)
        )
    }

    /// A server plugin fetched twice must be one plugin: two would both
    /// register MAVLink handlers and both answer every request.
    func testServerPluginIsSharedAcrossLookups() {
        let mavsdk = Mavsdk(componentType: .camera)
        XCTAssertTrue(
            mavsdk.serverComponent().cameraServer === mavsdk.serverComponent().cameraServer)
    }

    func testServerComponentIsReleasedWhenUnused() {
        let mavsdk = Mavsdk(componentType: .camera)

        weak var observed: ServerComponent?
        do {
            let component = mavsdk.serverComponent()
            observed = component
            XCTAssertNotNil(observed)
        }

        // The cache holds it weakly, so dropping the last real reference has to
        // be enough — otherwise the cache and the component keep each other
        // alive for as long as the Mavsdk exists.
        XCTAssertNil(observed, "ServerComponent outlived its last reference")
    }

    /// The cycle this guards against: the component caches the plugin, and the
    /// plugin holds the component so its handle stays valid.
    func testServerComponentIsReleasedAfterUsingAPlugin() {
        let mavsdk = Mavsdk(componentType: .camera)

        weak var observedComponent: ServerComponent?
        weak var observedPlugin: CameraServer?
        do {
            let component = mavsdk.serverComponent()
            let plugin = component.cameraServer
            observedComponent = component
            observedPlugin = plugin
        }

        XCTAssertNil(observedPlugin, "CameraServer outlived its last reference")
        XCTAssertNil(observedComponent, "ServerComponent was retained by its plugin cache")
    }

    // MARK: - Systems (need a vehicle)

    func testSameSystemIsReused() async throws {
        let (mavsdk, drone) = try await connectedSystem()

        let again = mavsdk.systems.first
        XCTAssertNotNil(again)
        XCTAssertTrue(drone === again, "a second lookup produced a different System")
    }

    /// Two lookups of the same vehicle must give the same plugin, or each would
    /// open its own subscriptions to it.
    func testPluginIsSharedAcrossSystemLookups() async throws {
        let (mavsdk, drone) = try await connectedSystem()

        let other = try XCTUnwrap(mavsdk.systems.first)
        XCTAssertTrue(drone.telemetry === other.telemetry)
    }

    func testSystemIsReleasedAfterUsingAPlugin() async throws {
        let mavsdk = Mavsdk(componentType: .groundStation)
        try await mavsdk.addAnyConnection(testConnectionURL)

        weak var observedSystem: System?
        weak var observedPlugin: Telemetry?
        do {
            guard let drone = try? await mavsdk.firstAutopilot(timeout: .seconds(3)) else {
                throw XCTSkip("no vehicle on \(testConnectionURL)")
            }
            observedSystem = drone
            observedPlugin = drone.telemetry
        }

        XCTAssertNil(observedPlugin, "Telemetry outlived its last reference")
        XCTAssertNil(observedSystem, "System was retained by its plugin cache")
    }

    // MARK: - Helpers

    private var testConnectionURL: String { "udpin://0.0.0.0:14540" }

    /// Skips rather than fails when nothing is flying, so the suite stays
    /// runnable without a simulator.
    private func connectedSystem() async throws -> (Mavsdk, System) {
        let mavsdk = Mavsdk(componentType: .groundStation)
        try await mavsdk.addAnyConnection(testConnectionURL)

        guard let drone = try? await mavsdk.firstAutopilot(timeout: .seconds(3)) else {
            throw XCTSkip("no vehicle on \(testConnectionURL)")
        }
        return (mavsdk, drone)
    }
}
