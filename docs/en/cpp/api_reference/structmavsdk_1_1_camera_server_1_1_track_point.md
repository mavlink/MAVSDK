# mavsdk::CameraServer::TrackPoint Struct Reference
`#include: camera_server.hpp`

----


Point description type. 


## Data Fields


float [point_x](#structmavsdk_1_1_camera_server_1_1_track_point_1a1f8e102e4298e76baaa6a5cff8d8ad24) {} - Point to track x value (normalized 0..1, 0 is left, 1 is right).

float [point_y](#structmavsdk_1_1_camera_server_1_1_track_point_1aca0cfb45d93117e650b02885b49bac8f) {} - Point to track y value (normalized 0..1, 0 is top, 1 is bottom).

float [radius](#structmavsdk_1_1_camera_server_1_1_track_point_1a5894beb5581737c917c1e87b83ae52de) {} - Point radius (normalized 0..1, 0 is one pixel, 1 is full image width).


## Field Documentation


### point_x {#structmavsdk_1_1_camera_server_1_1_track_point_1a1f8e102e4298e76baaa6a5cff8d8ad24}

```cpp
float mavsdk::CameraServer::TrackPoint::point_x {}
```


Point to track x value (normalized 0..1, 0 is left, 1 is right).


### point_y {#structmavsdk_1_1_camera_server_1_1_track_point_1aca0cfb45d93117e650b02885b49bac8f}

```cpp
float mavsdk::CameraServer::TrackPoint::point_y {}
```


Point to track y value (normalized 0..1, 0 is top, 1 is bottom).


### radius {#structmavsdk_1_1_camera_server_1_1_track_point_1a5894beb5581737c917c1e87b83ae52de}

```cpp
float mavsdk::CameraServer::TrackPoint::radius {}
```


Point radius (normalized 0..1, 0 is one pixel, 1 is full image width).

