#ifndef MQTT_CLIENT_H
#define MQTT_CLIENT_H

#include "gateway_config.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*mqtt_connect_cb_t)(void);
typedef void (*mqtt_msg_cb_t)(const char *topic, const char *payload);

/* Starts the minimal MQTT 3.1.1 client background thread if cfg->mqtt.enabled.
 * Calls on_connect after every successful CONNACK, and on_msg on incoming PUBLISH.
 */
int mqtt_client_start(const gateway_config_t *cfg, mqtt_connect_cb_t on_connect, mqtt_msg_cb_t on_msg);
void mqtt_client_stop(void);
bool mqtt_client_is_connected(void);

/* QoS 0 publish (thread-safe). */
bool mqtt_client_publish(const char *topic, const char *payload, bool retain);

/* QoS 0 subscribe (thread-safe). */
bool mqtt_client_subscribe(const char *topic);

#ifdef __cplusplus
}
#endif

#endif /* MQTT_CLIENT_H */
