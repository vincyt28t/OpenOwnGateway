#include "gateway_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void safe_copy(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static uint64_t fnv1a64(const char *s, uint64_t seed) {
    uint64_t h = 14695981039346656037ULL ^ seed;
    while (s && *s) {
        h ^= (unsigned char)*s++;
        h *= 1099511628211ULL;
    }
    return h;
}

static void make_deterministic_uuid(const char *seed_str, char *out, size_t cap) {
    uint64_t h1 = fnv1a64(seed_str, 0x123456789abcdef0ULL);
    uint64_t h2 = fnv1a64(seed_str, 0xfedcba9876543210ULL);
    snprintf(out, cap, "%08x-%04x-4%03x-8%03x-%012llx",
             (unsigned)(h1 >> 32),
             (unsigned)((h1 >> 16) & 0xffffu),
             (unsigned)(h1 & 0x0fffu),
             (unsigned)((h2 >> 48) & 0x0fffu),
             (unsigned long long)(h2 & 0xffffffffffffULL));
}

void gateway_config_init_defaults(gateway_config_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->bind_ip[0] = '\0';
    safe_copy(cfg->bind_ip, sizeof(cfg->bind_ip), "127.0.0.1");
    cfg->port = 20000;
    cfg->max_clients = 16;
    cfg->unknown_log = false;
    cfg->ref_gateway_enabled = false;
    cfg->ref_gateway_port = 20000;
    cfg->deep_log_enabled = false;
    cfg->deep_log_include_btgw = false;
    cfg->deep_log_include_ht = false;
    cfg->web_gui.enabled = true;
    cfg->web_gui.port = 8088;
    cfg->ht.enabled = false;
    cfg->ht.port = 8080;
    cfg->ht.max_clients = 8;
    safe_copy(cfg->ht.device_id, sizeof(cfg->ht.device_id), "000139c1");
    safe_copy(cfg->ht.firmware_version, sizeof(cfg->ht.firmware_version), "3.87.13");
    safe_copy(cfg->ht.plant_name, sizeof(cfg->ht.plant_name), "Home");
    cfg->ht.mdns = true;
    cfg->ha.poll_sec = 2;
    cfg->mqtt.enabled = false;
    cfg->mqtt.port = 1883;
    safe_copy(cfg->mqtt.client_id, sizeof(cfg->mqtt.client_id), "openowngateway");
    safe_copy(cfg->mqtt.topic_prefix, sizeof(cfg->mqtt.topic_prefix), "openowngateway");
    safe_copy(cfg->mqtt.discovery_prefix, sizeof(cfg->mqtt.discovery_prefix), "homeassistant");
    safe_copy(cfg->ht.alarm.name, sizeof(cfg->ht.alarm.name), "Alarm");
    cfg->vct.enabled = false;
    cfg->vct.max_events = 200;
    cfg->vct.retention_days = 5475; /* 15 years */
}

static void strip_comment_and_trim(char *line) {
    bool in_single = false;
    bool in_double = false;
    for (char *p = line; *p; ++p) {
        if (*p == '\'' && !in_double) {
            in_single = !in_single;
        } else if (*p == '"' && !in_single) {
            in_double = !in_double;
        } else if (*p == '#' && !in_single && !in_double) {
            if (p == line || isspace((unsigned char)p[-1])) {
                *p = '\0';
                break;
            }
        }
    }
    size_t len = strlen(line);
    while (len > 0 && isspace((unsigned char)line[len - 1])) {
        line[--len] = '\0';
    }
}

static void unquote_inplace(char *s) {
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)*s)) {
        memmove(s, s + 1, len--);
    }
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    if (len >= 2 && ((s[0] == '"' && s[len - 1] == '"') || (s[0] == '\'' && s[len - 1] == '\''))) {
        memmove(s, s + 1, len - 2);
        s[len - 2] = '\0';
    }
}

static bool parse_bool_val(const char *s, bool *out) {
    if (strcmp(s, "true") == 0 || strcmp(s, "True") == 0 || strcmp(s, "yes") == 0 || strcmp(s, "1") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(s, "false") == 0 || strcmp(s, "False") == 0 || strcmp(s, "no") == 0 || strcmp(s, "0") == 0) {
        *out = false;
        return true;
    }
    return false;
}

static bool split_kv(char *s, char **key_out, char **val_out) {
    char *colon = strchr(s, ':');
    if (!colon) return false;
    *colon = '\0';
    char *k = s;
    char *v = colon + 1;
    unquote_inplace(k);
    unquote_inplace(v);
    *key_out = k;
    *val_out = v;
    return k[0] != '\0';
}

typedef enum {
    SEC_ROOT = 0,
    SEC_GATEWAY,
    SEC_WEB_GUI,
    SEC_HOMEASSISTANT,
    SEC_HOMETOUCH,
    SEC_HT_FLOORS,
    SEC_HT_ROOMS,
    SEC_HT_DEVICES,
    SEC_HT_SCENES,
    SEC_HT_ALARM,
    SEC_HT_ALARM_CU,
    SEC_HT_ALARM_PARTS,
    SEC_HT_ALARM_SENSORS,
    SEC_VCT,
    SEC_VCT_UNITS,
    SEC_MQTT
} yaml_section_t;

static void init_device_defaults(ht_device_t *d, int floor_idx, int room_idx) {
    memset(d, 0, sizeof(*d));
    d->floor_idx = floor_idx;
    d->room_idx = room_idx;
    safe_copy(d->action, sizeof(d->action), "stop");
    d->temp_c = 20.0;
    d->setpoint_c = 20.0;
    safe_copy(d->mode, sizeof(d->mode), "manual");
    safe_copy(d->function, sizeof(d->function), "heating");
    safe_copy(d->active_function, sizeof(d->active_function), "none");
    safe_copy(d->fan_speed, sizeof(d->fan_speed), "auto");
}

static bool apply_device_kv(ht_device_t *d, const char *k, const char *v) {
    if (strcmp(k, "id") == 0) safe_copy(d->id, sizeof(d->id), v);
    else if (strcmp(k, "name") == 0) safe_copy(d->name, sizeof(d->name), v);
    else if (strcmp(k, "device") == 0) safe_copy(d->device, sizeof(d->device), v);
    else if (strcmp(k, "type") == 0) safe_copy(d->type, sizeof(d->type), v);
    else if (strcmp(k, "address") == 0) safe_copy(d->address, sizeof(d->address), v);
    else if (strcmp(k, "own_cmd") == 0) safe_copy(d->own_cmd, sizeof(d->own_cmd), v);
    else if (strcmp(k, "ha_entity") == 0) safe_copy(d->ha_entity, sizeof(d->ha_entity), v);
    else return false;
    return true;
}

