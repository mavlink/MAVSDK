import Foundation
import Mavsdk

/// Lists the vehicle's parameters, then reads and writes one.
func params(connectionURL: String) async throws {
    print("=== MAVSDK-Swift Params ===\n")

    let (_, drone) = try await connect(to: connectionURL)
    let param = drone.param

    let all = param.getAllParams()

    print("Int parameters (\(all.intParams.count)):")
    for entry in all.intParams.prefix(10) {
        print("  \(entry.name) = \(entry.value)")
    }
    if all.intParams.count > 10 {
        print("  ... and \(all.intParams.count - 10) more")
    }

    print("\nFloat parameters (\(all.floatParams.count)):")
    for entry in all.floatParams.prefix(10) {
        print("  \(entry.name) = \(entry.value)")
    }
    if all.floatParams.count > 10 {
        print("  ... and \(all.floatParams.count - 10) more")
    }

    if !all.customParams.isEmpty {
        print("\nCustom parameters (\(all.customParams.count)):")
        for entry in all.customParams {
            print("  \(entry.name) = \(entry.value)")
        }
    }

    // Round-trip a single parameter to show the read/write path.
    let name = "MIS_TAKEOFF_ALT"
    print("\nRound-tripping \(name):")

    let original = try param.getParamFloat(name: name)
    print("  current value: \(original)")

    try param.setParamFloat(name: name, value: 5.0)
    print("  set to: \(try param.getParamFloat(name: name))")

    try param.setParamFloat(name: name, value: original)
    print("  restored to: \(try param.getParamFloat(name: name))")

    // A parameter has one type, and asking for the wrong one is rejected rather
    // than silently reinterpreted. `wrongType` below is the expected answer:
    // MIS_TAKEOFF_ALT exists and is a float. A name that existed as neither
    // would come back as `doesNotExist` instead.
    print("\nAsking for the same parameter as an int, which it is not:")
    do {
        let asInt = try param.getParamInt(name: name)
        print("  unexpectedly also readable as an int: \(asInt)")
    } catch {
        print("  rejected with \(error.result), as it should be")
    }

    print("\n✓ Done")
}
