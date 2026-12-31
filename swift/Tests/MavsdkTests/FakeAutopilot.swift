import Foundation

@testable import Mavsdk

/// An autopilot that only sends heartbeats and answers TIMESYNC, over a raw
/// connection. An autopilot made with MAVSDK does not answer until it is synced
/// itself.
struct FakeAutopilot {
    private let start = Date().timeIntervalSince1970 - 100

    /// Autopilot time minus local time.
    var expectedOffsetNs: Int64 { -Int64(start * 1e9) }

    static let heartbeat: Data = {
        // custom_mode, type quadrotor, autopilot PX4, base_mode, state active, version
        message(id: 0, crcExtra: 50, payload: Data([0, 0, 0, 0, 2, 12, 0, 4, 3]))
    }()

    /// Runs until it is cancelled.
    func run(connectedTo groundStation: Mavsdk) async {
        await withTaskGroup(of: Void.self) { group in
            let sent = groundStation.rawBytesToSend
            group.addTask {
                while !Task.isCancelled {
                    groundStation.receiveRawBytes(Self.heartbeat)
                    try? await Task.sleep(for: .milliseconds(200))
                }
            }
            group.addTask {
                for await bytes in sent {
                    if let answer = answer(to: bytes) { groundStation.receiveRawBytes(answer) }
                }
            }
        }
    }

    /// Expects one unsigned MAVLink 2 message.
    private func answer(to data: Data) -> Data? {
        let bytes = [UInt8](data)
        guard bytes.count >= 12, bytes[0] == 0xfd, bytes[7] == 111, bytes[8] == 0, bytes[9] == 0
        else { return nil }
        // Trailing zeros are truncated in MAVLink 2.
        var payload = Array(bytes[10..<(10 + Int(bytes[1]))])
        payload += Array(repeating: 0, count: max(0, 18 - payload.count))
        guard payload[0..<8].allSatisfy({ $0 == 0 }) else { return nil }

        let now = Int64((Date().timeIntervalSince1970 - start) * 1e9)
        let tc1 = withUnsafeBytes(of: now.littleEndian) { Data($0) }
        return Self.message(
            id: 111, crcExtra: 34, payload: tc1 + payload[8..<16] + [bytes[5], bytes[6]])
    }

    private static func message(id: UInt8, crcExtra: UInt8, payload: Data) -> Data {
        let content = Data([UInt8(payload.count), 0, 0, 0, 1, 1, id, 0, 0]) + payload
        // X.25
        var checksum: UInt16 = 0xffff
        for byte in content + [crcExtra] {
            var value = byte ^ UInt8(truncatingIfNeeded: checksum)
            value ^= value << 4
            let wide = UInt16(value)
            checksum = (checksum >> 8) ^ (wide << 8) ^ (wide << 3) ^ (wide >> 4)
        }
        return [0xfd] + content + [UInt8(truncatingIfNeeded: checksum), UInt8(checksum >> 8)]
    }
}
