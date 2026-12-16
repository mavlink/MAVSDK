# mavsdk Namespace Reference

----

Namespace for all mavsdk types.


## Data Structures

* [mavsdk::FakeHandle](classmavsdk_1_1_fake_handle.md)
* [mavsdk::HandleFactory](classmavsdk_1_1_handle_factory.md)
* [mavsdk::Handle](classmavsdk_1_1_handle.md)
* [mavsdk::Quaternion](structmavsdk_1_1_quaternion.md)
* [mavsdk::EulerAngle](structmavsdk_1_1_euler_angle.md)
* [mavsdk::Mavsdk](classmavsdk_1_1_mavsdk.md)
* [mavsdk::overloaded](structmavsdk_1_1overloaded.md)
* [mavsdk::PluginBase](classmavsdk_1_1_plugin_base.md)
* [mavsdk::Action](classmavsdk_1_1_action.md)
* [mavsdk::ActionServer](classmavsdk_1_1_action_server.md)
* [mavsdk::ArmAuthorizerServer](classmavsdk_1_1_arm_authorizer_server.md)
* [mavsdk::Calibration](classmavsdk_1_1_calibration.md)
* [mavsdk::Camera](classmavsdk_1_1_camera.md)
* [mavsdk::CameraServer](classmavsdk_1_1_camera_server.md)
* [mavsdk::ComponentMetadata](classmavsdk_1_1_component_metadata.md)
* [mavsdk::ComponentMetadataServer](classmavsdk_1_1_component_metadata_server.md)
* [mavsdk::Events](classmavsdk_1_1_events.md)
* [mavsdk::Failure](classmavsdk_1_1_failure.md)
* [mavsdk::FollowMe](classmavsdk_1_1_follow_me.md)
* [mavsdk::Ftp](classmavsdk_1_1_ftp.md)
* [mavsdk::FtpServer](classmavsdk_1_1_ftp_server.md)
* [mavsdk::Geofence](classmavsdk_1_1_geofence.md)
* [mavsdk::Gimbal](classmavsdk_1_1_gimbal.md)
* [mavsdk::Gripper](classmavsdk_1_1_gripper.md)
* [mavsdk::Info](classmavsdk_1_1_info.md)
* [mavsdk::LogFiles](classmavsdk_1_1_log_files.md)
* [mavsdk::LogStreaming](classmavsdk_1_1_log_streaming.md)
* [mavsdk::ManualControl](classmavsdk_1_1_manual_control.md)
* [mavsdk::MavlinkDirect](classmavsdk_1_1_mavlink_direct.md)
* [mavsdk::MavlinkDirectServer](classmavsdk_1_1_mavlink_direct_server.md)
* [mavsdk::MavlinkPassthrough](classmavsdk_1_1_mavlink_passthrough.md)
* [mavsdk::Mission](classmavsdk_1_1_mission.md)
* [mavsdk::MissionRaw](classmavsdk_1_1_mission_raw.md)
* [mavsdk::MissionRawServer](classmavsdk_1_1_mission_raw_server.md)
* [mavsdk::Mocap](classmavsdk_1_1_mocap.md)
* [mavsdk::Modes](classmavsdk_1_1_modes.md)
* [mavsdk::ModesServer](classmavsdk_1_1_modes_server.md)
* [mavsdk::Offboard](classmavsdk_1_1_offboard.md)
* [mavsdk::Param](classmavsdk_1_1_param.md)
* [mavsdk::ParamServer](classmavsdk_1_1_param_server.md)
* [mavsdk::RemoteId](classmavsdk_1_1_remote_id.md)
* [mavsdk::Rtk](classmavsdk_1_1_rtk.md)
* [mavsdk::ServerUtility](classmavsdk_1_1_server_utility.md)
* [mavsdk::Shell](classmavsdk_1_1_shell.md)
* [mavsdk::Telemetry](classmavsdk_1_1_telemetry.md)
* [mavsdk::TelemetryServer](classmavsdk_1_1_telemetry_server.md)
* [mavsdk::Transponder](classmavsdk_1_1_transponder.md)
* [mavsdk::Tune](classmavsdk_1_1_tune.md)
* [mavsdk::Winch](classmavsdk_1_1_winch.md)
* [mavsdk::ServerComponent](classmavsdk_1_1_server_component.md)
* [mavsdk::ServerPluginBase](classmavsdk_1_1_server_plugin_base.md)
* [mavsdk::System](classmavsdk_1_1_system.md)

## Enumerations

