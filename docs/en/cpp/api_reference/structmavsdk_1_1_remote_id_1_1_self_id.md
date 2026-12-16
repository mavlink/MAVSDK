# mavsdk::RemoteId::SelfId Struct Reference
`#include: remote_id.hpp`

----


Self-ID flight description or emergency text (OPEN_DRONE_ID_SELF_ID). 


## Data Fields


[DescriptionType](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1af686167e681a118471f3086ff8616195) [description_type](#structmavsdk_1_1_remote_id_1_1_self_id_1a148ce769ca089ab356c3cae24d7bc48d) {} - Type of the description field.

std::string [description](#structmavsdk_1_1_remote_id_1_1_self_id_1a1d3c4ba302f7dd8d0d2502e25f4a1b65) {} - Description text (up to 23 ASCII characters).


## Field Documentation


### description_type {#structmavsdk_1_1_remote_id_1_1_self_id_1a148ce769ca089ab356c3cae24d7bc48d}

```cpp
DescriptionType mavsdk::RemoteId::SelfId::description_type {}
```


Type of the description field.


### description {#structmavsdk_1_1_remote_id_1_1_self_id_1a1d3c4ba302f7dd8d0d2502e25f4a1b65}

```cpp
std::string mavsdk::RemoteId::SelfId::description {}
```


Description text (up to 23 ASCII characters).

