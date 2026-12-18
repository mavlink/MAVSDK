# mavsdk::RemoteId::OperatorLocation Struct Reference
`#include: remote_id.hpp`

----


Operator location, UA classification, and swarm area info (OPEN_DRONE_ID_SYSTEM). 


## Data Fields


[OperatorLocationType](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1ad7848557dc7729e83e30139127d2b66a) [location_type](#structmavsdk_1_1_remote_id_1_1_operator_location_1a84565c45877803577abcc5c16c5b1c2e) {} - How the operator location is determined.

double [latitude_deg](#structmavsdk_1_1_remote_id_1_1_operator_location_1a141c3f300f1b4aff90ef4fccb267ed20) {double(NAN)} - Operator latitude in degrees (-90 to +90, NaN if unknown).

double [longitude_deg](#structmavsdk_1_1_remote_id_1_1_operator_location_1a9b974df91b5b201316ec57921ca0b1ad) {double(NAN)} - Operator longitude in degrees (-180 to +180, NaN if unknown).

float [altitude_geodetic_m](#structmavsdk_1_1_remote_id_1_1_operator_location_1ae2a359fae176ce9b16a43708763fe062) {float(NAN)} - Operator geodetic altitude (WGS84) in meters (NaN if unknown).

[ClassificationType](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1afc56ba0c28a4df6e62eeff7c472ac7aa) [classification_type](#structmavsdk_1_1_remote_id_1_1_operator_location_1a8be1a9798dd9f0deb4236a41af79e77c) {} - Classification type of the UA.

[CategoryEu](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1afc09107fad3fb7a2aac34602c37d4e8b) [category_eu](#structmavsdk_1_1_remote_id_1_1_operator_location_1a270de46d5f6e40707b0946897855fb7e) {} - EU category (used when classification_type is CLASSIFICATION_TYPE_EU).

[ClassEu](classmavsdk_1_1_remote_id.md#classmavsdk_1_1_remote_id_1a34ce441467cca6864e775c34ff38cf4b) [class_eu](#structmavsdk_1_1_remote_id_1_1_operator_location_1a28c5659dfb02928ccf43b1db7805f07d) {} - EU class (used when classification_type is CLASSIFICATION_TYPE_EU).

uint32_t [area_count](#structmavsdk_1_1_remote_id_1_1_operator_location_1ae669b3ca6f82a1b745eccb1fe341ba11) {} - Number of aircraft in the group/formation (0 or 1 for a single UA; wire defaults to 1 if 0).

uint32_t [area_radius_m](#structmavsdk_1_1_remote_id_1_1_operator_location_1a6408b7cb9bbee5b06b6c06b2afe1a9bb) {} - Radius of the cylindrical area of the group/formation in meters (0 for a single UA).

float [area_ceiling_m](#structmavsdk_1_1_remote_id_1_1_operator_location_1a27cfb79106513478ccba85ad6e2d93b3) {float(NAN)} - Area operations ceiling (WGS84) in meters (NaN if unknown).

float [area_floor_m](#structmavsdk_1_1_remote_id_1_1_operator_location_1ab817fef93806eacd352312425531b9a7) {float(NAN)} - Area operations floor (WGS84) in meters (NaN if unknown).

uint64_t [time_utc_us](#structmavsdk_1_1_remote_id_1_1_operator_location_1aa401c663dc65caf57f033612218dfafb) {} - UTC Unix timestamp in microseconds (0 to stamp automatically from the host system UTC clock on each send).


## Field Documentation


### location_type {#structmavsdk_1_1_remote_id_1_1_operator_location_1a84565c45877803577abcc5c16c5b1c2e}

```cpp
OperatorLocationType mavsdk::RemoteId::OperatorLocation::location_type {}
```


How the operator location is determined.


### latitude_deg {#structmavsdk_1_1_remote_id_1_1_operator_location_1a141c3f300f1b4aff90ef4fccb267ed20}

```cpp
double mavsdk::RemoteId::OperatorLocation::latitude_deg {double(NAN)}
```


Operator latitude in degrees (-90 to +90, NaN if unknown).


### longitude_deg {#structmavsdk_1_1_remote_id_1_1_operator_location_1a9b974df91b5b201316ec57921ca0b1ad}

```cpp
double mavsdk::RemoteId::OperatorLocation::longitude_deg {double(NAN)}
```


Operator longitude in degrees (-180 to +180, NaN if unknown).


### altitude_geodetic_m {#structmavsdk_1_1_remote_id_1_1_operator_location_1ae2a359fae176ce9b16a43708763fe062}

```cpp
float mavsdk::RemoteId::OperatorLocation::altitude_geodetic_m {float(NAN)}
```


Operator geodetic altitude (WGS84) in meters (NaN if unknown).


### classification_type {#structmavsdk_1_1_remote_id_1_1_operator_location_1a8be1a9798dd9f0deb4236a41af79e77c}

```cpp
ClassificationType mavsdk::RemoteId::OperatorLocation::classification_type {}
```


Classification type of the UA.


### category_eu {#structmavsdk_1_1_remote_id_1_1_operator_location_1a270de46d5f6e40707b0946897855fb7e}

```cpp
CategoryEu mavsdk::RemoteId::OperatorLocation::category_eu {}
```


EU category (used when classification_type is CLASSIFICATION_TYPE_EU).


### class_eu {#structmavsdk_1_1_remote_id_1_1_operator_location_1a28c5659dfb02928ccf43b1db7805f07d}

```cpp
ClassEu mavsdk::RemoteId::OperatorLocation::class_eu {}
```


EU class (used when classification_type is CLASSIFICATION_TYPE_EU).


### area_count {#structmavsdk_1_1_remote_id_1_1_operator_location_1ae669b3ca6f82a1b745eccb1fe341ba11}

```cpp
uint32_t mavsdk::RemoteId::OperatorLocation::area_count {}
```


Number of aircraft in the group/formation (0 or 1 for a single UA; wire defaults to 1 if 0).


### area_radius_m {#structmavsdk_1_1_remote_id_1_1_operator_location_1a6408b7cb9bbee5b06b6c06b2afe1a9bb}

```cpp
uint32_t mavsdk::RemoteId::OperatorLocation::area_radius_m {}
```


Radius of the cylindrical area of the group/formation in meters (0 for a single UA).


### area_ceiling_m {#structmavsdk_1_1_remote_id_1_1_operator_location_1a27cfb79106513478ccba85ad6e2d93b3}

```cpp
float mavsdk::RemoteId::OperatorLocation::area_ceiling_m {float(NAN)}
```


Area operations ceiling (WGS84) in meters (NaN if unknown).


### area_floor_m {#structmavsdk_1_1_remote_id_1_1_operator_location_1ab817fef93806eacd352312425531b9a7}

```cpp
float mavsdk::RemoteId::OperatorLocation::area_floor_m {float(NAN)}
```


Area operations floor (WGS84) in meters (NaN if unknown).


### time_utc_us {#structmavsdk_1_1_remote_id_1_1_operator_location_1aa401c663dc65caf57f033612218dfafb}

```cpp
uint64_t mavsdk::RemoteId::OperatorLocation::time_utc_us {}
```


UTC Unix timestamp in microseconds (0 to stamp automatically from the host system UTC clock on each send).

