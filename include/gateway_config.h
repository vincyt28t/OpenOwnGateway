#ifndef GATEWAY_CONFIG_H
#define GATEWAY_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CFG_MAX_FLOORS     8
#define CFG_MAX_ROOMS      32
#define CFG_MAX_DEVICES    128
#define CFG_MAX_PARTITIONS 16
#define CFG_MAX_SENSORS    64

typedef struct {
    char id[48];
    char name[64];
    int number;
} ht_floor_t;

typedef struct {
    char id[48];
    char name[64];
    int floor_idx;
} ht_room_t;

typedef struct {
    char id[48];
    char name[64];
    char device[24];  /* light | automation | thermostat | energy | scene */
    char type[32];    /* Light ON/OFF | Light Dimmer | Shutter | ThermostatStandAlone | Energy Meter | Energy Central Unit | "" */
    char address[24]; /* SCS address (e.g. "01", "0013", "10", "52") or scene id */
    char own_cmd[64]; /* Optional explicit OWN command (e.g. "*15*01*11##" for HA scene triggers) */
    char ha_entity[96]; /* Optional Home Assistant entity (e.g. "climate.termostato_sala") */
    int floor_idx;    /* -1 for plant-level modules (scenes) */
    int room_idx;     /* -1 for plant-level modules (scenes) */

    /* Runtime state cache (protected by hometouch state mutex) */
    bool is_on;
    int level;           /* 0..100 for dimmers / shutters */
    char action[16];     /* "up" | "down" | "stop" */
    double temp_c;       /* measured temperature */
    double setpoint_c;   /* target setpoint */
    char mode[16];       /* "manual" | "auto" | "off" | "antifreeze" */
    char function[16];   /* "heating" | "cooling" */
    char active_function[16]; /* "heating" | "cooling" | "none" */
    char fan_speed[16];  /* "auto" | "low" | "medium" | "high" */
    double power_w;         /* WHO 18 dim 113 */
    double energy_total_wh; /* WHO 18 dim 51 */
    double energy_day_wh;   /* WHO 18 dim 53 */
    double energy_month_wh; /* WHO 18 dim 54 */

    /* Media player (mhs-player-Player) runtime state */
    char player_status[16];  /* "stop" | "play" | "pause" */
    bool player_mute;
    char player_source[24];  /* "spotify" | "webradio" | "library" | "mobile" | "deezer" | "napster" | "bluetooth" | "line-in" */
    char player_track[128];
    char player_artist[128];
    char player_album[128];
    char player_radio[128];
} ht_device_t;

typedef struct {
    char id[48];
    char name[64];
    char ha_entity[96];
    char alarm_entity[96];
    /* Runtime state */
    char status[24]; /* "disarmed" | "armed_away" | "armed_home" | "armed_night" | "arming" | "pending" | "triggered" */
    bool alarmed;
} ht_alarm_partition_t;

typedef struct {
    char id[48];
    char name[64];
    char ha_entity[96];
    char problem_entity[96];
    char battery_entity[96];
    char battery_level_entity[96];
    char bypass_entity[96];
    /* Runtime state */
    char status[24]; /* "ok" | "open" | "alarm" | "tamper" | "low_battery" | "bad_battery" */
    bool bypassed;
} ht_alarm_sensor_t;

typedef struct {
    bool enabled;
    char id[48];
    char name[64];
    char pin[128];
    char ha_entity[96];
    char power_entity[96];
    char battery_entity[96];
    char battery_level_entity[96];
    char gsm_entity[96];
    /* Runtime central unit state */
    bool armed;
    bool alarmed;
    bool fault_power;
    bool fault_battery;
    bool fault_gsm;

    ht_alarm_partition_t partitions[CFG_MAX_PARTITIONS];
    size_t partition_count;

    ht_alarm_sensor_t sensors[CFG_MAX_SENSORS];
    size_t sensor_count;
} ht_alarm_config_t;

typedef struct {
    char url[128];
    char token[512];
    char token_file[256];
    int poll_sec;
} ha_config_t;

typedef struct {
    bool enabled;
    uint16_t port;
    char installer_code[64];
    char device_id[32];
    char firmware_version[32];
    char plant_name[64];
    bool mdns;
    char tls_cert[256];
    char tls_key[256];
    char thermo_sys_id[48];

    ht_floor_t floors[CFG_MAX_FLOORS];
    size_t floor_count;

    ht_room_t rooms[CFG_MAX_ROOMS];
    size_t room_count;

    ht_device_t devices[CFG_MAX_DEVICES];
    size_t device_count;

    ht_alarm_config_t alarm;
    int max_clients;
} ht_config_t;

typedef struct {
    bool enabled;
    uint16_t port;
    char password[64];
} web_gui_config_t;

typedef struct {
    char config_path[260];
    char bind_ip[64];
    uint16_t port;
    char password[64];
    char password_file[256];
    char serial_device[256];
    bool dry_run;
    bool verbose;
    int max_clients;
    bool unknown_log;
    char unknown_log_path[260];
    bool ref_gateway_enabled;
    char ref_gateway_host[64];
    uint16_t ref_gateway_port;
    char ref_gateway_password[64];
    bool deep_log_enabled;
    char deep_log_path[260];
    char deep_log_ht_path[260];
    char deep_log_whos[128];
    char deep_log_exclude_whos[128];
    bool deep_log_include_btgw;
    bool deep_log_include_ht;
    web_gui_config_t web_gui;
    ha_config_t ha;
    ht_config_t ht;
} gateway_config_t;

void gateway_config_init_defaults(gateway_config_t *cfg);
bool gateway_config_load_yaml(gateway_config_t *cfg, const char *path, char *err_buf, size_t err_cap);
bool gateway_config_save_yaml(const gateway_config_t *cfg, const char *path, char *err_buf, size_t err_cap);
void gateway_config_finalize_ids(gateway_config_t *cfg);

#ifdef __cplusplus
}
#endif

#endif /* GATEWAY_CONFIG_H */