bool gateway_config_load_yaml(gateway_config_t *cfg, const char *path, char *err_buf, size_t err_cap) {
    if (!cfg || !path) return false;
    safe_copy(cfg->config_path, sizeof(cfg->config_path), path);
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        if (err_buf) snprintf(err_buf, err_cap, "Cannot open config file: %s", path);
        return false;
    }

    yaml_section_t sec = SEC_ROOT;
    int floor_indent = -1;
    int room_indent = -1;
    int dev_indent = -1;
    int scene_indent = -1;
    int alarm_indent = -1;
    int alarm_sub_indent = -1;
    int vct_units_indent = -1;

    char line[512];
    int lineno = 0;
    while (fgets(line, sizeof(line), fp)) {
        lineno++;
        strip_comment_and_trim(line);
        int indent = 0;
        while (line[indent] == ' ') indent++;
        char *p = line + indent;
        if (*p == '\0') continue;

        bool is_item = false;
        if (p[0] == '-' && (p[1] == ' ' || p[1] == '\0')) {
            is_item = true;
            p++;
            while (*p == ' ') p++;
        }

        if (indent == 0 && !is_item) {
            char *k, *v;
            if (split_kv(p, &k, &v)) {
                if (strcmp(k, "gateway") == 0 && v[0] == '\0') {
                    sec = SEC_GATEWAY;
                    continue;
                }
                if (strcmp(k, "web_gui") == 0 && v[0] == '\0') {
                    sec = SEC_WEB_GUI;
                    continue;
                }
                if (strcmp(k, "homeassistant") == 0 && v[0] == '\0') {
                    sec = SEC_HOMEASSISTANT;
                    continue;
                }
                if (strcmp(k, "hometouch") == 0 && v[0] == '\0') {
                    sec = SEC_HOMETOUCH;
                    continue;
                }
                if (strcmp(k, "vct") == 0 && v[0] == '\0') {
                    sec = SEC_VCT;
                    continue;
                }
                if (strcmp(k, "mqtt") == 0 && v[0] == '\0') {
                    sec = SEC_MQTT;
                    continue;
                }
            }
        }

        if (sec == SEC_GATEWAY) {
            char *k, *v;
            if (!split_kv(p, &k, &v)) {
                if (err_buf) snprintf(err_buf, err_cap, "YAML syntax error at line %d", lineno);
                fclose(fp);
                return false;
            }
            if (strcmp(k, "bind") == 0) safe_copy(cfg->bind_ip, sizeof(cfg->bind_ip), v);
            else if (strcmp(k, "port") == 0) cfg->port = (uint16_t)strtol(v, NULL, 10);
            else if (strcmp(k, "password") == 0) safe_copy(cfg->password, sizeof(cfg->password), v);
            else if (strcmp(k, "password_file") == 0) safe_copy(cfg->password_file, sizeof(cfg->password_file), v);
            else if (strcmp(k, "serial_device") == 0) safe_copy(cfg->serial_device, sizeof(cfg->serial_device), v);
            else if (strcmp(k, "dry_run") == 0) parse_bool_val(v, &cfg->dry_run);
            else if (strcmp(k, "verbose") == 0) parse_bool_val(v, &cfg->verbose);
            else if (strcmp(k, "max_clients") == 0) cfg->max_clients = (int)strtol(v, NULL, 10);
            else if (strcmp(k, "unknown_log") == 0) parse_bool_val(v, &cfg->unknown_log);
            else if (strcmp(k, "unknown_log_path") == 0) safe_copy(cfg->unknown_log_path, sizeof(cfg->unknown_log_path), v);
            else if (strcmp(k, "ref_gateway_enabled") == 0) parse_bool_val(v, &cfg->ref_gateway_enabled);
            else if (strcmp(k, "ref_gateway_host") == 0) safe_copy(cfg->ref_gateway_host, sizeof(cfg->ref_gateway_host), v);
            else if (strcmp(k, "ref_gateway_port") == 0) cfg->ref_gateway_port = (uint16_t)strtol(v, NULL, 10);
            else if (strcmp(k, "ref_gateway_password") == 0) safe_copy(cfg->ref_gateway_password, sizeof(cfg->ref_gateway_password), v);
            else if (strcmp(k, "deep_log_enabled") == 0) parse_bool_val(v, &cfg->deep_log_enabled);
            else if (strcmp(k, "deep_log_path") == 0) safe_copy(cfg->deep_log_path, sizeof(cfg->deep_log_path), v);
            else if (strcmp(k, "deep_log_ht_path") == 0) safe_copy(cfg->deep_log_ht_path, sizeof(cfg->deep_log_ht_path), v);
            else if (strcmp(k, "deep_log_whos") == 0) safe_copy(cfg->deep_log_whos, sizeof(cfg->deep_log_whos), v);
            else if (strcmp(k, "deep_log_exclude_whos") == 0) safe_copy(cfg->deep_log_exclude_whos, sizeof(cfg->deep_log_exclude_whos), v);
            else if (strcmp(k, "deep_log_include_btgw") == 0) parse_bool_val(v, &cfg->deep_log_include_btgw);
            else if (strcmp(k, "deep_log_include_ht") == 0) parse_bool_val(v, &cfg->deep_log_include_ht);
            continue;
        }

        if (sec == SEC_WEB_GUI) {
            char *k, *v;
            if (!split_kv(p, &k, &v)) {
                if (err_buf) snprintf(err_buf, err_cap, "YAML syntax error at line %d", lineno);
                fclose(fp);
                return false;
            }
            if (strcmp(k, "enabled") == 0) parse_bool_val(v, &cfg->web_gui.enabled);
            else if (strcmp(k, "port") == 0) cfg->web_gui.port = (uint16_t)strtol(v, NULL, 10);
            else if (strcmp(k, "password") == 0) safe_copy(cfg->web_gui.password, sizeof(cfg->web_gui.password), v);
            continue;
        }

        if (sec == SEC_HOMEASSISTANT) {
            char *k, *v;
            if (!split_kv(p, &k, &v)) {
                if (err_buf) snprintf(err_buf, err_cap, "YAML syntax error at line %d", lineno);
                fclose(fp);
                return false;
            }
            if (strcmp(k, "url") == 0) safe_copy(cfg->ha.url, sizeof(cfg->ha.url), v);
            else if (strcmp(k, "token") == 0) safe_copy(cfg->ha.token, sizeof(cfg->ha.token), v);
            else if (strcmp(k, "token_file") == 0) safe_copy(cfg->ha.token_file, sizeof(cfg->ha.token_file), v);
            else if (strcmp(k, "poll_sec") == 0) cfg->ha.poll_sec = (int)strtol(v, NULL, 10);
            continue;
        }

        if (sec == SEC_MQTT) {
            char *k, *v;
            if (!split_kv(p, &k, &v)) {
                if (err_buf) snprintf(err_buf, err_cap, "YAML syntax error at line %d", lineno);
                fclose(fp);
                return false;
            }
            if (strcmp(k, "enabled") == 0) parse_bool_val(v, &cfg->mqtt.enabled);
            else if (strcmp(k, "host") == 0) safe_copy(cfg->mqtt.host, sizeof(cfg->mqtt.host), v);
            else if (strcmp(k, "port") == 0) cfg->mqtt.port = (uint16_t)strtol(v, NULL, 10);
            else if (strcmp(k, "username") == 0) safe_copy(cfg->mqtt.username, sizeof(cfg->mqtt.username), v);
            else if (strcmp(k, "password") == 0) safe_copy(cfg->mqtt.password, sizeof(cfg->mqtt.password), v);
            else if (strcmp(k, "client_id") == 0) safe_copy(cfg->mqtt.client_id, sizeof(cfg->mqtt.client_id), v);
            else if (strcmp(k, "topic_prefix") == 0) safe_copy(cfg->mqtt.topic_prefix, sizeof(cfg->mqtt.topic_prefix), v);
            else if (strcmp(k, "discovery_prefix") == 0) safe_copy(cfg->mqtt.discovery_prefix, sizeof(cfg->mqtt.discovery_prefix), v);
            continue;
        }

        if (sec == SEC_VCT || sec == SEC_VCT_UNITS) {
            if (sec == SEC_VCT_UNITS && (is_item ? (indent < vct_units_indent) : (indent <= vct_units_indent))) {
                sec = SEC_VCT;
            }
            if (is_item && sec == SEC_VCT_UNITS) {
                if (cfg->vct.unit_count >= CFG_MAX_VCT_UNITS) {
                    if (err_buf) snprintf(err_buf, err_cap, "Too many vct units (max %d)", CFG_MAX_VCT_UNITS);
                    fclose(fp);
                    return false;
                }
                vct_unit_config_t *u = &cfg->vct.units[cfg->vct.unit_count++];
                memset(u, 0, sizeof(*u));
                u->address = -1;
                safe_copy(u->kind, sizeof(u->kind), "pi");
                if (*p == '\0') continue;
            }
            char *k, *v;
            if (!split_kv(p, &k, &v)) {
                if (err_buf) snprintf(err_buf, err_cap, "YAML syntax error at line %d", lineno);
                fclose(fp);
                return false;
            }
            if (sec == SEC_VCT) {
                if (strcmp(k, "units") == 0 && v[0] == '\0') {
                    sec = SEC_VCT_UNITS;
                    vct_units_indent = indent;
                } else if (strcmp(k, "enabled") == 0) {
                    parse_bool_val(v, &cfg->vct.enabled);
                } else if (strcmp(k, "max_events") == 0) {
                    int mv = (int)strtol(v, NULL, 10);
                    if (mv < 16) mv = 16;
                    if (mv > 1000) mv = 1000;
                    cfg->vct.max_events = mv;
                } else if (strcmp(k, "retention_days") == 0) {
                    int rd = (int)strtol(v, NULL, 10);
                    if (rd < 0) rd = 0;
                    cfg->vct.retention_days = rd;
                } else if (strcmp(k, "db_path") == 0) {
                    safe_copy(cfg->vct.db_path, sizeof(cfg->vct.db_path), v);
                } else if (strcmp(k, "ha_last_event_entity") == 0) {
                    safe_copy(cfg->vct.ha_last_event_entity, sizeof(cfg->vct.ha_last_event_entity), v);
                }
            } else if (cfg->vct.unit_count > 0) {
                vct_unit_config_t *u = &cfg->vct.units[cfg->vct.unit_count - 1];
                if (strcmp(k, "address") == 0) {
                    u->address = (int)strtol(v, NULL, 10);
                    if (u->address >= 4000 && strcmp(u->kind, "pi") == 0) {
                        safe_copy(u->kind, sizeof(u->kind), "pe");
                    }
                } else if (strcmp(k, "name") == 0) safe_copy(u->name, sizeof(u->name), v);
                else if (strcmp(k, "kind") == 0) safe_copy(u->kind, sizeof(u->kind), v);
                else if (strcmp(k, "cmd_mode") == 0) safe_copy(u->cmd_mode, sizeof(u->cmd_mode), v);
                else if (strcmp(k, "has_lock") == 0) parse_bool_val(v, &u->has_lock);
                else if (strcmp(k, "ha_entity") == 0) safe_copy(u->ha_entity, sizeof(u->ha_entity), v);
                else if (strcmp(k, "ha_lock_entity") == 0) safe_copy(u->ha_lock_entity, sizeof(u->ha_lock_entity), v);
            }
            continue;
        }

        /* Handle hometouch hierarchy by indentation */
        if (sec >= SEC_HOMETOUCH) {
            if (sec >= SEC_HT_ALARM_CU && (is_item ? (indent < alarm_sub_indent) : (indent <= alarm_sub_indent))) {
                sec = (alarm_indent >= 0 && indent > alarm_indent) ? SEC_HT_ALARM : SEC_HOMETOUCH;
            }
            if (sec == SEC_HT_ALARM && (is_item ? (indent < alarm_indent) : (indent <= alarm_indent))) {
                sec = SEC_HOMETOUCH;
            }
            if (sec == SEC_HT_DEVICES && (is_item ? (indent < dev_indent) : (indent <= dev_indent))) {
                sec = (room_indent >= 0 && indent > room_indent) ? SEC_HT_ROOMS : SEC_HOMETOUCH;
            }
            if (sec == SEC_HT_ROOMS && (is_item ? (indent < room_indent) : (indent <= room_indent))) {
                sec = (floor_indent >= 0 && indent > floor_indent) ? SEC_HT_FLOORS : SEC_HOMETOUCH;
            }
            if ((sec == SEC_HT_FLOORS || sec == SEC_HT_SCENES) && (is_item ? (indent < floor_indent) : (indent <= floor_indent))) {
                sec = SEC_HOMETOUCH;
            }

            if (is_item) {
                if (sec == SEC_HT_FLOORS) {
                    if (cfg->ht.floor_count >= CFG_MAX_FLOORS) {
                        if (err_buf) snprintf(err_buf, err_cap, "Too many floors (max %d)", CFG_MAX_FLOORS);
                        fclose(fp);
                        return false;
                    }
                    ht_floor_t *fl = &cfg->ht.floors[cfg->ht.floor_count++];
                    memset(fl, 0, sizeof(*fl));
                    fl->number = (int)(cfg->ht.floor_count - 1);
                } else if (sec == SEC_HT_ROOMS) {
                    if (cfg->ht.room_count >= CFG_MAX_ROOMS || cfg->ht.floor_count == 0) {
                        if (err_buf) snprintf(err_buf, err_cap, "Invalid room at line %d", lineno);
                        fclose(fp);
                        return false;
                    }
                    ht_room_t *rm = &cfg->ht.rooms[cfg->ht.room_count++];
                    memset(rm, 0, sizeof(*rm));
                    rm->floor_idx = (int)(cfg->ht.floor_count - 1);
                } else if (sec == SEC_HT_DEVICES) {
                    if (cfg->ht.device_count >= CFG_MAX_DEVICES || cfg->ht.room_count == 0) {
                        if (err_buf) snprintf(err_buf, err_cap, "Invalid device at line %d", lineno);
                        fclose(fp);
                        return false;
                    }
                    ht_device_t *d = &cfg->ht.devices[cfg->ht.device_count++];
                    init_device_defaults(d, (int)(cfg->ht.floor_count - 1), (int)(cfg->ht.room_count - 1));
                } else if (sec == SEC_HT_SCENES) {
                    if (cfg->ht.device_count >= CFG_MAX_DEVICES) {
                        if (err_buf) snprintf(err_buf, err_cap, "Too many devices/scenes (max %d)", CFG_MAX_DEVICES);
                        fclose(fp);
                        return false;
                    }
                    ht_device_t *d = &cfg->ht.devices[cfg->ht.device_count++];
                    init_device_defaults(d, -1, -1);
                    safe_copy(d->device, sizeof(d->device), "scene");
                } else if (sec == SEC_HT_ALARM_PARTS) {
                    if (cfg->ht.alarm.partition_count >= CFG_MAX_PARTITIONS) {
                        if (err_buf) snprintf(err_buf, err_cap, "Too many partitions (max %d)", CFG_MAX_PARTITIONS);
                        fclose(fp);
                        return false;
                    }
                    ht_alarm_partition_t *pt = &cfg->ht.alarm.partitions[cfg->ht.alarm.partition_count++];
                    memset(pt, 0, sizeof(*pt));
                    safe_copy(pt->status, sizeof(pt->status), "disarmed");
                } else if (sec == SEC_HT_ALARM_SENSORS) {
                    if (cfg->ht.alarm.sensor_count >= CFG_MAX_SENSORS) {
                        if (err_buf) snprintf(err_buf, err_cap, "Too many sensors (max %d)", CFG_MAX_SENSORS);
                        fclose(fp);
                        return false;
                    }
                    ht_alarm_sensor_t *sn = &cfg->ht.alarm.sensors[cfg->ht.alarm.sensor_count++];
                    memset(sn, 0, sizeof(*sn));
                    safe_copy(sn->status, sizeof(sn->status), "normal");
                }
            }

            if (*p == '\0') continue;
            char *k, *v;
            if (!split_kv(p, &k, &v)) {
                if (err_buf) snprintf(err_buf, err_cap, "YAML syntax error at line %d", lineno);
                fclose(fp);
                return false;
            }

            if (v[0] == '\0') {
                if (strcmp(k, "floors") == 0) { sec = SEC_HT_FLOORS; floor_indent = indent; continue; }
                if (strcmp(k, "rooms") == 0) { sec = SEC_HT_ROOMS; room_indent = indent; continue; }
                if (strcmp(k, "devices") == 0) { sec = SEC_HT_DEVICES; dev_indent = indent; continue; }
                if (strcmp(k, "scenes") == 0) { sec = SEC_HT_SCENES; scene_indent = indent; floor_indent = indent; continue; }
                if (strcmp(k, "alarm") == 0) { sec = SEC_HT_ALARM; alarm_indent = indent; cfg->ht.alarm.enabled = true; continue; }
                if (sec >= SEC_HT_ALARM && strcmp(k, "central_unit") == 0) { sec = SEC_HT_ALARM_CU; alarm_sub_indent = indent; continue; }
                if (sec >= SEC_HT_ALARM && strcmp(k, "partitions") == 0) { sec = SEC_HT_ALARM_PARTS; alarm_sub_indent = indent; continue; }
                if (sec >= SEC_HT_ALARM && strcmp(k, "sensors") == 0) { sec = SEC_HT_ALARM_SENSORS; alarm_sub_indent = indent; continue; }
            }

            if (sec == SEC_HOMETOUCH) {
                if (strcmp(k, "enabled") == 0) parse_bool_val(v, &cfg->ht.enabled);
                else if (strcmp(k, "port") == 0) cfg->ht.port = (uint16_t)strtol(v, NULL, 10);
                else if (strcmp(k, "installer_code") == 0) safe_copy(cfg->ht.installer_code, sizeof(cfg->ht.installer_code), v);
                else if (strcmp(k, "device_id") == 0) safe_copy(cfg->ht.device_id, sizeof(cfg->ht.device_id), v);
                else if (strcmp(k, "firmware_version") == 0) safe_copy(cfg->ht.firmware_version, sizeof(cfg->ht.firmware_version), v);
                else if (strcmp(k, "plant_name") == 0) safe_copy(cfg->ht.plant_name, sizeof(cfg->ht.plant_name), v);
                else if (strcmp(k, "mdns") == 0) parse_bool_val(v, &cfg->ht.mdns);
                else if (strcmp(k, "max_clients") == 0) cfg->ht.max_clients = (int)strtol(v, NULL, 10);
                else if (strcmp(k, "tls_cert") == 0) safe_copy(cfg->ht.tls_cert, sizeof(cfg->ht.tls_cert), v);
                else if (strcmp(k, "tls_key") == 0) safe_copy(cfg->ht.tls_key, sizeof(cfg->ht.tls_key), v);
            } else if (sec == SEC_HT_FLOORS && cfg->ht.floor_count > 0) {
                ht_floor_t *fl = &cfg->ht.floors[cfg->ht.floor_count - 1];
                if (strcmp(k, "id") == 0) safe_copy(fl->id, sizeof(fl->id), v);
                else if (strcmp(k, "name") == 0) safe_copy(fl->name, sizeof(fl->name), v);
                else if (strcmp(k, "number") == 0) fl->number = (int)strtol(v, NULL, 10);
            } else if (sec == SEC_HT_ROOMS && cfg->ht.room_count > 0) {
                ht_room_t *rm = &cfg->ht.rooms[cfg->ht.room_count - 1];
                if (strcmp(k, "id") == 0) safe_copy(rm->id, sizeof(rm->id), v);
                else if (strcmp(k, "name") == 0) safe_copy(rm->name, sizeof(rm->name), v);
            } else if ((sec == SEC_HT_DEVICES || sec == SEC_HT_SCENES) && cfg->ht.device_count > 0) {
                ht_device_t *d = &cfg->ht.devices[cfg->ht.device_count - 1];
                if (sec == SEC_HT_SCENES && strcmp(k, "id") == 0) {
                    safe_copy(d->id, sizeof(d->id), v);
                    if (d->address[0] == '\0') safe_copy(d->address, sizeof(d->address), v);
                } else {
                    apply_device_kv(d, k, v);
                }
            } else if (sec == SEC_HT_ALARM) {
                if (strcmp(k, "enabled") == 0) parse_bool_val(v, &cfg->ht.alarm.enabled);
                else if (strcmp(k, "pin") == 0) safe_copy(cfg->ht.alarm.pin, sizeof(cfg->ht.alarm.pin), v);
            } else if (sec == SEC_HT_ALARM_CU) {
                if (strcmp(k, "id") == 0) safe_copy(cfg->ht.alarm.id, sizeof(cfg->ht.alarm.id), v);
                else if (strcmp(k, "name") == 0) safe_copy(cfg->ht.alarm.name, sizeof(cfg->ht.alarm.name), v);
                else if (strcmp(k, "ha_entity") == 0) safe_copy(cfg->ht.alarm.ha_entity, sizeof(cfg->ht.alarm.ha_entity), v);
                else if (strcmp(k, "power_entity") == 0) safe_copy(cfg->ht.alarm.power_entity, sizeof(cfg->ht.alarm.power_entity), v);
                else if (strcmp(k, "battery_entity") == 0) safe_copy(cfg->ht.alarm.battery_entity, sizeof(cfg->ht.alarm.battery_entity), v);
                else if (strcmp(k, "battery_level_entity") == 0) safe_copy(cfg->ht.alarm.battery_level_entity, sizeof(cfg->ht.alarm.battery_level_entity), v);
                else if (strcmp(k, "gsm_entity") == 0) safe_copy(cfg->ht.alarm.gsm_entity, sizeof(cfg->ht.alarm.gsm_entity), v);
            } else if (sec == SEC_HT_ALARM_PARTS && cfg->ht.alarm.partition_count > 0) {
                ht_alarm_partition_t *pt = &cfg->ht.alarm.partitions[cfg->ht.alarm.partition_count - 1];
                if (strcmp(k, "id") == 0) safe_copy(pt->id, sizeof(pt->id), v);
                else if (strcmp(k, "name") == 0) safe_copy(pt->name, sizeof(pt->name), v);
                else if (strcmp(k, "ha_entity") == 0) safe_copy(pt->ha_entity, sizeof(pt->ha_entity), v);
                else if (strcmp(k, "alarm_entity") == 0) safe_copy(pt->alarm_entity, sizeof(pt->alarm_entity), v);
            } else if (sec == SEC_HT_ALARM_SENSORS && cfg->ht.alarm.sensor_count > 0) {
                ht_alarm_sensor_t *sn = &cfg->ht.alarm.sensors[cfg->ht.alarm.sensor_count - 1];
                if (strcmp(k, "id") == 0) safe_copy(sn->id, sizeof(sn->id), v);
                else if (strcmp(k, "name") == 0) safe_copy(sn->name, sizeof(sn->name), v);
                else if (strcmp(k, "ha_entity") == 0) safe_copy(sn->ha_entity, sizeof(sn->ha_entity), v);
                else if (strcmp(k, "problem_entity") == 0) safe_copy(sn->problem_entity, sizeof(sn->problem_entity), v);
                else if (strcmp(k, "battery_entity") == 0) safe_copy(sn->battery_entity, sizeof(sn->battery_entity), v);
                else if (strcmp(k, "battery_level_entity") == 0) safe_copy(sn->battery_level_entity, sizeof(sn->battery_level_entity), v);
                else if (strcmp(k, "bypass_entity") == 0) safe_copy(sn->bypass_entity, sizeof(sn->bypass_entity), v);
            }
            (void)scene_indent;
        }
    }

    fclose(fp);
    if (cfg->ha.token[0] == '\0' && cfg->ha.token_file[0] != '\0') {
        FILE *tf = fopen(cfg->ha.token_file, "rb");
        if (tf) {
            size_t rn = fread(cfg->ha.token, 1, sizeof(cfg->ha.token) - 1, tf);
            cfg->ha.token[rn] = '\0';
            while (rn > 0 && (cfg->ha.token[rn - 1] == '\n' || cfg->ha.token[rn - 1] == '\r' || cfg->ha.token[rn - 1] == ' ')) {
                cfg->ha.token[--rn] = '\0';
            }
            fclose(tf);
        }
    }
    gateway_config_finalize_ids(cfg);
    return true;
}

