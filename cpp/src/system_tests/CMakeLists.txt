add_executable(system_tests_runner
    camera_definition.cpp
    camera_mode.cpp
    camera_take_photo.cpp
    camera_take_photo_interval.cpp
    camera_format_storage.cpp
    camera_settings.cpp
    camera_setting_types.cpp
    camera_storage.cpp
    camera_list_cameras.cpp
    camera_video_stream.cpp
    camera_zoom_focus.cpp
    component_metadata.cpp
    action_arm_disarm.cpp
    action_arm_force.cpp
    action_set_gps_global_origin.cpp
    action_set_mode_non_custom.cpp
    action_server_commands.cpp
    ardupilot_flight_mode.cpp
    calibration_ardupilot.cpp
    arm_authorizer_server.cpp
    command_ack_results.cpp
    command_in_progress.cpp
    events.cpp
    param_set_and_get.cpp
    param_get_all.cpp
    param_custom_set_and_get.cpp
    param_get_all.cpp
    param_change_notification.cpp
    mission_raw_upload.cpp
    mission_raw_upload_empty.cpp
    mission_raw_failed_upload_keeps_plan.cpp
    mission_raw_upload_cancel_server.cpp
    log_files_download.cpp
    telemetry_subscription.cpp
    telemetry_timestamp.cpp
    telemetry_rc_status.cpp
    telemetry_battery.cpp
    telemetry_health_ekf.cpp
    telemetry_health_request.cpp
    telemetry_odometry.cpp
    telemetry_server_publish.cpp
    geofence_download.cpp
    gimbal_control.cpp
    heartbeat_watchdog.cpp
    plugin_lifetime_churn.cpp
    mavsdk_outlived.cpp
    no_autopilot.cpp
    first_autopilot_async.cpp
    first_autopilot_late_component.cpp
    first_heartbeat.cpp
    tlog_recording.cpp
    tune_play.cpp
    follow_me.cpp
    callback_queue_overflow.cpp
    telemetry_home_position.cpp
    request_message_rapid.cpp
    fs_helpers.cpp
    port_helpers.cpp
    ftp_download_file.cpp
    ftp_download_file_burst.cpp
    ftp_download_file_burst_missing_ranges.cpp
    ftp_download_file_size_estimate.cpp
    ftp_remove_file.cpp
    ftp_upload_file.cpp
    ftp_cancel.cpp
    ftp_rename_file.cpp
    ftp_create_dir.cpp
    ftp_remove_dir.cpp
    ftp_compare_files.cpp
    ftp_list_dir.cpp
    ftp_unicode.cpp
    intercept.cpp
    mavlink_direct.cpp
    mavlink_direct_forwarding.cpp
    mavlink_direct_server.cpp
    mavlink_direct_command.cpp
    mavlink_seq.cpp
    mission_cancellation.cpp
    mission_upload_rtl.cpp
    mission_photo_distance.cpp
    mission_changed.cpp
    mission_raw_plan_changed.cpp
    mission_transfer_lossy.cpp
    modes.cpp
    connections.cpp
    raw_bytes.cpp
    remote_id.cpp
    shell_send.cpp
    stalled_link.cpp
    tcp_unresolvable_host.cpp
    sysid32.cpp
    signing.cpp
    timesync.cpp
    winch.cpp
    system_tests_runner.cpp
)

target_include_directories(system_tests_runner
    PRIVATE
    ${PROJECT_SOURCE_DIR}/mavsdk/core
)

find_package(GTest REQUIRED)

find_package(nlohmann_json REQUIRED)

find_package(fmt REQUIRED)

# For tests that talk UDP directly.
find_package(asio REQUIRED)

target_link_libraries(system_tests_runner
    PRIVATE
    mavsdk
    GTest::gtest
    GTest::gtest_main
    GTest::gmock
    nlohmann_json::nlohmann_json
    fmt::fmt
    asio::asio
)

# Some tests use the deprecated APIs that expose the MAVLink C types.
target_compile_definitions(system_tests_runner PRIVATE MAVSDK_ENABLE_MAVLINK_C_API)

set_target_properties(system_tests_runner
    PROPERTIES COMPILE_FLAGS ${warnings}
)

# Asio's io_context.hpp triggers a false-positive -Wnull-dereference with GCC,
# see src/mavsdk/core/CMakeLists.txt.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(system_tests_runner PRIVATE -Wno-null-dereference)
endif()

if(ENABLE_CPPTRACE)
    find_package(cpptrace REQUIRED)
    target_link_libraries(system_tests_runner
        PRIVATE
        cpptrace::cpptrace
    )
    target_compile_definitions(system_tests_runner
        PRIVATE
        -DENABLE_CPPTRACE
    )
endif()
