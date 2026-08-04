#ifndef CMAVSDK_SYSTEM_H
#define CMAVSDK_SYSTEM_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "mavsdk_export.h"
#include "autopilot.h"
#include "vehicle.h"
#include "component_type.h"

#ifdef __cplusplus
extern "C" {
#endif

// ===== Opaque Handles =====
typedef struct mavsdk_system_s *mavsdk_system_t;
typedef void* mavsdk_is_connected_handle_t;
typedef void* mavsdk_component_discovered_handle_t;
typedef void* mavsdk_component_discovered_id_handle_t;
typedef void* mavsdk_timesync_status_handle_t;

/**
 * @brief Time synchronization state, see mavsdk_system_enable_timesync().
 *
 * Autopilot time = local time (system clock) + offset_ns.
 */
typedef struct {
    bool synced;
    int64_t offset_ns;
    int64_t rtt_ns;
} mavsdk_timesync_status_t;

// ===== Destruction =====
/**
 * @brief Release a system handle.
 *
 * Handles are returned by mavsdk_first_autopilot() and mavsdk_get_systems();
 * each one owns a reference to the underlying system and must be released.
 * Releasing a handle does not disconnect the system, and handles obtained
 * separately for the same system are independent of one another.
 *
 * @param system The system handle. Can be NULL (no-op).
 */
CMAVSDK_EXPORT void mavsdk_system_destroy(mavsdk_system_t system);

// ===== Basic System Queries =====
CMAVSDK_EXPORT bool mavsdk_system_has_autopilot(mavsdk_system_t system);
CMAVSDK_EXPORT bool mavsdk_system_is_standalone(mavsdk_system_t system);
CMAVSDK_EXPORT bool mavsdk_system_has_camera(mavsdk_system_t system, int camera_id);
CMAVSDK_EXPORT bool mavsdk_system_has_gimbal(mavsdk_system_t system);
CMAVSDK_EXPORT bool mavsdk_system_is_connected(mavsdk_system_t system);
CMAVSDK_EXPORT uint32_t mavsdk_system_get_system_id(mavsdk_system_t system);

/**
 * @brief Get all component IDs.
 * @param system The system handle.
 * @param count Output: number of component IDs.
 * @return Pointer to array of component IDs (uint8_t). Must be freed with mavsdk_system_free_component_ids().
 */
CMAVSDK_EXPORT uint8_t* mavsdk_system_component_ids(mavsdk_system_t system, size_t* count);
CMAVSDK_EXPORT void mavsdk_system_free_component_ids(uint8_t* ids);

// ===== Subscriptions =====
typedef void (*mavsdk_is_connected_callback_t)(bool is_connected, void* user_data);
CMAVSDK_EXPORT mavsdk_is_connected_handle_t mavsdk_system_subscribe_is_connected(
    mavsdk_system_t system,
    mavsdk_is_connected_callback_t callback,
    void* user_data
);
CMAVSDK_EXPORT void mavsdk_system_unsubscribe_is_connected(
    mavsdk_system_t system,
    mavsdk_is_connected_handle_t handle
);

typedef void (*mavsdk_component_discovered_callback_t)(mavsdk_component_type_t component_type, void* user_data);
CMAVSDK_EXPORT mavsdk_component_discovered_handle_t mavsdk_system_subscribe_component_discovered(
    mavsdk_system_t system,
    mavsdk_component_discovered_callback_t callback,
    void* user_data
);
CMAVSDK_EXPORT void mavsdk_system_unsubscribe_component_discovered(
    mavsdk_system_t system,
    mavsdk_component_discovered_handle_t handle
);

typedef void (*mavsdk_component_discovered_id_callback_t)(mavsdk_component_type_t component_type, uint8_t component_id, void* user_data);
CMAVSDK_EXPORT mavsdk_component_discovered_id_handle_t mavsdk_system_subscribe_component_discovered_id(
    mavsdk_system_t system,
    mavsdk_component_discovered_id_callback_t callback,
    void* user_data
);
CMAVSDK_EXPORT void mavsdk_system_unsubscribe_component_discovered_id(
    mavsdk_system_t system,
    mavsdk_component_discovered_id_handle_t handle
);

// ===== Other System Functions =====
CMAVSDK_EXPORT void mavsdk_system_enable_timesync(mavsdk_system_t system);
CMAVSDK_EXPORT mavsdk_timesync_status_t mavsdk_system_timesync_status(mavsdk_system_t system);

typedef void (*mavsdk_timesync_status_callback_t)(mavsdk_timesync_status_t status, void* user_data);
CMAVSDK_EXPORT mavsdk_timesync_status_handle_t mavsdk_system_subscribe_timesync_status(
    mavsdk_system_t system,
    mavsdk_timesync_status_callback_t callback,
    void* user_data
);
CMAVSDK_EXPORT void mavsdk_system_unsubscribe_timesync_status(
    mavsdk_system_t system,
    mavsdk_timesync_status_handle_t handle
);
CMAVSDK_EXPORT mavsdk_autopilot_t mavsdk_system_autopilot_type(mavsdk_system_t system);
CMAVSDK_EXPORT mavsdk_vehicle_t mavsdk_system_vehicle_type(mavsdk_system_t system);

#ifdef __cplusplus
}
#endif

#endif // CMAVSDK_SYSTEM_H