void gateway_config_finalize_ids(gateway_config_t *cfg) {
    if (!cfg) return;
    if (cfg->ht.thermo_sys_id[0] == '\0') {
        char seed[96];
        snprintf(seed, sizeof(seed), "%s:thermoStandAloneSystem", cfg->ht.device_id);
        make_deterministic_uuid(seed, cfg->ht.thermo_sys_id, sizeof(cfg->ht.thermo_sys_id));
    }
    for (size_t i = 0; i < cfg->ht.floor_count; ++i) {
        if (cfg->ht.floors[i].id[0] == '\0') {
            char seed[128];
            snprintf(seed, sizeof(seed), "%s:floor:%zu:%s", cfg->ht.device_id, i, cfg->ht.floors[i].name);
            make_deterministic_uuid(seed, cfg->ht.floors[i].id, sizeof(cfg->ht.floors[i].id));
        }
    }
    for (size_t i = 0; i < cfg->ht.room_count; ++i) {
        if (cfg->ht.rooms[i].id[0] == '\0') {
            char seed[128];
            snprintf(seed, sizeof(seed), "%s:room:%d:%zu:%s",
                     cfg->ht.device_id, cfg->ht.rooms[i].floor_idx, i, cfg->ht.rooms[i].name);
            make_deterministic_uuid(seed, cfg->ht.rooms[i].id, sizeof(cfg->ht.rooms[i].id));
        }
    }
    for (size_t i = 0; i < cfg->ht.device_count; ++i) {
        ht_device_t *d = &cfg->ht.devices[i];
        if (strcmp(d->device, "scene") == 0) {
            if (d->id[0] == '\0' && d->address[0] != '\0') {
                safe_copy(d->id, sizeof(d->id), d->address);
            } else if (d->address[0] == '\0' && d->id[0] != '\0') {
                safe_copy(d->address, sizeof(d->address), d->id);
            }
            continue;
        }
        if (d->id[0] == '\0') {
            char seed[160];
            snprintf(seed, sizeof(seed), "%s:dev:%s:%s:%s:%s",
                     cfg->ht.device_id, d->device, d->type, d->address, d->name);
            make_deterministic_uuid(seed, d->id, sizeof(d->id));
        }
    }
    if (cfg->ht.alarm.enabled) {
        if (cfg->ht.alarm.id[0] == '\0') {
            char seed[96];
            snprintf(seed, sizeof(seed), "%s:alarm:centralUnit", cfg->ht.device_id);
            make_deterministic_uuid(seed, cfg->ht.alarm.id, sizeof(cfg->ht.alarm.id));
        }
        for (size_t i = 0; i < cfg->ht.alarm.partition_count; ++i) {
            ht_alarm_partition_t *pt = &cfg->ht.alarm.partitions[i];
            if (pt->id[0] == '\0') {
                char seed[160];
                snprintf(seed, sizeof(seed), "%s:alarm:part:%zu:%s", cfg->ht.device_id, i, pt->name);
                make_deterministic_uuid(seed, pt->id, sizeof(pt->id));
            }
        }
        for (size_t i = 0; i < cfg->ht.alarm.sensor_count; ++i) {
            ht_alarm_sensor_t *sn = &cfg->ht.alarm.sensors[i];
            if (sn->id[0] == '\0') {
                char seed[160];
                snprintf(seed, sizeof(seed), "%s:alarm:sens:%zu:%s", cfg->ht.device_id, i, sn->name);
                make_deterministic_uuid(seed, sn->id, sizeof(sn->id));
            }
        }
    }
}

