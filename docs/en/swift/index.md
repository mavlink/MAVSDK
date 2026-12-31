# MAVSDK-Swift

The Swift binding of MAVSDK, for iOS 16+ and macOS 13+. It calls the C++ library directly, and uses `async`/`await` and `AsyncSequence`.

Add it to the dependencies in `Package.swift`, or in Xcode with _File > Add Package Dependencies_:

```swift
.package(url: "https://github.com/mavlink/MAVSDK-Swift", from: "4.9.0")
```

Then connect to a drone and use the plugins:

```swift
import Mavsdk

let mavsdk = Mavsdk(componentType: .groundStation)
try await mavsdk.addAnyConnection("udpin://0.0.0.0:14540")
let drone = try await mavsdk.firstAutopilot(timeout: .seconds(10))

try await drone.action.arm()
try await drone.action.takeoff()

for await position in drone.telemetry.position {
    print("altitude: \(position.relativeAltitudeM) m")
}
```

* [README](https://github.com/mavlink/MAVSDK/tree/main/swift), with more on how to use it
* [Examples](https://github.com/mavlink/MAVSDK/tree/main/swift/Examples/Sources/mavsdk-examples)
* [Migrating from the gRPC version](migration.md)
