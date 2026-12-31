# MAVSDK-Swift

Swift package for MAVLink communication with drones, wrapping the MAVSDK C++
core through the C API in [`c/`](../c).

- Idiomatic Swift: `async`/`await` for requests, `AsyncSequence` for telemetry
- Typed `throws`, so each call's failures are known at the catch site
- Value-type messages, `Sendable` throughout, builds under the Swift 6 language
  mode
- iOS 16+ and macOS 13+, Swift 6 (Xcode 16+)

Swift imports C directly, so there is no intermediate binding layer here: the
generated code calls `libcmavsdk` itself. This is one layer fewer than the
Kotlin bindings need.

## Quick start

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

Plugins are properties on the system. They are created on first use and live as
long as the `Mavsdk`, so every `drone.offboard` refers to the same one, and a
setpoint set on it is still there for `start()`.

### Requests

Anything the vehicle has to answer is `async` and throws the plugin's `Failure`
on rejection. The `throws` is typed, so the caught value is already that type —
no casting, and no catch-all branch for errors that cannot happen:

```swift
do {
    try await drone.action.gotoLocation(
        latitudeDeg: 47.397_742,
        longitudeDeg: 8.545_594,
        absoluteAltitudeM: 500,
        yawDeg: 0
    )
} catch {
    print(error)   // error is Action.Failure
    if error.result == .timeout { /* ... */ }
}
```

The core calls are typed the same way, on ``MavsdkError``.

The progress streams below are the exception: they still throw `any Error`,
because the standard library offers no way to build an `AsyncThrowingStream`
with a concrete failure type. They do throw the plugin's `Failure` at runtime,
so `catch let error as Mission.Failure` still matches.

### Streams

Subscriptions are `AsyncStream` properties. Every use of the property starts its
own subscription, which ends when iteration stops, including on cancellation:

```swift
let task = Task {
    for await health in drone.telemetry.health where health.isGlobalPositionOk {
        print("ready to fly")
        break
    }
}
```

The last value MAVSDK received is also available directly, without waiting:

```swift
let position = drone.telemetry.currentPosition()
```

Operations that report progress and then finish — mission upload, sensor
calibration — are `AsyncThrowingStream`:

```swift
for try await progress in drone.calibration.calibrateGyro() {
    print("\(Int(progress.progress * 100))%")
}
```

### Closing

The connections stay up for as long as something uses them: the `Mavsdk`, a
system, a plugin, or a stream that is still being consumed. After that, they are
closed in the background.

To close them at a specific point, for example to use the same port again, call
`mavsdk.close()`. It returns once everything is shut down. Streams end, pending
calls fail, and so does everything that is called later. A plugin's `Failure` has
no `result` in that case, and the core calls throw `MavsdkError.closed`.

## Building

This is about working on the package. To use it, depend on
[MAVSDK-Swift](https://github.com/mavlink/MAVSDK-Swift), which has the releases.

The package needs `libcmavsdk`, which CMake builds; SwiftPM cannot do that
itself. `Package.swift` looks for it in three places, in order:

1. `$MAVSDK_XCFRAMEWORK`, a path to an XCFramework
2. `Frameworks/cmavsdk.xcframework`
3. failing both, the headers in `c/src/cmavsdk`

The third is enough to build and typecheck the library, which is what CI does,
but not to link an executable or run the tests.

SwiftPM caches the result of evaluating `Package.swift`, so after adding or
removing the XCFramework — or changing either environment variable — run
`swift package purge-cache`, otherwise the previous choice is reused.

### Against a local build

Build the C++ core and the C wrapper, then point the package at the result:

```bash
# C++ core
cd cpp
export MACOSX_DEPLOYMENT_TARGET=13.0
cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=build/install -DBUILD_SHARED_LIBS=OFF -Bbuild -H.
cmake --build build --target install -j

# C wrapper
cd ../c
cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=build/install \
      -DCMAKE_PREFIX_PATH="$(pwd)/../cpp/build/install;$(pwd)/../cpp/build/third_party/install" \
      -DBUILD_SHARED_LIBS=ON -Bbuild -S.
cmake --build build --target install -j

# Swift
cd ../swift
MAVSDK_LIBRARY_PATH=$(pwd)/../c/build/install/lib swift test
```

`MAVSDK_LIBRARY_PATH` on its own assumes `libcmavsdk` is a **shared** library,
which is why the build above passes `-DBUILD_SHARED_LIBS=ON`. Pointing it at a
static `libcmavsdk.a` instead fails to link with a long list of undefined
`mavsdk::…` symbols: a static archive carries no record of what it depends on,
so the whole chain has to be named as well.

```bash
TP=$(pwd)/../cpp/build/third_party/install/lib
MAVSDK_LIBRARY_PATH="$(pwd)/../c/build/install/lib" \
MAVSDK_LINK_FLAGS="-L$(pwd)/../cpp/build/install/lib -lmavsdk -L$TP -lcurl -ltinyxml2 \
  -ljsoncpp -lmav -llibevents -llibevents_parser \
  -llibevents_health_and_arming_checks -lfmt -lssl -lcrypto -llzma" \
swift test
```

Both variables add `unsafeFlags`, so they exist only for local work — a package
carrying unsafe flags cannot be used as a dependency, which is why they are
absent unless you set them.

### Running the examples

`Examples/` is a package of its own, so `swift run` has to happen from there:

```bash
cd swift/Examples
MAVSDK_LIBRARY_PATH=/absolute/path/to/mavsdk/c/build/install/lib \
swift run mavsdk-examples telemetry
```

The path has to be absolute. Run it with no arguments to list the examples:

| | |
|---|---|
| `takeoff-and-land` | Arm, take off, hover, land |
| `telemetry` | Stream position while flying a short hop |
| `fly-mission` | Upload a waypoint mission, run it, pause, resume, RTL |
| `params` | Read and write vehicle parameters |
| `calibrate` | Run the sensor calibrations |
| `camera-client` | Drive a camera; pairs with `camera-server` |
| `camera-server` | Act as a camera component; run this first |

The first three arm the vehicle and take off, so point them at a simulator:

```bash
docker run --rm -it jonasvautherin/px4-gazebo-headless:latest
```

A second argument overrides the connection URL, which defaults to
`udpin://0.0.0.0:14540` (`camera-client` and `camera-server` default to port
14030 instead). Note that `udpin://` wants an explicit interface —
`udpin://:14540` is rejected with "No network interface supplied", where the
deprecated `udp://:14540` was accepted. Use `0.0.0.0` to listen on all of them.

`calibrate` only really works against hardware: PX4 SITL runs the gyro
calibration but denies the accelerometer and magnetometer ones.

### Building the XCFramework

`tools/package_xcframework.bash` merges each platform's archives into a single
static library and assembles the slices. CI does this across the iOS, iOS
simulator and macOS builds; see `.github/workflows/macos.yml`.

## Regenerating

The plugins are generated from the proto definitions. The core files —
`Mavsdk`, `System`, `Configuration` and the machinery under `Internal/` — are
written by hand.

```bash
swift/tools/generate_from_protos.bash          # all plugins
swift/tools/generate_from_protos.bash action   # or just one
(cd swift && swift format --in-place --recursive Sources)
```

`tools/regenerate_all.bash` does both, if there is a Swift toolchain.

The formatting step is separate on purpose: the templates aim for correct code,
not correct whitespace, exactly as the Kotlin templates leave layout to ktfmt.
CI regenerates, reformats, and fails if the result differs from what is
committed, so both steps have to be run before pushing.
