# mavsdk::RemoteId::BasicId Struct Reference
`#include: remote_id.hpp`

----


Basic UA identification (OPEN_DRONE_ID_BASIC_ID). 


## Data Fields


[IdType](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1a568e918ecd676963a3ae3ea0b00bd66c) [id_type](#structmavsdk_1_1_remote_id_1_1_basic_id_1ac316d55a8263375e8752a8b0bd5717f8) {} - Format of the uas_id field.

[UaType](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1afc6960f10af84a01e067867ca4623b3f) [ua_type](#structmavsdk_1_1_remote_id_1_1_basic_id_1afd2a44f403575755c9d9ab9d41897109) {} - Type of UA (Unmanned Aircraft).

std::string [uas_id](#structmavsdk_1_1_remote_id_1_1_basic_id_1ae5799be973e7913f9761b65a4eee4e58) {} - UAS ID (up to 20 ASCII characters).


## Field Documentation


### id_type {#structmavsdk_1_1_remote_id_1_1_basic_id_1ac316d55a8263375e8752a8b0bd5717f8}

```cpp
IdType mavsdk::RemoteId::BasicId::id_type {}
```


Format of the uas_id field.


### ua_type {#structmavsdk_1_1_remote_id_1_1_basic_id_1afd2a44f403575755c9d9ab9d41897109}

```cpp
UaType mavsdk::RemoteId::BasicId::ua_type {}
```


Type of UA (Unmanned Aircraft).


### uas_id {#structmavsdk_1_1_remote_id_1_1_basic_id_1ae5799be973e7913f9761b65a4eee4e58}

```cpp
std::string mavsdk::RemoteId::BasicId::uas_id {}
```


UAS ID (up to 20 ASCII characters).

