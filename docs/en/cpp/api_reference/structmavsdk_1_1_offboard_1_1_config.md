# mavsdk::Offboard::Config Struct Reference
`#include: offboard.hpp`

----


Configuration for offboard control. 


## Data Fields


bool [automatic_mode_switching](#structmavsdk_1_1_offboard_1_1_config_1aaf3833dd5f540f44c5932c30283a0606) {true} - Automatically switch flight modes on start/stop and stop streaming setpoints if the vehicle leaves offboard mode. Disable to manage flight modes externally (e.g. via RC switch) or to stop streaming setpoints without switching to Hold mode.


## Field Documentation


### automatic_mode_switching {#structmavsdk_1_1_offboard_1_1_config_1aaf3833dd5f540f44c5932c30283a0606}

```cpp
bool mavsdk::Offboard::Config::automatic_mode_switching {true}
```


Automatically switch flight modes on start/stop and stop streaming setpoints if the vehicle leaves offboard mode. Disable to manage flight modes externally (e.g. via RC switch) or to stop streaming setpoints without switching to Hold mode.

