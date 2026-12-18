# mavsdk::RemoteId Class Reference
`#include: remote_id.hpp`

----


Provide ground-station side Open Drone ID (Remote ID) support. 


Configures and streams operator/UA identification and operator location messages (OPEN_DRONE_ID_BASIC_ID, OPEN_DRONE_ID_OPERATOR_ID, OPEN_DRONE_ID_SELF_ID, OPEN_DRONE_ID_SYSTEM) to the vehicle or onboard Remote ID transmitter, and exposes arming readiness from OPEN_DRONE_ID_ARM_STATUS. 


## Data Structures


struct [BasicId](structmavsdk_1_1_remote_id_1_1_basic_id.md)

struct [OperatorId](structmavsdk_1_1_remote_id_1_1_operator_id.md)

struct [SelfId](structmavsdk_1_1_remote_id_1_1_self_id.md)

struct [OperatorLocation](structmavsdk_1_1_remote_id_1_1_operator_location.md)

struct [ArmStatusInfo](structmavsdk_1_1_remote_id_1_1_arm_status_info.md)

## Public Types


Type | Description
--- | ---
enum [IdType](#classmavsdk_1_1_remote_id_1a568e918ecd676963a3ae3ea0b00bd66c) | Indicates the format for the uas_id field in [BasicId](structmavsdk_1_1_remote_id_1_1_basic_id.md).
enum [UaType](#classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3f) | Indicates the type of UA (Unmanned Aircraft).
enum [OperatorIdType](#classmavsdk_1_1_remote_id_1ab3fa52e799fe9b2fe3ae40b50940d529) | Indicates the type of the operator_id field in [OperatorId](structmavsdk_1_1_remote_id_1_1_operator_id.md).
enum [DescriptionType](#classmavsdk_1_1_remote_id_1af686167e681a118471f3086ff8616195) | Indicates the type of the description field in [SelfId](structmavsdk_1_1_remote_id_1_1_self_id.md).
enum [OperatorLocationType](#classmavsdk_1_1_remote_id_1ad7848557dc7729e83e30139127d2b66a) | Specifies the operator location type.
enum [ClassificationType](#classmavsdk_1_1_remote_id_1afc56ba0c28a4df6e62eeff7c472ac7aa) | Specifies the classification type of the UA.
enum [CategoryEu](#classmavsdk_1_1_remote_id_1afc09107fad3fb7a2aac34602c37d4e8b) | EU category for the UA when classification_type is CLASSIFICATION_TYPE_EU.
enum [ClassEu](#classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4b) | EU class for the UA when classification_type is CLASSIFICATION_TYPE_EU.
enum [ArmStatus](#classmavsdk_1_1_remote_id_1ae710eea48cadf863eccfe99f1727c44a) | Remote ID arming readiness status (OPEN_DRONE_ID_ARM_STATUS).
enum [Result](#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) | Possible results returned for remote_id requests.
std::function< void([Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f))> [ResultCallback](#classmavsdk_1_1_remote_id_1a0ef037766fe7950a268604c1dab45eee) | Callback type for asynchronous [RemoteId](classmavsdk_1_1_remote_id.md) calls.
std::function< void([ArmStatusInfo](structmavsdk_1_1_remote_id_1_1_arm_status_info.md))> [ArmStatusCallback](#classmavsdk_1_1_remote_id_1a985368a5bec534f4be78318273f1ac61) | Callback type for subscribe_arm_status.
[Handle](classmavsdk_1_1_handle.md)< [ArmStatusInfo](structmavsdk_1_1_remote_id_1_1_arm_status_info.md) > [ArmStatusHandle](#classmavsdk_1_1_remote_id_1aee54841f9b721507f38f7ae87e3a02e8) | [Handle](classmavsdk_1_1_handle.md) type for subscribe_arm_status.

## Public Member Functions


Type | Name | Description
---: | --- | ---
&nbsp; | [RemoteId](#classmavsdk_1_1_remote_id_1a85744d4601b530b4c3eab2c6667bfc99) ([System](classmavsdk_1_1_system.md) & system) | Constructor. Creates the plugin for a specific [System](classmavsdk_1_1_system.md).
&nbsp; | [RemoteId](#classmavsdk_1_1_remote_id_1a7f263fe9a042be107a9cc7b019596d42) (std::shared_ptr< [System](classmavsdk_1_1_system.md) > system) | Constructor. Creates the plugin for a specific [System](classmavsdk_1_1_system.md).
&nbsp; | [~RemoteId](#classmavsdk_1_1_remote_id_1acc2dcdab3a73ec314bff012e342797c0) () override | Destructor (internal use only).
&nbsp; | [RemoteId](#classmavsdk_1_1_remote_id_1a4ae800b738b5e27c4c24009da383b651) (const RemoteId & other) | Copy constructor.
[Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) | [set_basic_id](#classmavsdk_1_1_remote_id_1ac712901a49783dae9a4cff6176dafed2) ([BasicId](structmavsdk_1_1_remote_id_1_1_basic_id.md) basic_id)const | Set the unmanned aircraft basic identification (OPEN_DRONE_ID_BASIC_ID).
[Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) | [set_operator_id](#classmavsdk_1_1_remote_id_1ac58f3e2eb6d941d6ca179f7c42884efc) ([OperatorId](structmavsdk_1_1_remote_id_1_1_operator_id.md) operator_id)const | Set the CAA-registered operator ID (OPEN_DRONE_ID_OPERATOR_ID).
[Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) | [set_self_id](#classmavsdk_1_1_remote_id_1a6360566541b3fd737c6ad4fbc3067082) ([SelfId](structmavsdk_1_1_remote_id_1_1_self_id.md) self_id)const | Set the optional self-ID flight description or emergency text (OPEN_DRONE_ID_SELF_ID).
[Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) | [set_operator_location](#classmavsdk_1_1_remote_id_1a75b6096ff3e3b43bfc54b4ae14b056c6) ([OperatorLocation](structmavsdk_1_1_remote_id_1_1_operator_location.md) operator_location)const | Set operator location, UA classification, and optional swarm area info (OPEN_DRONE_ID_SYSTEM).
[ArmStatusHandle](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1aee54841f9b721507f38f7ae87e3a02e8) | [subscribe_arm_status](#classmavsdk_1_1_remote_id_1a055d1d2a3acdba5a0f4affdd683ed266) (const [ArmStatusCallback](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1a985368a5bec534f4be78318273f1ac61) & callback) | Subscribe to Remote ID arm status updates (OPEN_DRONE_ID_ARM_STATUS).
void | [unsubscribe_arm_status](#classmavsdk_1_1_remote_id_1ade1ca076aa7dd4d9e4c31d0305172d0e) ([ArmStatusHandle](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1aee54841f9b721507f38f7ae87e3a02e8) handle) | Unsubscribe from subscribe_arm_status.
[ArmStatusInfo](structmavsdk_1_1_remote_id_1_1_arm_status_info.md) | [arm_status](#classmavsdk_1_1_remote_id_1a7bfd73cac9029859c6cd06b2db87be4a) () const | Poll for '[ArmStatusInfo](structmavsdk_1_1_remote_id_1_1_arm_status_info.md)' (blocking).
const [RemoteId](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1a85744d4601b530b4c3eab2c6667bfc99) & | [operator=](#classmavsdk_1_1_remote_id_1acdf4d016fb9699d48d1ff473dc944566) (const [RemoteId](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1a85744d4601b530b4c3eab2c6667bfc99) &)=delete | Equality operator (object is not copyable).


## Constructor & Destructor Documentation


### RemoteId() {#classmavsdk_1_1_remote_id_1a85744d4601b530b4c3eab2c6667bfc99}
```cpp
mavsdk::RemoteId::RemoteId(System &system)
```


Constructor. Creates the plugin for a specific [System](classmavsdk_1_1_system.md).

The plugin is typically created as shown below: 

```cpp
auto remote_id = RemoteId(system);
```

**Parameters**

* [System](classmavsdk_1_1_system.md)& **system** - The specific system associated with this plugin.

### RemoteId() {#classmavsdk_1_1_remote_id_1a7f263fe9a042be107a9cc7b019596d42}
```cpp
mavsdk::RemoteId::RemoteId(std::shared_ptr< System > system)
```


Constructor. Creates the plugin for a specific [System](classmavsdk_1_1_system.md).

The plugin is typically created as shown below: 

```cpp
auto remote_id = RemoteId(system);
```

**Parameters**

* std::shared_ptr< [System](classmavsdk_1_1_system.md) > **system** - The specific system associated with this plugin.

### ~RemoteId() {#classmavsdk_1_1_remote_id_1acc2dcdab3a73ec314bff012e342797c0}
```cpp
mavsdk::RemoteId::~RemoteId() override
```


Destructor (internal use only).


### RemoteId() {#classmavsdk_1_1_remote_id_1a4ae800b738b5e27c4c24009da383b651}
```cpp
mavsdk::RemoteId::RemoteId(const RemoteId &other)
```


Copy constructor.


**Parameters**

* const RemoteId& **other** - 

## Member Typdef Documentation


### typedef ResultCallback {#classmavsdk_1_1_remote_id_1a0ef037766fe7950a268604c1dab45eee}

```cpp
using mavsdk::RemoteId::ResultCallback =  std::function<void(Result)>
```


Callback type for asynchronous [RemoteId](classmavsdk_1_1_remote_id.md) calls.


### typedef ArmStatusCallback {#classmavsdk_1_1_remote_id_1a985368a5bec534f4be78318273f1ac61}

```cpp
using mavsdk::RemoteId::ArmStatusCallback =  std::function<void(ArmStatusInfo)>
```


Callback type for subscribe_arm_status.


### typedef ArmStatusHandle {#classmavsdk_1_1_remote_id_1aee54841f9b721507f38f7ae87e3a02e8}

```cpp
using mavsdk::RemoteId::ArmStatusHandle =  Handle<ArmStatusInfo>
```


[Handle](classmavsdk_1_1_handle.md) type for subscribe_arm_status.


## Member Enumeration Documentation


### enum IdType {#classmavsdk_1_1_remote_id_1a568e918ecd676963a3ae3ea0b00bd66c}


Indicates the format for the uas_id field in [BasicId](structmavsdk_1_1_remote_id_1_1_basic_id.md).


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1a568e918ecd676963a3ae3ea0b00bd66ca6adf97f83acf6453d4a6a4b1070f3754"></span> `None` | No type defined.. 
<span id="classmavsdk_1_1_remote_id_1a568e918ecd676963a3ae3ea0b00bd66caa54372ef430f726c8343fc5550fade42"></span> `SerialNumber` | Manufacturer Serial Number (ANSI/CTA-2063 format).. 
<span id="classmavsdk_1_1_remote_id_1a568e918ecd676963a3ae3ea0b00bd66cae512bb0c6f6d459b55c6929a563ea746"></span> `CaaRegistrationId` | CAA (Civil Aviation Authority) registered ID. Format: [ICAO Country Code].[CAA Assigned ID].. 
<span id="classmavsdk_1_1_remote_id_1a568e918ecd676963a3ae3ea0b00bd66ca8d92461a9df5bbcb757e6949ce15c754"></span> `UtmAssignedUuid` | UTM (Unmanned Traffic Management) assigned UUID (RFC4122).. 
<span id="classmavsdk_1_1_remote_id_1a568e918ecd676963a3ae3ea0b00bd66ca1fbaffa3139f0e39cb706765c14ebb98"></span> `SpecificSessionId` | A 20 byte ID for a specific flight/session.. 

### enum UaType {#classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3f}


Indicates the type of UA (Unmanned Aircraft).


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa6adf97f83acf6453d4a6a4b1070f3754"></span> `None` | No UA type defined.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fade52829dd983634cfe2b05011a5a6089"></span> `Aeroplane` | Aeroplane/Airplane. Fixed wing.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa7779c057882da6f023ec32bd00e6b656"></span> `HelicopterOrMultirotor` | Helicopter or multirotor.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa38e0e67fe8415b21281292ac29411b54"></span> `Gyroplane` | Gyroplane.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fada7bb3331bff2cdb9762717835943ecc"></span> `HybridLift` | VTOL (Vertical Take-Off and Landing). Fixed wing aircraft that can take off vertically.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa24f14913c97f3201b7438dabfb3682e0"></span> `Ornithopter` | Ornithopter.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa4478825cc7d5fe8b90892985f941acdf"></span> `Glider` | Glider.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa65c449ad44e2c0b6c1fffc5c5cea7413"></span> `Kite` | Kite.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa3dd340796c8755fa272c9b776f7b1058"></span> `FreeBalloon` | Free Balloon.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa45437b7f0c093be0a3b50f06b6c71908"></span> `CaptiveBalloon` | Captive Balloon.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fade750545706d10adc6a3b6ca1b0f7c3f"></span> `Airship` | Airship. E.g. a blimp.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3faae50eb8262c2e64baad14d9ffbfd2b43"></span> `FreeFallParachute` | Free Fall/Parachute (unpowered).. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa15e8bfff2c10ca22da244d85b2bf7d94"></span> `Rocket` | Rocket.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa6bdebe35fe6e80b4db020b438528a20c"></span> `TetheredPoweredAircraft` | Tethered powered aircraft.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa9359d5f3ea6721150c54b95c46f49cba"></span> `GroundObstacle` | Ground Obstacle.. 
<span id="classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3fa6311ae17c1ee52b36e68aaf4ad066387"></span> `Other` | Other type of aircraft not listed earlier.. 

### enum OperatorIdType {#classmavsdk_1_1_remote_id_1ab3fa52e799fe9b2fe3ae40b50940d529}


Indicates the type of the operator_id field in [OperatorId](structmavsdk_1_1_remote_id_1_1_operator_id.md).


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1ab3fa52e799fe9b2fe3ae40b50940d529a1483d40f72f6777472485333f40794b9"></span> `Caa` | CAA (Civil Aviation Authority) registered operator ID.. 

### enum DescriptionType {#classmavsdk_1_1_remote_id_1af686167e681a118471f3086ff8616195}


Indicates the type of the description field in [SelfId](structmavsdk_1_1_remote_id_1_1_self_id.md).


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1af686167e681a118471f3086ff8616195a9dffbf69ffba8bc38bc4e01abf4b1675"></span> `Text` | Optional free-form text description of the purpose of the flight.. 
<span id="classmavsdk_1_1_remote_id_1af686167e681a118471f3086ff8616195aa3fa706f20bc0b7858b7ae6932261940"></span> `Emergency` | Optional additional clarification when status is emergency.. 
<span id="classmavsdk_1_1_remote_id_1af686167e681a118471f3086ff8616195a802ec171785b37272c728ea9e10bdef7"></span> `ExtendedStatus` | Optional additional clarification when status is not emergency.. 

### enum OperatorLocationType {#classmavsdk_1_1_remote_id_1ad7848557dc7729e83e30139127d2b66a}


Specifies the operator location type.


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1ad7848557dc7729e83e30139127d2b66aa56373a80447c41b9a29e500e62d6884e"></span> `Takeoff` | The location/altitude of the operator is the same as the take-off location.. 
<span id="classmavsdk_1_1_remote_id_1ad7848557dc7729e83e30139127d2b66aa2f8e5a60326bc09e2615e740745530a1"></span> `LiveGnss` | The location/altitude of the operator is dynamic (e.g. based on live GNSS data).. 
<span id="classmavsdk_1_1_remote_id_1ad7848557dc7729e83e30139127d2b66aa4457d440870ad6d42bab9082d9bf9b61"></span> `Fixed` | The location/altitude of the operator are fixed values.. 

### enum ClassificationType {#classmavsdk_1_1_remote_id_1afc56ba0c28a4df6e62eeff7c472ac7aa}


Specifies the classification type of the UA.


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1afc56ba0c28a4df6e62eeff7c472ac7aaa2af457eff1694fff8c7ef6c3a8974ce6"></span> `Undeclared` | The classification type for the UA is undeclared.. 
<span id="classmavsdk_1_1_remote_id_1afc56ba0c28a4df6e62eeff7c472ac7aaadbf59bd164fe55695cc7d960da4f1516"></span> `Eu` | The classification type for the UA follows EU (European Union) specifications.. 

### enum CategoryEu {#classmavsdk_1_1_remote_id_1afc09107fad3fb7a2aac34602c37d4e8b}


EU category for the UA when classification_type is CLASSIFICATION_TYPE_EU.


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1afc09107fad3fb7a2aac34602c37d4e8ba2af457eff1694fff8c7ef6c3a8974ce6"></span> `Undeclared` | Undeclared.. 
<span id="classmavsdk_1_1_remote_id_1afc09107fad3fb7a2aac34602c37d4e8bac3bf447eabe632720a3aa1a7ce401274"></span> `Open` | Open category.. 
<span id="classmavsdk_1_1_remote_id_1afc09107fad3fb7a2aac34602c37d4e8bafe0619d5f4999e09c622e32da7e7566a"></span> `Specific` | Specific category.. 
<span id="classmavsdk_1_1_remote_id_1afc09107fad3fb7a2aac34602c37d4e8ba2e768a9e3370f4f3dc13869f71c7c456"></span> `Certified` | Certified category.. 

### enum ClassEu {#classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4b}


EU class for the UA when classification_type is CLASSIFICATION_TYPE_EU.


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4ba2af457eff1694fff8c7ef6c3a8974ce6"></span> `Undeclared` | Undeclared.. 
<span id="classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4badb4073c49e90e2cf7bcf55cfbeb1a408"></span> `Class0` | Class 0.. 
<span id="classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4ba1a853a1f8ccec546f0ba357cf8d33aa3"></span> `Class1` | Class 1.. 
<span id="classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4bacc5c776dab07ee285f226495b48c6f88"></span> `Class2` | Class 2.. 
<span id="classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4ba1d392bcd8a38f07c0749608b230785a0"></span> `Class3` | Class 3.. 
<span id="classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4babc2ffbdc04f67e17a417da4f3a029db6"></span> `Class4` | Class 4.. 
<span id="classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4ba7b7a530cd4038d55de3401c35a535169"></span> `Class5` | Class 5.. 
<span id="classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4bad28a21fe2ad478c011dd6e2d963727bb"></span> `Class6` | Class 6.. 

### enum ArmStatus {#classmavsdk_1_1_remote_id_1ae710eea48cadf863eccfe99f1727c44a}


Remote ID arming readiness status (OPEN_DRONE_ID_ARM_STATUS).


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1ae710eea48cadf863eccfe99f1727c44aa88183b946cc5f0e8c96b2e66e1c74a7e"></span> `Unknown` | Arm status has not been received yet or is unknown.. 
<span id="classmavsdk_1_1_remote_id_1ae710eea48cadf863eccfe99f1727c44aa6c0afce921633da24cf1e4c3fae5f36a"></span> `GoodToArm` | Passing Remote ID arming checks.. 
<span id="classmavsdk_1_1_remote_id_1ae710eea48cadf863eccfe99f1727c44aae95689b3914af8ddd7d61c00993cf508"></span> `PreArmFailGeneric` | Generic arming failure, see error string for details.. 

### enum Result {#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f}


Possible results returned for remote_id requests.


Value | Description
--- | ---
<span id="classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760fa88183b946cc5f0e8c96b2e66e1c74a7e"></span> `Unknown` | Unknown result. 
<span id="classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760fa505a83f220c02df2f85c3810cd9ceb38"></span> `Success` | Request succeeded. 
<span id="classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760fa1119faf72ba0dfb23aeea644fed960ad"></span> `NoSystem` | No system is connected. 
<span id="classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760fa094a6f6b0868122a9dd008cb91c083e4"></span> `ConnectionError` | Connection error. 
<span id="classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760fa253ca7dd096ee0956cccee4d376cab8b"></span> `InvalidArgument` | Invalid argument (e.g. string too long or out-of-range coordinates). 
<span id="classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760fa902b0d55fddef6f8d651fe1035b7d4bd"></span> `Error` | Error. 

## Member Function Documentation


### set_basic_id() {#classmavsdk_1_1_remote_id_1ac712901a49783dae9a4cff6176dafed2}
```cpp
Result mavsdk::RemoteId::set_basic_id(BasicId basic_id) const
```


Set the unmanned aircraft basic identification (OPEN_DRONE_ID_BASIC_ID).

Optional when the vehicle or Remote ID module already has its own built-in serial number configured. Once set, the plugin sends it immediately and refreshes it periodically.


This function is blocking.

**Parameters**

* [BasicId](structmavsdk_1_1_remote_id_1_1_basic_id.md) **basic_id** - 

**Returns**

&emsp;[Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) - [Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) of request.

### set_operator_id() {#classmavsdk_1_1_remote_id_1ac58f3e2eb6d941d6ca179f7c42884efc}
```cpp
Result mavsdk::RemoteId::set_operator_id(OperatorId operator_id) const
```


Set the CAA-registered operator ID (OPEN_DRONE_ID_OPERATOR_ID).

Once set, the plugin sends it immediately and refreshes it periodically.


This function is blocking.

**Parameters**

* [OperatorId](structmavsdk_1_1_remote_id_1_1_operator_id.md) **operator_id** - 

**Returns**

&emsp;[Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) - [Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) of request.

### set_self_id() {#classmavsdk_1_1_remote_id_1a6360566541b3fd737c6ad4fbc3067082}
```cpp
Result mavsdk::RemoteId::set_self_id(SelfId self_id) const
```


Set the optional self-ID flight description or emergency text (OPEN_DRONE_ID_SELF_ID).

Once set, the plugin sends it immediately and refreshes it periodically.


This function is blocking.

**Parameters**

* [SelfId](structmavsdk_1_1_remote_id_1_1_self_id.md) **self_id** - 

**Returns**

&emsp;[Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) - [Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) of request.

### set_operator_location() {#classmavsdk_1_1_remote_id_1a75b6096ff3e3b43bfc54b4ae14b056c6}
```cpp
Result mavsdk::RemoteId::set_operator_location(OperatorLocation operator_location) const
```


Set operator location, UA classification, and optional swarm area info (OPEN_DRONE_ID_SYSTEM).

Once set, the plugin sends OPEN_DRONE_ID_SYSTEM immediately and refreshes it periodically at 1 Hz so autopilots keep receiving fresh operator location updates.


This function is blocking.

**Parameters**

* [OperatorLocation](structmavsdk_1_1_remote_id_1_1_operator_location.md) **operator_location** - 

**Returns**

&emsp;[Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) - [Result](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ac291c0dd75e05e1d6728affac56d760f) of request.

### subscribe_arm_status() {#classmavsdk_1_1_remote_id_1a055d1d2a3acdba5a0f4affdd683ed266}
```cpp
ArmStatusHandle mavsdk::RemoteId::subscribe_arm_status(const ArmStatusCallback &callback)
```


Subscribe to Remote ID arm status updates (OPEN_DRONE_ID_ARM_STATUS).


**Parameters**

* const [ArmStatusCallback](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1a985368a5bec534f4be78318273f1ac61)& **callback** - 

**Returns**

&emsp;[ArmStatusHandle](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1aee54841f9b721507f38f7ae87e3a02e8) - 

### unsubscribe_arm_status() {#classmavsdk_1_1_remote_id_1ade1ca076aa7dd4d9e4c31d0305172d0e}
```cpp
void mavsdk::RemoteId::unsubscribe_arm_status(ArmStatusHandle handle)
```


Unsubscribe from subscribe_arm_status.


**Parameters**

* [ArmStatusHandle](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1aee54841f9b721507f38f7ae87e3a02e8) **handle** - 

### arm_status() {#classmavsdk_1_1_remote_id_1a7bfd73cac9029859c6cd06b2db87be4a}
```cpp
ArmStatusInfo mavsdk::RemoteId::arm_status() const
```


Poll for '[ArmStatusInfo](structmavsdk_1_1_remote_id_1_1_arm_status_info.md)' (blocking).


**Returns**

&emsp;[ArmStatusInfo](structmavsdk_1_1_remote_id_1_1_arm_status_info.md) - One [ArmStatusInfo](structmavsdk_1_1_remote_id_1_1_arm_status_info.md) update.

### operator=() {#classmavsdk_1_1_remote_id_1acdf4d016fb9699d48d1ff473dc944566}
```cpp
const RemoteId & mavsdk::RemoteId::operator=(const RemoteId &)=delete
```


Equality operator (object is not copyable).


**Parameters**

* const [RemoteId](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1a85744d4601b530b4c3eab2c6667bfc99)&  - 

**Returns**

&emsp;const [RemoteId](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1a85744d4601b530b4c3eab2c6667bfc99) & - 