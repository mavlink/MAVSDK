# Migrating from the gRPC-based MAVSDK-Swift

Until version 1, [MAVSDK-Swift](https://github.com/mavlink/MAVSDK-Swift-gRPC) was a gRPC client for a `mavsdk_server` that runs inside the app, with an RxSwift API. Now, `MAVSDK-Swift` has the same version numbers as MAVSDK, and it is a native binding that calls the MAVSDK C++ library directly.

The two have different APIs. This page explains what to do about it.

## Keeping the gRPC version

It has moved to another repository, so the URL of the package has to change. Otherwise its versions are not found any more:

```swift
.package(url: "https://github.com/mavlink/MAVSDK-Swift-gRPC", from: "1.2.0")
```

Nothing else changes.

## What the native binding changes

- **No server.** There is no `mavsdk_server`, neither inside the app nor on another host.
- **No gRPC and no RxSwift.** The package has no dependencies.
- **`async`/`await`.** Requests are `async` functions that throw, and subscriptions are `AsyncStream`s.
- **Explicit system discovery.** Connecting and finding a drone are separate steps, and there can be more than one drone.
- **All kinds of connections**: UDP, TCP and serial, and your own transport with `raw://`.
- **All server plugins**, for example `CameraServer` to implement a camera.
- **iOS 16 and macOS 13** are the minimum.

## API mapping

| gRPC version | Native binding |
|---|---|
| `Drone()` | `Mavsdk(componentType: .groundStation)` |
| `drone.connect(systemAddress: url).subscribe(...)` | `try await mavsdk.addAnyConnection(url)` |
| implicit | `let drone = try await mavsdk.firstAutopilot()` |
| `drone.action.arm().subscribe(...)` | `try await drone.action.arm()` |
| `drone.telemetry.position.subscribe(...)` | `for await position in drone.telemetry.position` |
| `Action.ActionError` | `Action.Failure`, with the reason in `result` |
| `drone.disconnect()` | `mavsdk.close()` |
| `DisposeBag` | cancel the `Task` that iterates |

## Side by side

Arming and taking off, before:

```swift
drone.action.arm()
    .andThen(drone.action.takeoff())
    .subscribe(onError: { print($0) })
    .disposed(by: disposeBag)
```

After:

```swift
do {
    try await drone.action.arm()
    try await drone.action.takeoff()
} catch {
    print(error)
}
```

Following the position in a SwiftUI view:

```swift
.task {
    for await position in drone.telemetry.position {
        self.position = position
    }
}
```

The subscription ends when the view disappears, because that cancels the task.
