# mavsdk::RemoteId::ArmStatusInfo Struct Reference
`#include: remote_id.hpp`

----


Remote ID arm status report (OPEN_DRONE_ID_ARM_STATUS). 


## Data Fields


[ArmStatus](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ae710eea48cadf863eccfe99f1727c44a) [status](#structmavsdk_1_1_remote_id_1_1_arm_status_info_1a90bf9a75c601adc7c4853c0b0d2b0379) {} - Status level indicating if arming is allowed.

std::string [error](#structmavsdk_1_1_remote_id_1_1_arm_status_info_1a83b476accbd2c1d3211692fbbc19131c) {} - Human-readable error message (empty when status is ARM_STATUS_GOOD_TO_ARM).


## Field Documentation


### status {#structmavsdk_1_1_remote_id_1_1_arm_status_info_1a90bf9a75c601adc7c4853c0b0d2b0379}

```cpp
ArmStatus mavsdk::RemoteId::ArmStatusInfo::status {}
```


Status level indicating if arming is allowed.


### error {#structmavsdk_1_1_remote_id_1_1_arm_status_info_1a83b476accbd2c1d3211692fbbc19131c}

```cpp
std::string mavsdk::RemoteId::ArmStatusInfo::error {}
```


Human-readable error message (empty when status is ARM_STATUS_GOOD_TO_ARM).

