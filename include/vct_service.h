#ifndef VCT_SERVICE_H
#define VCT_SERVICE_H

#include "gateway_config.h"
#include "own_protocol.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*vct_change_cb_t)(void);
typedef void (*vct_ha_rest_cb_t)(const char *entity_id, const char *state,
                                 const char *friendly_name, const char *detail,
                                 int src_addr, int dst_addr, int64_t ts_ms);

/* Initializes the Intercom service (opens SQLite DB if vct.enabled). */
void vct_service_init(const gateway_config_t *cfg);
void vct_service_shutdown(void);

void vct_service_set_change_cb(vct_change_cb_t cb);
void vct_service_set_ha_rest_cb(vct_ha_rest_cb_t cb);

/* Handles a parsed OpenWebNet WHO=6/8 event frame. */
void vct_service_on_own_event(const own_frame_t *parsed, const char *raw_own);

/* Publishes Home Assistant MQTT Discovery configs + current unit states.
 * Safe to call whenever the MQTT client (re)connects.
 */
void vct_service_publish_mqtt_discovery(void);

/* Handles an incoming MQTT command (e.g. open_lock button press). */
void vct_service_on_mqtt_message(const char *topic, const char *payload);

/* Builds JSON state + paginated/filtered historical events from SQLite. */
char *vct_service_get_state_json(int limit, int offset, const char *type_filter,
                                 int unit_filter, int64_t from_ms, int64_t to_ms);

/* Clears stored Intercom events. */
bool vct_service_clear_log(void);

/* Builds the OWN lock pulse pair for a unit configured with has_lock: true. */
bool vct_service_get_lock_cmds(int addr12, char *press_out, size_t press_cap,
                               char *release_out, size_t rel_cap);

#ifdef __cplusplus
}
#endif

#endif /* VCT_SERVICE_H */