Type | Description
--- | ---
enum [Autopilot](#namespacemavsdk_1aba05635d1785223a4d7b457ae0407297) | [Autopilot](namespacemavsdk.md#namespacemavsdk_1aba05635d1785223a4d7b457ae0407297) type.
enum [CompatibilityMode](#namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00) | Compatibility mode for MAVLink protocol behavior.
enum [ComponentType](#namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12) | [ComponentType](namespacemavsdk.md#namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12) of configurations, used for automatic ID setting.
enum [ConnectionResult](#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992) | Result type returned when adding a connection.
enum [MavType](#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) | MAVLink type of a component (MAV_TYPE).
enum [ForwardingOption](#namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9) | [ForwardingOption](namespacemavsdk.md#namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9) for Connection, used to set message forwarding option.
enum [Vehicle](#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b) | [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b) type.

## Functions

Type | Name | Description
--- | --- | ---
MAVSDK_PUBLIC std::ostream & | [operator<<](#namespacemavsdk_1afe9c20bc5ec76ce959d7d6361e7287e9) (std::ostream & os, const [Autopilot](namespacemavsdk.md#namespacemavsdk_1aba05635d1785223a4d7b457ae0407297) & autopilot) | Stream operator to print information about an [Autopilot](namespacemavsdk.md#namespacemavsdk_1aba05635d1785223a4d7b457ae0407297).
MAVSDK_PUBLIC std::string | [base64_encode](#namespacemavsdk_1a941ae59331101898e2cbe2720d4d16b3) (std::vector< uint8_t > & raw) | Encode raw bytes to a base64 string.
MAVSDK_PUBLIC std::vector< uint8_t > | [base64_decode](#namespacemavsdk_1a7f2b751289c1257fccf1d23aa087656a) (const std::string & str) | Decode a base64 string into raw bytes.
MAVSDK_TEST_EXPORT std::ostream & | [operator<<](#namespacemavsdk_1a4582b6eac9ac0bd0cdda49aecaf4395b) (std::ostream & os, const [CompatibilityMode](namespacemavsdk.md#namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00) & mode) | Stream operator to print information about a [CompatibilityMode](namespacemavsdk.md#namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00).
MAVSDK_PUBLIC std::string_view | [to_string](#namespacemavsdk_1a3aac85f81f4b57b1e94ee6444126da67) (const [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992) & result) | Convert [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992) to string.
MAVSDK_PUBLIC std::ostream & | [operator<<](#namespacemavsdk_1ad44fcd033d04558206f7b68517308071) (std::ostream & str, const [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992) & result) | Stream operator to print information about a [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992).
MAVSDK_PUBLIC bool | [operator==](#namespacemavsdk_1a47860c6de189d043fc1add6bb5f73abc) (const [Quaternion](structmavsdk_1_1_quaternion.md) & lhs, const [Quaternion](structmavsdk_1_1_quaternion.md) & rhs) | Equality comparison for [Quaternion](structmavsdk_1_1_quaternion.md). NaN-aware: two NaN components compare equal.
MAVSDK_PUBLIC bool | [operator==](#namespacemavsdk_1ad4ed15203a218b74d4e3615b19894023) (const [EulerAngle](structmavsdk_1_1_euler_angle.md) & lhs, const [EulerAngle](structmavsdk_1_1_euler_angle.md) & rhs) | Equality comparison for [EulerAngle](structmavsdk_1_1_euler_angle.md). NaN-aware: two NaN components compare equal.
MAVSDK_PUBLIC [EulerAngle](structmavsdk_1_1_euler_angle.md) | [to_euler_angle_from_quaternion](#namespacemavsdk_1a21544f81c4eb8499c00f1174499d7030) ([Quaternion](structmavsdk_1_1_quaternion.md) quaternion) | Convert a [Quaternion](structmavsdk_1_1_quaternion.md) to [EulerAngle](structmavsdk_1_1_euler_angle.md) in degrees (ZYX Tait-Bryan).
MAVSDK_PUBLIC [Quaternion](structmavsdk_1_1_quaternion.md) | [to_quaternion_from_euler_angle](#namespacemavsdk_1a71efdc8df29c9e36431318137634d93d) ([EulerAngle](structmavsdk_1_1_euler_angle.md) euler_angle) | Convert an [EulerAngle](structmavsdk_1_1_euler_angle.md) (degrees) to a [Quaternion](structmavsdk_1_1_quaternion.md) (ZYX Tait-Bryan).
MAVSDK_PUBLIC [Quaternion](structmavsdk_1_1_quaternion.md) | [operator*](#namespacemavsdk_1ad2012780466b6c652ab80ce6e014c2e8) (const [Quaternion](structmavsdk_1_1_quaternion.md) & lhs, const [Quaternion](structmavsdk_1_1_quaternion.md) & rhs) | Hamilton product of two Quaternions; composes rotations.
T | [to_rad_from_deg](#namespacemavsdk_1adca90fd4bd3af244bfde5561bc8d72d8) (T deg) | Convert degrees to radians.
T | [to_deg_from_rad](#namespacemavsdk_1a43239ca183cfc12177d974821150f857) (T rad) | Convert radians to degrees.
T | [constrain](#namespacemavsdk_1a37295e1b92021003968aa7f9b4f86d6e) (T input, T min, T max) | Clamp a value to a closed interval [min, max].
MAVSDK_PUBLIC std::string_view | [to_string](#namespacemavsdk_1af551264e68fce3e9882bb1900a205ac9) ([MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) mav_type) | Convert a [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) to a string.
MAVSDK_PUBLIC std::ostream & | [operator<<](#namespacemavsdk_1adcff459d54b6defa0f634419b50f8394) (std::ostream & os, const [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) & mav_type) | Stream operator to print information about a [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3).
&nbsp; | [overloaded](#namespacemavsdk_1a724e321aaff91eb2ba28279e0292e552) (Ts...)-> overloaded< Ts... > | Template deduction helper for [overloaded](structmavsdk_1_1overloaded.md).
MAVSDK_PUBLIC std::ostream & | [operator<<](#namespacemavsdk_1a8cfa1330cee2ef5c82f295a04d98ec4a) (std::ostream & os, const [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b) & vehicle) | Stream operator to print information about a [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b).
MAVSDK_PUBLIC [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b) | [to_vehicle_from_mav_type](#namespacemavsdk_1a25bd70a1706ba2db578aeb042a47a44b) ([MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) type) | Convert a [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) to a [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b).

## Enumeration Type Documentation


### enum Autopilot {#namespacemavsdk_1aba05635d1785223a4d7b457ae0407297}

```
#include: autopilot.hpp
```


[Autopilot](namespacemavsdk.md#namespacemavsdk_1aba05635d1785223a4d7b457ae0407297) type.


Value | Description
--- | ---
<span id="namespacemavsdk_1aba05635d1785223a4d7b457ae0407297a88183b946cc5f0e8c96b2e66e1c74a7e"></span> `Unknown` |  
<span id="namespacemavsdk_1aba05635d1785223a4d7b457ae0407297a31e54e53a62995611ff9ccc0dd9cb510"></span> `Px4` |  
<span id="namespacemavsdk_1aba05635d1785223a4d7b457ae0407297a1f79341042063f30812f2942a48d19ed"></span> `ArduPilot` |  

### enum CompatibilityMode {#namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00}

```
#include: compatibility_mode.hpp
```


Compatibility mode for MAVLink protocol behavior.

This setting determines which autopilot-specific quirks and behaviors are used when communicating via MAVLink.

Value | Description
--- | ---
<span id="namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00a06b9281e396db002010bde1de57262eb"></span> `Auto` | Use detected autopilot (default, current behavior). 
<span id="namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00ad30973809f2e4238b7eb2bac9241674c"></span> `Pure` | Pure standard MAVLink - no autopilot-specific quirks. 
<span id="namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00a31e54e53a62995611ff9ccc0dd9cb510"></span> `Px4` | Force PX4 quirks regardless of detection. 
<span id="namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00a1f79341042063f30812f2942a48d19ed"></span> `ArduPilot` | Force ArduPilot quirks regardless of detection. 

### enum ComponentType {#namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12}

```
#include: component_type.hpp
```


[ComponentType](namespacemavsdk.md#namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12) of configurations, used for automatic ID setting.


Value | Description
--- | ---
<span id="namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12a6ca1d2b081cc474f42cb95e3d04e6e68"></span> `Autopilot` | SDK is used as an autopilot. 
<span id="namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12af64f82089eddc6133add8c55c65d6687"></span> `GroundStation` | SDK is used as a ground station. 
<span id="namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12a8f2f82e1a7aa48819e9530d5c4977477"></span> `CompanionComputer` | SDK is used as a companion computer on board the MAV. 
<span id="namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12a967d35e40f3f95b1f538bd248640bf3b"></span> `Camera` |  
<span id="namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12acda0f2848103fd4a833697ac64b9ad8d"></span> `Gimbal` | SDK is used as a camera. <
<span id="namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12a9b61d83cce82349f154b47131680be37"></span> `RemoteId` | SDK is used as a gimbal. <
<span id="namespacemavsdk_1a20fe7f7c8312779a187017111bf33d12a90589c47f06eb971d548591f23c285af"></span> `Custom` | SDK is used as a [RemoteId](classmavsdk_1_1_remote_id.md) system. <


the SDK is used in a custom configuration, no automatic ID will be provided

### enum ConnectionResult {#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992}

```
#include: connection_result.hpp
```


Result type returned when adding a connection.

**Note**: [Mavsdk](classmavsdk_1_1_mavsdk.md) does not throw exceptions. Instead a result of this type will be returned.

Value | Description
--- | ---
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a505a83f220c02df2f85c3810cd9ceb38"></span> `Success` | Connection succeeded. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992ac85a251cc457840f1e032f1b733e9398"></span> `Timeout` | Connection timed out. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992ad4a2b05c3c61121e1ce151feb647a0c6"></span> `SocketError` | Socket error. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a0e4f8eb16eec43ffd4fa88d49195664a"></span> `BindError` | Bind error. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a0e6a105b658bcf46443616f4ca8f51ee"></span> `SocketConnectionError` | Socket connection error. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a094a6f6b0868122a9dd008cb91c083e4"></span> `ConnectionError` | Connection error. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a997ca4ce119685f40f03a9a8a6c5346e"></span> `NotImplemented` | Connection type not implemented. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a581519b813a8e38c88e0aeb9edcf4535"></span> `SystemNotConnected` | No system is connected. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a1c18a1a383bcd5a039b68b3751ac6d71"></span> `SystemBusy` | System is busy. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a3398e12855176d55f43d53e04f472c8a"></span> `CommandDenied` | Command is denied. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a5a36b75b17476943413af4c3f5b75ce3"></span> `DestinationIpUnknown` | Connection IP is unknown. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a63e76f04ccb26b3da08fc20176c8577c"></span> `ConnectionsExhausted` | Connections exhausted. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a4ffb87ccb1fd17d4d54d882a06885f49"></span> `ConnectionUrlInvalid` | URL invalid. 
<span id="namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992a94a6b3fbdd01834703b52a5493535b1d"></span> `BaudrateUnknown` | Baudrate unknown. 

### enum MavType {#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3}

```
#include: mav_type.hpp
```


MAVLink type of a component (MAV_TYPE).

The values match the MAVLink MAV_TYPE enum, so they can be used where MAVLink expects a MAV_TYPE.

Value | Description
--- | ---
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a8045a0a6c688b0635e3caccc408a1446"></span> `Generic` | Generic micro air vehicle. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3afd01c0a8cba34e17735a9878e76d485d"></span> `FixedWing` | Fixed wing aircraft. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a623a7997ee9493420463eb52b88de935"></span> `Quadrotor` | Quadrotor. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3adc6f3fe82dfec3326452006d58dd4aad"></span> `Coaxial` | Coaxial helicopter. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a2ab8b43468e8b92b0fc5c81e70e35a2d"></span> `Helicopter` | Normal helicopter with tail rotor. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ab3c92c3ea5d6c25582fce6183294c91f"></span> `AntennaTracker` | Ground installation. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a1011a5c7993bc7f419e9ecdb6f708bb2"></span> `Gcs` | Operator control unit / ground control station. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ade750545706d10adc6a3b6ca1b0f7c3f"></span> `Airship` | Airship, controlled. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a3dd340796c8755fa272c9b776f7b1058"></span> `FreeBalloon` | Free balloon, uncontrolled. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a15e8bfff2c10ca22da244d85b2bf7d94"></span> `Rocket` | Rocket. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a6c985fc3261cb4ccf6d72c725780807e"></span> `GroundRover` | Ground rover. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a5e17c124ec97ee9ed25907042ef61f35"></span> `SurfaceBoat` | Surface vessel, boat, ship. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a0d234e5bcf75c768eb0db6bf96e3c22d"></span> `Submarine` | Submarine. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3aceee3c48890aa63467460b92940d24fe"></span> `Hexarotor` | Hexarotor. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a782cacf1683e035f039e607f34e4e945"></span> `Octorotor` | Octorotor. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a7f5a1551acfeb83770c0665760132e17"></span> `Tricopter` | Tricopter. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ab80c55e3e8ba28a29ace551cf3390763"></span> `FlappingWing` | Flapping wing. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a65c449ad44e2c0b6c1fffc5c5cea7413"></span> `Kite` | Kite. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a461d92846fe9148befaed50d3688eccf"></span> `OnboardController` | Onboard companion controller. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a06b101d8e4475605ca9d1e2217c7296a"></span> `VtolTailsitterDuorotor` | Two-rotor Tailsitter VTOL that additionally uses control surfaces in vertical operation. Note, value previously named MAV_TYPE_VTOL_DUOROTOR. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a8b5a7606cd877542d59f2edc0618d06a"></span> `VtolTailsitterQuadrotor` | Quad-rotor Tailsitter VTOL using a V-shaped quad config in vertical operation. Note: value previously named MAV_TYPE_VTOL_QUADROTOR. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3aac9f48fd3bb7a7e42f5ae811fec2781e"></span> `VtolTiltrotor` | Tiltrotor VTOL. Fuselage and wings stay (nominally) horizontal in all flight phases. It able to tilt (some) rotors to provide thrust in cruise flight. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ad755986e4ea01f23bdf03c2653676d75"></span> `VtolFixedrotor` | VTOL with separate fixed rotors for hover and cruise flight. Fuselage and wings stay (nominally) horizontal in all flight phases. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3abf28f759e1d46a1198943c8882d652b2"></span> `VtolTailsitter` | Tailsitter VTOL. Fuselage and wings orientation changes depending on flight phase: vertical for hover, horizontal for cruise. Use more specific VTOL MAV_TYPE_VTOL_TAILSITTER_DUOROTOR or MAV_TYPE_VTOL_TAILSITTER_QUADROTOR if appropriate. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a278136ab9f897733648f230a9a6f6384"></span> `VtolTiltwing` | Tiltwing VTOL. Fuselage stays horizontal in all flight phases. The whole wing, along with any attached engine, can tilt between vertical and horizontal mode. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a2ae529be784b3acfdc33f6f265cb2e26"></span> `VtolReserved5` | VTOL reserved 5. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3acda0f2848103fd4a833697ac64b9ad8d"></span> `Gimbal` | [Gimbal](classmavsdk_1_1_gimbal.md). 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a8f67b5163180261f35b6e85e7e569b98"></span> `Adsb` | ADSB system. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a88cbbac22ccc3e79b5adc1af44d7b8ec"></span> `Parafoil` | Steerable, nonrigid airfoil. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a4786f3d8d1faa285ddecf2a74f16c922"></span> `Dodecarotor` | Dodecarotor. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a967d35e40f3f95b1f538bd248640bf3b"></span> `Camera` | [Camera](classmavsdk_1_1_camera.md). 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a5f55fd420ef12c37198950d504b67a77"></span> `ChargingStation` | Charging station. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a34e5127b308fd47e1e6a498d4f6fe6ce"></span> `Flarm` | FLARM collision avoidance system. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a365687df33f7052679dca2d38edcfaf7"></span> `Servo` | Servo. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ad8029623f6a564835098bf80d32e69ae"></span> `Odid` | Open Drone ID. See [https://mavlink.io/en/services/opendroneid.html](https://mavlink.io/en/services/opendroneid.html). 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a27005abdd874048c19c30c061eb1d9ba"></span> `Decarotor` | Decarotor. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ad67c92867cc3d7fdf47f32cf70ab1b24"></span> `Battery` | Battery. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a889d6c668249b544803bafc6c18dbf34"></span> `Parachute` | Parachute. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ace0be71e33226e4c1db2bcea5959f16b"></span> `Log` | Log. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a5e7fb14724c459a787d6078028469eb5"></span> `Osd` | OSD. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ae30c70d37a1c6991965a321393b30692"></span> `Imu` | IMU. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a06960407a35b206422d40932f13c8d91"></span> `Gps` | GPS. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3af818e8fbbd7e05da7b26083f7ddc27b9"></span> `Winch` | [Winch](classmavsdk_1_1_winch.md). 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a35a7a97619a60e154205a06207e18b60"></span> `GenericMultirotor` | Generic multirotor that does not fit into a specific type or whose type is unknown. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a823aa4a7cfc7f82e372cb412d61493ca"></span> `Illuminator` | Illuminator. An illuminator is a light source that is used for lighting up dark areas external to the system: e.g. a torch or searchlight (as opposed to a light source for illuminating the system itself, e.g. an indicator light). 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3abfadc3467cac0b20eaaed897812866b1"></span> `SpacecraftOrbiter` | Orbiter spacecraft. Includes satellites orbiting terrestrial and extra-terrestrial bodies. Follows NASA Spacecraft Classification. 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3abd31446d55a732e5b98ef3417af35df1"></span> `GroundQuadruped` | A generic four-legged ground vehicle (e.g., a robot dog). 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3ab7403bbdf414d127808bbf619b191433"></span> `VtolGyrodyne` | VTOL hybrid of helicopter and autogyro. It has a main rotor for lift and separate propellers for forward flight. The rotor must be powered for hover but can autorotate in cruise flight. See: [https://en.wikipedia.org/wiki/Gyrodyne](https://en.wikipedia.org/wiki/Gyrodyne). 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3af008f6be1a2c4bea0d82e8839650c590"></span> `Gripper` | [Gripper](classmavsdk_1_1_gripper.md). 
<span id="namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3a1f32d2c1b49b9b0c9d99bd10da107e41"></span> `Radio` | Radio. 

### enum ForwardingOption {#namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9}

```
#include: mavsdk.hpp
```


[ForwardingOption](namespacemavsdk.md#namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9) for Connection, used to set message forwarding option.


Value | Description
--- | ---
<span id="namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9a67cc131236b099b681048d4812558fca"></span> `ForwardingOff` |  
<span id="namespacemavsdk_1a7066729108eae8a605d4dd169e4581b9ac07f34e9a31f4a26b48711122e89cdb8"></span> `ForwardingOn` |  

### enum Vehicle {#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b}

```
#include: vehicle.hpp
```


[Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b) type.


Value | Description
--- | ---
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba88183b946cc5f0e8c96b2e66e1c74a7e"></span> `Unknown` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba8045a0a6c688b0635e3caccc408a1446"></span> `Generic` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95bafd01c0a8cba34e17735a9878e76d485d"></span> `FixedWing` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba623a7997ee9493420463eb52b88de935"></span> `Quadrotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95badc6f3fe82dfec3326452006d58dd4aad"></span> `Coaxial` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba2ab8b43468e8b92b0fc5c81e70e35a2d"></span> `Helicopter` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95bade750545706d10adc6a3b6ca1b0f7c3f"></span> `Airship` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba3dd340796c8755fa272c9b776f7b1058"></span> `FreeBalloon` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba15e8bfff2c10ca22da244d85b2bf7d94"></span> `Rocket` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba6c985fc3261cb4ccf6d72c725780807e"></span> `GroundRover` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba5e17c124ec97ee9ed25907042ef61f35"></span> `SurfaceBoat` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba0d234e5bcf75c768eb0db6bf96e3c22d"></span> `Submarine` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95baceee3c48890aa63467460b92940d24fe"></span> `Hexarotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba782cacf1683e035f039e607f34e4e945"></span> `Octorotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba7f5a1551acfeb83770c0665760132e17"></span> `Tricopter` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95bab80c55e3e8ba28a29ace551cf3390763"></span> `FlappingWing` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba65c449ad44e2c0b6c1fffc5c5cea7413"></span> `Kite` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba06b101d8e4475605ca9d1e2217c7296a"></span> `VtolTailsitterDuorotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba8b5a7606cd877542d59f2edc0618d06a"></span> `VtolTailsitterQuadrotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95baac9f48fd3bb7a7e42f5ae811fec2781e"></span> `VtolTiltrotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95bad755986e4ea01f23bdf03c2653676d75"></span> `VtolFixedrotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95babf28f759e1d46a1198943c8882d652b2"></span> `VtolTailsitter` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba278136ab9f897733648f230a9a6f6384"></span> `VtolTiltwing` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba88cbbac22ccc3e79b5adc1af44d7b8ec"></span> `Parafoil` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba4786f3d8d1faa285ddecf2a74f16c922"></span> `Dodecarotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba27005abdd874048c19c30c061eb1d9ba"></span> `Decarotor` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba889d6c668249b544803bafc6c18dbf34"></span> `Parachute` |  
<span id="namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95ba35a7a97619a60e154205a06207e18b60"></span> `GenericMultirotor` |  

## Function Documentation


### operator<<() {#namespacemavsdk_1afe9c20bc5ec76ce959d7d6361e7287e9}

```
#include: autopilot.hpp
```
```cpp
MAVSDK_PUBLIC std::ostream & mavsdk::operator<<(std::ostream &os, const Autopilot &autopilot)
```


Stream operator to print information about an [Autopilot](namespacemavsdk.md#namespacemavsdk_1aba05635d1785223a4d7b457ae0407297).


**Parameters**

* std::ostream& **os** - 
* const [Autopilot](namespacemavsdk.md#namespacemavsdk_1aba05635d1785223a4d7b457ae0407297)& **autopilot** - 

**Returns**

&emsp;MAVSDK_PUBLIC std::ostream & - A reference to the stream.

### base64_encode() {#namespacemavsdk_1a941ae59331101898e2cbe2720d4d16b3}

```
#include: base64.hpp
```
```cpp
MAVSDK_PUBLIC std::string mavsdk::base64_encode(std::vector< uint8_t > &raw)
```


Encode raw bytes to a base64 string.


**Parameters**

* std::vector< uint8_t >& **raw** - Raw bytes

**Returns**

&emsp;MAVSDK_PUBLIC std::string - Base64 string

### base64_decode() {#namespacemavsdk_1a7f2b751289c1257fccf1d23aa087656a}

```
#include: base64.hpp
```
```cpp
MAVSDK_PUBLIC std::vector< uint8_t > mavsdk::base64_decode(const std::string &str)
```


Decode a base64 string into raw bytes.


**Parameters**

* const std::string& **str** - Base64 string

**Returns**

&emsp;MAVSDK_PUBLIC std::vector< uint8_t > - Raw bytes

### operator<<() {#namespacemavsdk_1a4582b6eac9ac0bd0cdda49aecaf4395b}

```
#include: compatibility_mode.hpp
```
```cpp
MAVSDK_TEST_EXPORT std::ostream & mavsdk::operator<<(std::ostream &os, const CompatibilityMode &mode)
```


Stream operator to print information about a [CompatibilityMode](namespacemavsdk.md#namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00).


**Parameters**

* std::ostream& **os** - 
* const [CompatibilityMode](namespacemavsdk.md#namespacemavsdk_1af0f9146b2086797ae56671d20bd29d00)& **mode** - 

**Returns**

&emsp;MAVSDK_TEST_EXPORT std::ostream & - A reference to the stream.

### to_string() {#namespacemavsdk_1a3aac85f81f4b57b1e94ee6444126da67}

```
#include: connection_result.hpp
```
```cpp
MAVSDK_PUBLIC std::string_view mavsdk::to_string(const ConnectionResult &result)
```


Convert [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992) to string.


**Parameters**

* const [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992)& **result** - 

**Returns**

&emsp;MAVSDK_PUBLIC std::string_view - A string representation of the enum.

### operator<<() {#namespacemavsdk_1ad44fcd033d04558206f7b68517308071}

```
#include: connection_result.hpp
```
```cpp
MAVSDK_PUBLIC std::ostream & mavsdk::operator<<(std::ostream &str, const ConnectionResult &result)
```


Stream operator to print information about a [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992).


**Parameters**

* std::ostream& **str** - 
* const [ConnectionResult](namespacemavsdk.md#namespacemavsdk_1a0bad93f6d037051ac3906a0bcc09f992)& **result** - 

**Returns**

&emsp;MAVSDK_PUBLIC std::ostream & - A reference to the stream.

### operator==() {#namespacemavsdk_1a47860c6de189d043fc1add6bb5f73abc}

```
#include: math_utils.hpp
```
```cpp
MAVSDK_PUBLIC bool mavsdk::operator==(const Quaternion &lhs, const Quaternion &rhs)
```


Equality comparison for [Quaternion](structmavsdk_1_1_quaternion.md). NaN-aware: two NaN components compare equal.


**Parameters**

* const [Quaternion](structmavsdk_1_1_quaternion.md)& **lhs** - 
* const [Quaternion](structmavsdk_1_1_quaternion.md)& **rhs** - 

**Returns**

&emsp;MAVSDK_PUBLIC bool - 

### operator==() {#namespacemavsdk_1ad4ed15203a218b74d4e3615b19894023}

```
#include: math_utils.hpp
```
```cpp
MAVSDK_PUBLIC bool mavsdk::operator==(const EulerAngle &lhs, const EulerAngle &rhs)
```


Equality comparison for [EulerAngle](structmavsdk_1_1_euler_angle.md). NaN-aware: two NaN components compare equal.


**Parameters**

* const [EulerAngle](structmavsdk_1_1_euler_angle.md)& **lhs** - 
* const [EulerAngle](structmavsdk_1_1_euler_angle.md)& **rhs** - 

**Returns**

&emsp;MAVSDK_PUBLIC bool - 

### to_euler_angle_from_quaternion() {#namespacemavsdk_1a21544f81c4eb8499c00f1174499d7030}

```
#include: math_utils.hpp
```
```cpp
MAVSDK_PUBLIC EulerAngle mavsdk::to_euler_angle_from_quaternion(Quaternion quaternion)
```


Convert a [Quaternion](structmavsdk_1_1_quaternion.md) to [EulerAngle](structmavsdk_1_1_euler_angle.md) in degrees (ZYX Tait-Bryan).

The argument to asinf is clamped to [-1, 1] so floating-point rounding cannot drive the pitch to NaN at gimbal lock.

**Parameters**

* [Quaternion](structmavsdk_1_1_quaternion.md) **quaternion** - Input [Quaternion](structmavsdk_1_1_quaternion.md) (does not need to be exactly normalised).

**Returns**

&emsp;MAVSDK_PUBLIC [EulerAngle](structmavsdk_1_1_euler_angle.md) - [EulerAngle](structmavsdk_1_1_euler_angle.md) with roll, pitch, yaw in degrees.

### to_quaternion_from_euler_angle() {#namespacemavsdk_1a71efdc8df29c9e36431318137634d93d}

```
#include: math_utils.hpp
```
```cpp
MAVSDK_PUBLIC Quaternion mavsdk::to_quaternion_from_euler_angle(EulerAngle euler_angle)
```


Convert an [EulerAngle](structmavsdk_1_1_euler_angle.md) (degrees) to a [Quaternion](structmavsdk_1_1_quaternion.md) (ZYX Tait-Bryan).


**Parameters**

* [EulerAngle](structmavsdk_1_1_euler_angle.md) **euler_angle** - Input [EulerAngle](structmavsdk_1_1_euler_angle.md) in degrees.

**Returns**

&emsp;MAVSDK_PUBLIC [Quaternion](structmavsdk_1_1_quaternion.md) - Normalised [Quaternion](structmavsdk_1_1_quaternion.md).

### operator*() {#namespacemavsdk_1ad2012780466b6c652ab80ce6e014c2e8}

```
#include: math_utils.hpp
```
```cpp
MAVSDK_PUBLIC Quaternion mavsdk::operator*(const Quaternion &lhs, const Quaternion &rhs)
```


Hamilton product of two Quaternions; composes rotations.

(lhs * rhs) applies rhs first, then lhs.

**Parameters**

* const [Quaternion](structmavsdk_1_1_quaternion.md)& **lhs** - Left-hand side [Quaternion](structmavsdk_1_1_quaternion.md).
* const [Quaternion](structmavsdk_1_1_quaternion.md)& **rhs** - Right-hand side [Quaternion](structmavsdk_1_1_quaternion.md).

**Returns**

&emsp;MAVSDK_PUBLIC [Quaternion](structmavsdk_1_1_quaternion.md) - Composed [Quaternion](structmavsdk_1_1_quaternion.md).

### to_rad_from_deg() {#namespacemavsdk_1adca90fd4bd3af244bfde5561bc8d72d8}

```
#include: math_utils.hpp
```
```cpp
T mavsdk::to_rad_from_deg(T deg)
```


Convert degrees to radians.

<parameterlist kind="templateparam"><parameteritem>
<parameternamelist>
<parametername>T</parametername>
</parameternamelist>
<parameterdescription>
<para>Numeric type. </para>
</parameterdescription>
</parameteritem>
</parameterlist>

**Parameters**

* T **deg** - Angle in degrees.

**Returns**

&emsp;T - Angle in radians.

### to_deg_from_rad() {#namespacemavsdk_1a43239ca183cfc12177d974821150f857}

```
#include: math_utils.hpp
```
```cpp
T mavsdk::to_deg_from_rad(T rad)
```


Convert radians to degrees.

<parameterlist kind="templateparam"><parameteritem>
<parameternamelist>
<parametername>T</parametername>
</parameternamelist>
<parameterdescription>
<para>Numeric type. </para>
</parameterdescription>
</parameteritem>
</parameterlist>

**Parameters**

* T **rad** - Angle in radians.

**Returns**

&emsp;T - Angle in degrees.

### constrain() {#namespacemavsdk_1a37295e1b92021003968aa7f9b4f86d6e}

```
#include: math_utils.hpp
```
```cpp
T mavsdk::constrain(T input, T min, T max)
```


Clamp a value to a closed interval [min, max].

<parameterlist kind="templateparam"><parameteritem>
<parameternamelist>
<parametername>T</parametername>
</parameternamelist>
<parameterdescription>
<para>Numeric type comparable with operator&lt;. </para>
</parameterdescription>
</parameteritem>
</parameterlist>

**Parameters**

* T **input** - Value to clamp.
* T **min** - Lower bound (inclusive).
* T **max** - Upper bound (inclusive).

**Returns**

&emsp;T - input clamped to [min, max].

### to_string() {#namespacemavsdk_1af551264e68fce3e9882bb1900a205ac9}

```
#include: mav_type.hpp
```
```cpp
MAVSDK_PUBLIC std::string_view mavsdk::to_string(MavType mav_type)
```


Convert a [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) to a string.


**Parameters**

* [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) **mav_type** - 

**Returns**

&emsp;MAVSDK_PUBLIC std::string_view - A string representation of the [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3).

### operator<<() {#namespacemavsdk_1adcff459d54b6defa0f634419b50f8394}

```
#include: mav_type.hpp
```
```cpp
MAVSDK_PUBLIC std::ostream & mavsdk::operator<<(std::ostream &os, const MavType &mav_type)
```


Stream operator to print information about a [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3).


**Parameters**

* std::ostream& **os** - 
* const [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3)& **mav_type** - 

**Returns**

&emsp;MAVSDK_PUBLIC std::ostream & - A reference to the stream.

### overloaded() {#namespacemavsdk_1a724e321aaff91eb2ba28279e0292e552}

```
#include: overloaded.hpp
```
```cpp
mavsdk::overloaded(Ts...) -> overloaded< Ts... >
```


Template deduction helper for [overloaded](structmavsdk_1_1overloaded.md).


**Parameters**

* Ts...  - 

### operator<<() {#namespacemavsdk_1a8cfa1330cee2ef5c82f295a04d98ec4a}

```
#include: vehicle.hpp
```
```cpp
MAVSDK_PUBLIC std::ostream & mavsdk::operator<<(std::ostream &os, const Vehicle &vehicle)
```


Stream operator to print information about a [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b).


**Parameters**

* std::ostream& **os** - 
* const [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b)& **vehicle** - 

**Returns**

&emsp;MAVSDK_PUBLIC std::ostream & - A reference to the stream.

### to_vehicle_from_mav_type() {#namespacemavsdk_1a25bd70a1706ba2db578aeb042a47a44b}

```
#include: vehicle.hpp
```
```cpp
MAVSDK_PUBLIC Vehicle mavsdk::to_vehicle_from_mav_type(MavType type)
```


Convert a [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) to a [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b).


**Parameters**

* [MavType](namespacemavsdk.md#namespacemavsdk_1a536046800f0b0efdf994a96a6a3e49f3) **type** - 

**Returns**

&emsp;MAVSDK_PUBLIC [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b) - The corresponding [Vehicle](namespacemavsdk.md#namespacemavsdk_1a9e3a3a502dc8313cb931a8a44cc6f95b), or `Vehicle::Unknown` if the type is not a vehicle.