static void yaml_write_quoted(FILE *fp, const char *s) {
    fputc('"', fp);
    if (s) {
        for (const char *p = s; *p; ++p) {
            if (*p == '"' || *p == '\\') fputc('\\', fp);
            if (*p == '\n' || *p == '\r') continue;
            fputc(*p, fp);
        }
    }
    fputc('"', fp);
}

bool gateway_config_save_yaml(const gateway_config_t *cfg, const char *path, char *err_buf, size_t err_cap) {
    if (!cfg || !path || !path[0]) {
        if (err_buf) snprintf(err_buf, err_cap, "Invalid config path");
        return false;
    }
    char tmp_path[300];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        if (err_buf) snprintf(err_buf, err_cap, "Cannot open %s for writing", tmp_path);
        return false;
    }

    fprintf(fp, "gateway:\n");
    fprintf(fp, "  bind: "); yaml_write_quoted(fp, cfg->bind_ip); fprintf(fp, "\n");
    fprintf(fp, "  port: %u\n", (unsigned)cfg->port);
    if (cfg->password[0]) {
        fprintf(fp, "  password: "); yaml_write_quoted(fp, cfg->password); fprintf(fp, "\n");
    }
    if (cfg->password_file[0]) {
        fprintf(fp, "  password_file: "); yaml_write_quoted(fp, cfg->password_file); fprintf(fp, "\n");
    }
    if (cfg->serial_device[0]) {
        fprintf(fp, "  serial_device: "); yaml_write_quoted(fp, cfg->serial_device); fprintf(fp, "\n");
    }
    fprintf(fp, "  dry_run: %s\n", cfg->dry_run ? "true" : "false");
    fprintf(fp, "  verbose: %s\n", cfg->verbose ? "true" : "false");
    fprintf(fp, "  max_clients: %d\n", cfg->max_clients > 0 ? cfg->max_clients : 16);
    fprintf(fp, "  unknown_log: %s\n", cfg->unknown_log ? "true" : "false");
    if (cfg->unknown_log_path[0]) {
        fprintf(fp, "  unknown_log_path: "); yaml_write_quoted(fp, cfg->unknown_log_path); fprintf(fp, "\n");
    }
    fprintf(fp, "  ref_gateway_enabled: %s\n", cfg->ref_gateway_enabled ? "true" : "false");
    if (cfg->ref_gateway_host[0]) {
        fprintf(fp, "  ref_gateway_host: "); yaml_write_quoted(fp, cfg->ref_gateway_host); fprintf(fp, "\n");
    }
    fprintf(fp, "  ref_gateway_port: %u\n", (unsigned)(cfg->ref_gateway_port > 0 ? cfg->ref_gateway_port : 20000));
    if (cfg->ref_gateway_password[0]) {
        fprintf(fp, "  ref_gateway_password: "); yaml_write_quoted(fp, cfg->ref_gateway_password); fprintf(fp, "\n");
    }
    fprintf(fp, "  deep_log_enabled: %s\n", cfg->deep_log_enabled ? "true" : "false");
    if (cfg->deep_log_path[0]) {
        fprintf(fp, "  deep_log_path: "); yaml_write_quoted(fp, cfg->deep_log_path); fprintf(fp, "\n");
    }
    if (cfg->deep_log_ht_path[0]) {
        fprintf(fp, "  deep_log_ht_path: "); yaml_write_quoted(fp, cfg->deep_log_ht_path); fprintf(fp, "\n");
    }
    if (cfg->deep_log_whos[0]) {
        fprintf(fp, "  deep_log_whos: "); yaml_write_quoted(fp, cfg->deep_log_whos); fprintf(fp, "\n");
    }
    if (cfg->deep_log_exclude_whos[0]) {
        fprintf(fp, "  deep_log_exclude_whos: "); yaml_write_quoted(fp, cfg->deep_log_exclude_whos); fprintf(fp, "\n");
    }
    fprintf(fp, "  deep_log_include_btgw: %s\n", cfg->deep_log_include_btgw ? "true" : "false");
    fprintf(fp, "  deep_log_include_ht: %s\n", cfg->deep_log_include_ht ? "true" : "false");
    fprintf(fp, "\n");

    fprintf(fp, "web_gui:\n");
    fprintf(fp, "  enabled: %s\n", cfg->web_gui.enabled ? "true" : "false");
    fprintf(fp, "  port: %u\n", (unsigned)cfg->web_gui.port);
    if (cfg->web_gui.password[0]) {
        fprintf(fp, "  password: "); yaml_write_quoted(fp, cfg->web_gui.password); fprintf(fp, "\n");
    }
    fprintf(fp, "\n");

    if (cfg->ha.url[0] || cfg->ha.token[0] || cfg->ha.token_file[0]) {
        fprintf(fp, "homeassistant:\n");
        if (cfg->ha.url[0]) {
            fprintf(fp, "  url: "); yaml_write_quoted(fp, cfg->ha.url); fprintf(fp, "\n");
        }
        if (cfg->ha.token[0]) {
            fprintf(fp, "  token: "); yaml_write_quoted(fp, cfg->ha.token); fprintf(fp, "\n");
        }
        if (cfg->ha.token_file[0]) {
            fprintf(fp, "  token_file: "); yaml_write_quoted(fp, cfg->ha.token_file); fprintf(fp, "\n");
        }
        fprintf(fp, "  poll_sec: %d\n\n", cfg->ha.poll_sec > 0 ? cfg->ha.poll_sec : 2);
    }

    if (cfg->mqtt.enabled || cfg->mqtt.host[0]) {
        fprintf(fp, "mqtt:\n");
        fprintf(fp, "  enabled: %s\n", cfg->mqtt.enabled ? "true" : "false");
        if (cfg->mqtt.host[0]) { fprintf(fp, "  host: "); yaml_write_quoted(fp, cfg->mqtt.host); fprintf(fp, "\n"); }
        fprintf(fp, "  port: %u\n", (unsigned)(cfg->mqtt.port ? cfg->mqtt.port : 1883));
        if (cfg->mqtt.username[0]) { fprintf(fp, "  username: "); yaml_write_quoted(fp, cfg->mqtt.username); fprintf(fp, "\n"); }
        if (cfg->mqtt.password[0]) { fprintf(fp, "  password: "); yaml_write_quoted(fp, cfg->mqtt.password); fprintf(fp, "\n"); }
        if (cfg->mqtt.client_id[0]) { fprintf(fp, "  client_id: "); yaml_write_quoted(fp, cfg->mqtt.client_id); fprintf(fp, "\n"); }
        if (cfg->mqtt.topic_prefix[0]) { fprintf(fp, "  topic_prefix: "); yaml_write_quoted(fp, cfg->mqtt.topic_prefix); fprintf(fp, "\n"); }
        if (cfg->mqtt.discovery_prefix[0]) { fprintf(fp, "  discovery_prefix: "); yaml_write_quoted(fp, cfg->mqtt.discovery_prefix); fprintf(fp, "\n"); }
        fprintf(fp, "\n");
    }

    if (cfg->vct.enabled || cfg->vct.unit_count > 0 || cfg->vct.ha_last_event_entity[0] || cfg->vct.db_path[0]) {
        fprintf(fp, "vct:\n");
        fprintf(fp, "  enabled: %s\n", cfg->vct.enabled ? "true" : "false");
        fprintf(fp, "  max_events: %d\n", (cfg->vct.max_events >= 16 && cfg->vct.max_events <= 1000) ? cfg->vct.max_events : 200);
        fprintf(fp, "  retention_days: %d\n", cfg->vct.retention_days >= 0 ? cfg->vct.retention_days : 5475);
        if (cfg->vct.db_path[0]) {
            fprintf(fp, "  db_path: "); yaml_write_quoted(fp, cfg->vct.db_path); fprintf(fp, "\n");
        }
        if (cfg->vct.ha_last_event_entity[0]) {
            fprintf(fp, "  ha_last_event_entity: "); yaml_write_quoted(fp, cfg->vct.ha_last_event_entity); fprintf(fp, "\n");
        }
        if (cfg->vct.unit_count > 0) {
            fprintf(fp, "  units:\n");
            for (size_t i = 0; i < cfg->vct.unit_count; ++i) {
                const vct_unit_config_t *u = &cfg->vct.units[i];
                fprintf(fp, "    - address: %d\n", u->address);
                if (u->name[0]) { fprintf(fp, "      name: "); yaml_write_quoted(fp, u->name); fprintf(fp, "\n"); }
                if (u->kind[0]) { fprintf(fp, "      kind: "); yaml_write_quoted(fp, u->kind); fprintf(fp, "\n"); }
                if (u->cmd_mode[0]) { fprintf(fp, "      cmd_mode: "); yaml_write_quoted(fp, u->cmd_mode); fprintf(fp, "\n"); }
                if (u->has_lock) fprintf(fp, "      has_lock: true\n");
                if (u->ha_entity[0]) { fprintf(fp, "      ha_entity: "); yaml_write_quoted(fp, u->ha_entity); fprintf(fp, "\n"); }
                if (u->ha_lock_entity[0]) { fprintf(fp, "      ha_lock_entity: "); yaml_write_quoted(fp, u->ha_lock_entity); fprintf(fp, "\n"); }
            }
        }
        fprintf(fp, "\n");
    }

    fprintf(fp, "hometouch:\n");
    fprintf(fp, "  enabled: %s\n", cfg->ht.enabled ? "true" : "false");
    fprintf(fp, "  port: %u\n", (unsigned)cfg->ht.port);
    if (cfg->ht.installer_code[0]) {
        fprintf(fp, "  installer_code: "); yaml_write_quoted(fp, cfg->ht.installer_code); fprintf(fp, "\n");
    }
    fprintf(fp, "  device_id: "); yaml_write_quoted(fp, cfg->ht.device_id); fprintf(fp, "\n");
    fprintf(fp, "  firmware_version: "); yaml_write_quoted(fp, cfg->ht.firmware_version); fprintf(fp, "\n");
    fprintf(fp, "  plant_name: "); yaml_write_quoted(fp, cfg->ht.plant_name); fprintf(fp, "\n");
    fprintf(fp, "  mdns: %s\n", cfg->ht.mdns ? "true" : "false");
    fprintf(fp, "  max_clients: %d\n", cfg->ht.max_clients > 0 ? cfg->ht.max_clients : 8);
    if (cfg->ht.thermo_sys_id[0]) {
        fprintf(fp, "  thermo_sys_id: "); yaml_write_quoted(fp, cfg->ht.thermo_sys_id); fprintf(fp, "\n");
    }
    if (cfg->ht.tls_cert[0]) {
        fprintf(fp, "  tls_cert: "); yaml_write_quoted(fp, cfg->ht.tls_cert); fprintf(fp, "\n");
    }
    if (cfg->ht.tls_key[0]) {
        fprintf(fp, "  tls_key: "); yaml_write_quoted(fp, cfg->ht.tls_key); fprintf(fp, "\n");
    }

    if (cfg->ht.floor_count > 0) {
        fprintf(fp, "  floors:\n");
        for (size_t fi = 0; fi < cfg->ht.floor_count; ++fi) {
            const ht_floor_t *fl = &cfg->ht.floors[fi];
            fprintf(fp, "    - name: "); yaml_write_quoted(fp, fl->name); fprintf(fp, "\n");
            if (fl->id[0]) {
                fprintf(fp, "      id: "); yaml_write_quoted(fp, fl->id); fprintf(fp, "\n");
            }
            fprintf(fp, "      number: %d\n", fl->number);
            bool has_rooms = false;
            for (size_t ri = 0; ri < cfg->ht.room_count; ++ri) {
                if (cfg->ht.rooms[ri].floor_idx == (int)fi) {
                    if (!has_rooms) {
                        fprintf(fp, "      rooms:\n");
                        has_rooms = true;
                    }
                    const ht_room_t *rm = &cfg->ht.rooms[ri];
                    fprintf(fp, "        - name: "); yaml_write_quoted(fp, rm->name); fprintf(fp, "\n");
                    if (rm->id[0]) {
                        fprintf(fp, "          id: "); yaml_write_quoted(fp, rm->id); fprintf(fp, "\n");
                    }
                    bool has_devs = false;
                    for (size_t di = 0; di < cfg->ht.device_count; ++di) {
                        const ht_device_t *dv = &cfg->ht.devices[di];
                        if (strcmp(dv->device, "scene") == 0) continue;
                        if (dv->room_idx == (int)ri) {
                            if (!has_devs) {
                                fprintf(fp, "          devices:\n");
                                has_devs = true;
                            }
                            fprintf(fp, "            - name: "); yaml_write_quoted(fp, dv->name); fprintf(fp, "\n");
                            if (dv->id[0]) {
                                fprintf(fp, "              id: "); yaml_write_quoted(fp, dv->id); fprintf(fp, "\n");
                            }
                            fprintf(fp, "              device: "); yaml_write_quoted(fp, dv->device); fprintf(fp, "\n");
                            if (dv->type[0]) {
                                fprintf(fp, "              type: "); yaml_write_quoted(fp, dv->type); fprintf(fp, "\n");
                            }
                            if (dv->address[0]) {
                                fprintf(fp, "              address: "); yaml_write_quoted(fp, dv->address); fprintf(fp, "\n");
                            }
                            if (dv->own_cmd[0]) {
                                fprintf(fp, "              own_cmd: "); yaml_write_quoted(fp, dv->own_cmd); fprintf(fp, "\n");
                            }
                            if (dv->ha_entity[0]) {
                                fprintf(fp, "              ha_entity: "); yaml_write_quoted(fp, dv->ha_entity); fprintf(fp, "\n");
                            }
                        }
                    }
                }
            }
        }
    }

    bool has_scenes = false;
    for (size_t di = 0; di < cfg->ht.device_count; ++di) {
        const ht_device_t *dv = &cfg->ht.devices[di];
        if (strcmp(dv->device, "scene") != 0) continue;
        if (!has_scenes) {
            fprintf(fp, "  scenes:\n");
            has_scenes = true;
        }
        fprintf(fp, "    - name: "); yaml_write_quoted(fp, dv->name); fprintf(fp, "\n");
        if (dv->id[0]) {
            fprintf(fp, "      id: "); yaml_write_quoted(fp, dv->id); fprintf(fp, "\n");
        }
        if (dv->address[0]) {
            fprintf(fp, "      address: "); yaml_write_quoted(fp, dv->address); fprintf(fp, "\n");
        }
        if (dv->own_cmd[0]) {
            fprintf(fp, "      own_cmd: "); yaml_write_quoted(fp, dv->own_cmd); fprintf(fp, "\n");
        }
        if (dv->ha_entity[0]) {
            fprintf(fp, "      ha_entity: "); yaml_write_quoted(fp, dv->ha_entity); fprintf(fp, "\n");
        }
    }

    if (cfg->ht.alarm.enabled) {
        const ht_alarm_config_t *al = &cfg->ht.alarm;
        fprintf(fp, "  alarm:\n");
        fprintf(fp, "    enabled: true\n");
        fprintf(fp, "    name: "); yaml_write_quoted(fp, al->name); fprintf(fp, "\n");
        if (al->id[0]) {
            fprintf(fp, "    id: "); yaml_write_quoted(fp, al->id); fprintf(fp, "\n");
        }
        if (al->pin[0]) {
            fprintf(fp, "    pin: "); yaml_write_quoted(fp, al->pin); fprintf(fp, "\n");
        }
        if (al->ha_entity[0] || al->power_entity[0] || al->battery_entity[0] ||
            al->battery_level_entity[0] || al->gsm_entity[0]) {
            fprintf(fp, "    central_unit:\n");
            if (al->ha_entity[0]) { fprintf(fp, "      ha_entity: "); yaml_write_quoted(fp, al->ha_entity); fprintf(fp, "\n"); }
            if (al->power_entity[0]) { fprintf(fp, "      power_entity: "); yaml_write_quoted(fp, al->power_entity); fprintf(fp, "\n"); }
            if (al->battery_entity[0]) { fprintf(fp, "      battery_entity: "); yaml_write_quoted(fp, al->battery_entity); fprintf(fp, "\n"); }
            if (al->battery_level_entity[0]) { fprintf(fp, "      battery_level_entity: "); yaml_write_quoted(fp, al->battery_level_entity); fprintf(fp, "\n"); }
            if (al->gsm_entity[0]) { fprintf(fp, "      gsm_entity: "); yaml_write_quoted(fp, al->gsm_entity); fprintf(fp, "\n"); }
        }
        if (al->partition_count > 0) {
            fprintf(fp, "    partitions:\n");
            for (size_t i = 0; i < al->partition_count; ++i) {
                const ht_alarm_partition_t *pt = &al->partitions[i];
                fprintf(fp, "      - name: "); yaml_write_quoted(fp, pt->name); fprintf(fp, "\n");
                if (pt->id[0]) { fprintf(fp, "        id: "); yaml_write_quoted(fp, pt->id); fprintf(fp, "\n"); }
                if (pt->ha_entity[0]) { fprintf(fp, "        ha_entity: "); yaml_write_quoted(fp, pt->ha_entity); fprintf(fp, "\n"); }
                if (pt->alarm_entity[0]) { fprintf(fp, "        alarm_entity: "); yaml_write_quoted(fp, pt->alarm_entity); fprintf(fp, "\n"); }
            }
        }
        if (al->sensor_count > 0) {
            fprintf(fp, "    sensors:\n");
            for (size_t i = 0; i < al->sensor_count; ++i) {
                const ht_alarm_sensor_t *sn = &al->sensors[i];
                fprintf(fp, "      - name: "); yaml_write_quoted(fp, sn->name); fprintf(fp, "\n");
                if (sn->id[0]) { fprintf(fp, "        id: "); yaml_write_quoted(fp, sn->id); fprintf(fp, "\n"); }
                if (sn->ha_entity[0]) { fprintf(fp, "        ha_entity: "); yaml_write_quoted(fp, sn->ha_entity); fprintf(fp, "\n"); }
                if (sn->problem_entity[0]) { fprintf(fp, "        problem_entity: "); yaml_write_quoted(fp, sn->problem_entity); fprintf(fp, "\n"); }
                if (sn->battery_entity[0]) { fprintf(fp, "        battery_entity: "); yaml_write_quoted(fp, sn->battery_entity); fprintf(fp, "\n"); }
                if (sn->battery_level_entity[0]) { fprintf(fp, "        battery_level_entity: "); yaml_write_quoted(fp, sn->battery_level_entity); fprintf(fp, "\n"); }
                if (sn->bypass_entity[0]) { fprintf(fp, "        bypass_entity: "); yaml_write_quoted(fp, sn->bypass_entity); fprintf(fp, "\n"); }
            }
        }
    }

    if (ferror(fp)) {
        fclose(fp);
        remove(tmp_path);
        if (err_buf) snprintf(err_buf, err_cap, "Write error on %s", tmp_path);
        return false;
    }
    fclose(fp);
#ifdef _WIN32
    remove(path);
#endif
    if (rename(tmp_path, path) != 0) {
        if (err_buf) snprintf(err_buf, err_cap, "Failed to replace %s", path);
        return false;
    }
    return true;
}
