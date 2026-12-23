#include "vct_service.h"
#include "vct_db.h"
#include "mqtt_client.h"
#include "own_server.h"
#include "cJSON.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
typedef CRITICAL_SECTION vct_mutex_t;
#define vct_lock(m)   EnterCriticalSection(m)
#define vct_unlock(m) LeaveCriticalSection(m)
static void vct_mutex_init(vct_mutex_t *m) { InitializeCriticalSection(m); }
#else
#include <pthread.h>
typedef pthread_mutex_t vct_mutex_t;
#define vct_lock(m)   pthread_mutex_lock(m)
#define vct_unlock(m) pthread_mutex_unlock(m)
static void vct_mutex_init(vct_mutex_t *m) { pthread_mutex_init(m, NULL); }
#endif

typedef struct {
    int address;
    char state[16];     /* "idle" | "ringing" | "calling" | "in_call" */
    int peer_addr;
    char last_event[192];
    int64_t last_ts_ms;
    bool lock_on;
} vct_unit_state_t;

static vct_mutex_t g_vct_mutex;
static bool g_vct_mutex_inited = false;
static const gateway_config_t *g_vct_cfg = NULL;
static vct_change_cb_t g_vct_change_cb = NULL;
static vct_ha_rest_cb_t g_vct_ha_rest_cb = NULL;

static vct_unit_state_t g_vct_units[CFG_MAX_VCT_UNITS];
static bool g_vct_call_active = false;
static int g_vct_caller = -1;
static int g_vct_callee = -1;
static bool g_vct_answered = false;
static int g_vct_last_peer = -1;
static uint64_t g_vct_last_call_end_ms = 0;

static void safe_copy(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    snprintf(dst, cap, "%s", src);
}

static void ensure_vct_mutex(void) {
    if (!g_vct_mutex_inited) {
        vct_mutex_init(&g_vct_mutex);
        g_vct_mutex_inited = true;
    }
}

static uint64_t vct_now_mono_ms(void) {
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000UL);
#endif
}

static int64_t vct_epoch_ms(void) {
    return (int64_t)time(NULL) * 1000LL;
}

static void resolve_default_db_path(const gateway_config_t *cfg, char *out, size_t cap) {
    if (cfg->vct.db_path[0]) {
        safe_copy(out, cap, cfg->vct.db_path);
        return;
    }
    if (cfg->config_path[0]) {
        safe_copy(out, cap, cfg->config_path);
        char *sl = strrchr(out, '/');
        char *bs = strrchr(out, '\\');
        char *sep = (sl && bs) ? (sl > bs ? sl : bs) : (sl ? sl : bs);
        if (sep && (size_t)(out + cap - (sep + 1)) >= sizeof("intercom_events.db")) {
            snprintf(sep + 1, (size_t)(out + cap - (sep + 1)), "intercom_events.db");
            return;
        }
    }
    safe_copy(out, cap, "intercom_events.db");
}

static const vct_unit_config_t *find_unit_cfg_locked(int addr, size_t *idx_out) {
    if (!g_vct_cfg || addr < 0) return NULL;
    for (size_t i = 0; i < g_vct_cfg->vct.unit_count; ++i) {
        if (g_vct_cfg->vct.units[i].address == addr) {
            if (idx_out) *idx_out = i;
            return &g_vct_cfg->vct.units[i];
        }
    }
    return NULL;
}

static void unit_label_locked(int addr, char *out, size_t cap) {
    if (addr < 0) {
        safe_copy(out, cap, "Unknown");
        return;
    }
    const vct_unit_config_t *u = find_unit_cfg_locked(addr, NULL);
    if (u && u->name[0]) {
        safe_copy(out, cap, u->name);
    } else if (addr >= 4000) {
        snprintf(out, cap, "PE %d", addr);
    } else {
        snprintf(out, cap, "PI %d", addr);
    }
}

static const char *mqtt_topic_prefix(void) {
    if (g_vct_cfg && g_vct_cfg->mqtt.topic_prefix[0]) return g_vct_cfg->mqtt.topic_prefix;
    return "openowngateway";
}

static const char *mqtt_discovery_prefix(void) {
    if (g_vct_cfg && g_vct_cfg->mqtt.discovery_prefix[0]) return g_vct_cfg->mqtt.discovery_prefix;
    return "homeassistant";
}

static void mqtt_publish_unit_state_locked(const vct_unit_config_t *u, const vct_unit_state_t *st) {
    if (!g_vct_cfg || !g_vct_cfg->mqtt.enabled || !mqtt_client_is_connected() || !u || !st) return;
    const char *tp = mqtt_topic_prefix();
    char topic[192];
    const char *state_str = (st->state[0] && strcmp(st->state, "idle") != 0) ? "ON" : "OFF";
    snprintf(topic, sizeof(topic), "%s/intercom/%d/state", tp, u->address);
    mqtt_client_publish(topic, state_str, true);

    cJSON *attrs = cJSON_CreateObject();
    cJSON_AddStringToObject(attrs, "state", st->state[0] ? st->state : "idle");
    cJSON_AddNumberToObject(attrs, "address", u->address);
    cJSON_AddStringToObject(attrs, "kind", u->kind[0] ? u->kind : "pi");
    if (st->peer_addr >= 0) cJSON_AddNumberToObject(attrs, "peer_addr", st->peer_addr);
    if (st->last_event[0]) cJSON_AddStringToObject(attrs, "last_event", st->last_event);
    if (st->last_ts_ms > 0) cJSON_AddNumberToObject(attrs, "last_ts_ms", (double)st->last_ts_ms);
    char *body = cJSON_PrintUnformatted(attrs);
    cJSON_Delete(attrs);
    if (body) {
        snprintf(topic, sizeof(topic), "%s/intercom/%d/attributes", tp, u->address);
        mqtt_client_publish(topic, body, true);
        free(body);
    }

    if (u->has_lock) {
        snprintf(topic, sizeof(topic), "%s/intercom/%d/lock_state", tp, u->address);
        mqtt_client_publish(topic, st->lock_on ? "ON" : "OFF", true);
    }
}

static void mqtt_publish_last_event_locked(const char *type, int src_addr, int dst_addr,
                                           const char *msg, const char *raw_own, int64_t ts_ms) {
    if (!g_vct_cfg || !g_vct_cfg->mqtt.enabled || !mqtt_client_is_connected()) return;
    const char *tp = mqtt_topic_prefix();
    char topic[192];
    snprintf(topic, sizeof(topic), "%s/intercom/last_event", tp);
    mqtt_client_publish(topic, msg ? msg : "", true);

    cJSON *attrs = cJSON_CreateObject();
    cJSON_AddStringToObject(attrs, "type", type ? type : "");
    if (src_addr >= 0) cJSON_AddNumberToObject(attrs, "src_addr", src_addr);
    if (dst_addr >= 0) cJSON_AddNumberToObject(attrs, "dst_addr", dst_addr);
    if (raw_own && raw_own[0]) cJSON_AddStringToObject(attrs, "raw_own", raw_own);
    cJSON_AddNumberToObject(attrs, "timestamp_ms", (double)ts_ms);
    char *body = cJSON_PrintUnformatted(attrs);
    cJSON_Delete(attrs);
    if (body) {
        snprintf(topic, sizeof(topic), "%s/intercom/last_event_attributes", tp);
        mqtt_client_publish(topic, body, true);
        free(body);
    }
}

static cJSON *build_discovery_device(void) {
    cJSON *dev = cJSON_CreateObject();
    cJSON *ids = cJSON_AddArrayToObject(dev, "identifiers");
    cJSON_AddItemToArray(ids, cJSON_CreateString("openowngateway_intercom"));
    cJSON_AddStringToObject(dev, "name", "OpenOwnGateway Intercom");
    cJSON_AddStringToObject(dev, "manufacturer", "OpenOwnGateway");
    cJSON_AddStringToObject(dev, "model", "SCS Videocitofonia Bridge");
    return dev;
}

void vct_service_publish_mqtt_discovery(void) {
    ensure_vct_mutex();
    vct_lock(&g_vct_mutex);
    if (!g_vct_cfg || !g_vct_cfg->vct.enabled || !g_vct_cfg->mqtt.enabled || !mqtt_client_is_connected()) {
        vct_unlock(&g_vct_mutex);
        return;
    }

    const char *dp = mqtt_discovery_prefix();
    const char *tp = mqtt_topic_prefix();
    char avail[160], disc_topic[256], st_topic[192], attr_topic[192], cmd_topic[192], uid[96], name[96];
    snprintf(avail, sizeof(avail), "%s/status", tp);

    /* Last event sensor */
    {
        cJSON *root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, "name", "Last Event");
        cJSON_AddStringToObject(root, "unique_id", "openowngateway_intercom_last_event");
        snprintf(st_topic, sizeof(st_topic), "%s/intercom/last_event", tp);
        snprintf(attr_topic, sizeof(attr_topic), "%s/intercom/last_event_attributes", tp);
        cJSON_AddStringToObject(root, "state_topic", st_topic);
        cJSON_AddStringToObject(root, "json_attributes_topic", attr_topic);
        cJSON_AddStringToObject(root, "availability_topic", avail);
        cJSON_AddStringToObject(root, "icon", "mdi:doorbell-video");
        cJSON_AddItemToObject(root, "device", build_discovery_device());
        char *body = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);
        if (body) {
            snprintf(disc_topic, sizeof(disc_topic), "%s/sensor/openowngateway/intercom_last_event/config", dp);
            mqtt_client_publish(disc_topic, body, true);
            free(body);
        }
    }

    /* Per-unit entities */
    for (size_t i = 0; i < g_vct_cfg->vct.unit_count; ++i) {
        const vct_unit_config_t *u = &g_vct_cfg->vct.units[i];
        if (u->address < 0) continue;
        unit_label_locked(u->address, name, sizeof(name));

        /* Activity binary sensor */
        {
            cJSON *root = cJSON_CreateObject();
            cJSON_AddStringToObject(root, "name", name);
            snprintf(uid, sizeof(uid), "openowngateway_intercom_unit_%d", u->address);
            cJSON_AddStringToObject(root, "unique_id", uid);
            snprintf(st_topic, sizeof(st_topic), "%s/intercom/%d/state", tp, u->address);
            snprintf(attr_topic, sizeof(attr_topic), "%s/intercom/%d/attributes", tp, u->address);
            cJSON_AddStringToObject(root, "state_topic", st_topic);
            cJSON_AddStringToObject(root, "json_attributes_topic", attr_topic);
            cJSON_AddStringToObject(root, "availability_topic", avail);
            cJSON_AddStringToObject(root, "payload_on", "ON");
            cJSON_AddStringToObject(root, "payload_off", "OFF");
            cJSON_AddStringToObject(root, "device_class", "sound");
            cJSON_AddItemToObject(root, "device", build_discovery_device());
            char *body = cJSON_PrintUnformatted(root);
            cJSON_Delete(root);
            if (body) {
                snprintf(disc_topic, sizeof(disc_topic), "%s/binary_sensor/openowngateway/intercom_unit_%d/config", dp, u->address);
                mqtt_client_publish(disc_topic, body, true);
                free(body);
            }
        }

        if (u->has_lock || strcmp(u->kind, "actuator") == 0) {
            bool is_act = (strcmp(u->kind, "actuator") == 0);
            /* Lock / actuator status binary sensor */
            {
                char lname[112];
                snprintf(lname, sizeof(lname), is_act ? "%s Status" : "%s Lock", name);
                cJSON *root = cJSON_CreateObject();
                cJSON_AddStringToObject(root, "name", lname);
                snprintf(uid, sizeof(uid), "openowngateway_intercom_lock_%d", u->address);
                cJSON_AddStringToObject(root, "unique_id", uid);
                snprintf(st_topic, sizeof(st_topic), "%s/intercom/%d/lock_state", tp, u->address);
                cJSON_AddStringToObject(root, "state_topic", st_topic);
                cJSON_AddStringToObject(root, "availability_topic", avail);
                cJSON_AddStringToObject(root, "payload_on", "ON");
                cJSON_AddStringToObject(root, "payload_off", "OFF");
                cJSON_AddStringToObject(root, "device_class", is_act ? "power" : "door");
                cJSON_AddItemToObject(root, "device", build_discovery_device());
                char *body = cJSON_PrintUnformatted(root);
                cJSON_Delete(root);
                if (body) {
                    snprintf(disc_topic, sizeof(disc_topic), "%s/binary_sensor/openowngateway/intercom_lock_%d/config", dp, u->address);
                    mqtt_client_publish(disc_topic, body, true);
                    free(body);
                }
            }
            /* Open Lock / Trigger button */
            {
                char bname[112];
                snprintf(bname, sizeof(bname), is_act ? "Trigger %s" : "Open %s Lock", name);
                cJSON *root = cJSON_CreateObject();
                cJSON_AddStringToObject(root, "name", bname);
                snprintf(uid, sizeof(uid), "openowngateway_intercom_open_lock_%d", u->address);
                cJSON_AddStringToObject(root, "unique_id", uid);
                snprintf(cmd_topic, sizeof(cmd_topic), "%s/intercom/%d/open_lock", tp, u->address);
                cJSON_AddStringToObject(root, "command_topic", cmd_topic);
                cJSON_AddStringToObject(root, "availability_topic", avail);
                cJSON_AddStringToObject(root, "icon", is_act ? "mdi:flash" : "mdi:door-open");
                cJSON_AddItemToObject(root, "device", build_discovery_device());
                char *body = cJSON_PrintUnformatted(root);
                cJSON_Delete(root);
                if (body) {
                    snprintf(disc_topic, sizeof(disc_topic), "%s/button/openowngateway/intercom_open_lock_%d/config", dp, u->address);
                    mqtt_client_publish(disc_topic, body, true);
                    free(body);
                }
                mqtt_client_subscribe(cmd_topic);
            }
        }

        mqtt_publish_unit_state_locked(u, &g_vct_units[i]);
    }
    vct_unlock(&g_vct_mutex);
}

void vct_service_on_mqtt_message(const char *topic, const char *payload) {
    (void)payload;
    if (!topic) return;
    const char *tp = mqtt_topic_prefix();
    char pfx[128];
    snprintf(pfx, sizeof(pfx), "%s/intercom/", tp);
    size_t plen = strlen(pfx);
    if (strncmp(topic, pfx, plen) != 0) return;

    const char *rest = topic + plen;
    char *end = NULL;
    long addr = strtol(rest, &end, 10);
    if (!end || strcmp(end, "/open_lock") != 0 || addr < 0 || addr > 4095) return;

    char press_cmd[32], rel_cmd[32];
    if (vct_service_get_lock_cmds((int)addr, press_cmd, sizeof(press_cmd), rel_cmd, sizeof(rel_cmd))) {
        if (own_server_inject_own(press_cmd)) {
#ifdef _WIN32
            Sleep(350);
#else
            struct timespec ts = {0, 350000000L};
            nanosleep(&ts, NULL);
#endif
            own_server_inject_own(rel_cmd);
        }
    }
}

void vct_service_init(const gateway_config_t *cfg) {
    ensure_vct_mutex();
    vct_lock(&g_vct_mutex);
    g_vct_cfg = cfg;
    memset(g_vct_units, 0, sizeof(g_vct_units));
    if (cfg) {
        for (size_t i = 0; i < cfg->vct.unit_count; ++i) {
            g_vct_units[i].address = cfg->vct.units[i].address;
            g_vct_units[i].peer_addr = -1;
            safe_copy(g_vct_units[i].state, sizeof(g_vct_units[i].state), "idle");
        }
    }
    bool open_db = (cfg && cfg->vct.enabled);
    char dbp[260] = {0};
    int ret = cfg ? cfg->vct.retention_days : 5475;
    if (open_db) {
        resolve_default_db_path(cfg, dbp, sizeof(dbp));
    }
    vct_unlock(&g_vct_mutex);

    if (open_db) {
        if (vct_db_open(dbp, ret)) {
            fprintf(stdout, "[vct] SQLite DB ready: %s (retention_days=%d, total_events=%d)\n",
                    dbp, ret, vct_db_count_total());
        } else {
            fprintf(stderr, "[vct] WARNING: failed to open SQLite DB %s\n", dbp);
        }
    }
}

void vct_service_shutdown(void) {
    vct_db_close();
}

void vct_service_set_change_cb(vct_change_cb_t cb) {
    ensure_vct_mutex();
    vct_lock(&g_vct_mutex);
    g_vct_change_cb = cb;
    vct_unlock(&g_vct_mutex);
}

void vct_service_set_ha_rest_cb(vct_ha_rest_cb_t cb) {
    ensure_vct_mutex();
    vct_lock(&g_vct_mutex);
    g_vct_ha_rest_cb = cb;
    vct_unlock(&g_vct_mutex);
}

static void record_event_locked(const char *type, int src_addr, int dst_addr,
                                const char *msg, const char *raw_own, int64_t ts_ms) {
    vct_db_insert(ts_ms, type, src_addr, dst_addr, msg, raw_own);
    mqtt_publish_last_event_locked(type, src_addr, dst_addr, msg, raw_own, ts_ms);
    if (g_vct_ha_rest_cb && g_vct_cfg && g_vct_cfg->vct.ha_last_event_entity[0]) {
        g_vct_ha_rest_cb(g_vct_cfg->vct.ha_last_event_entity, msg,
                         "Intercom Last Event", type, src_addr, dst_addr, ts_ms);
    }
}

static void set_unit_state_locked(int addr, const char *state, int peer_addr,
                                  const char *last_msg, int64_t ts_ms) {
    size_t idx = 0;
    const vct_unit_config_t *u = find_unit_cfg_locked(addr, &idx);
    if (!u) return;
    g_vct_units[idx].address = addr;
    safe_copy(g_vct_units[idx].state, sizeof(g_vct_units[idx].state), state);
    g_vct_units[idx].peer_addr = peer_addr;
    if (last_msg) safe_copy(g_vct_units[idx].last_event, sizeof(g_vct_units[idx].last_event), last_msg);
    g_vct_units[idx].last_ts_ms = ts_ms;

    mqtt_publish_unit_state_locked(u, &g_vct_units[idx]);
    if (g_vct_ha_rest_cb && u->ha_entity[0]) {
        const char *ha_st = (strcmp(state, "idle") == 0) ? "off" : "on";
        g_vct_ha_rest_cb(u->ha_entity, ha_st, u->name[0] ? u->name : NULL,
                         state, peer_addr, addr, ts_ms);
    }
}

void vct_service_on_own_event(const own_frame_t *parsed, const char *raw_own) {
    if (!parsed || parsed->type != OWN_TYPE_CMD) return;
    ensure_vct_mutex();
    vct_lock(&g_vct_mutex);
    if (!g_vct_cfg || !g_vct_cfg->vct.enabled) {
        vct_unlock(&g_vct_mutex);
        return;
    }

    int what = (parsed->what[0] != '\0') ? (int)strtol(parsed->what, NULL, 10) : -1;
    int where_addr = (parsed->where[0] != '\0') ? (int)strtol(parsed->where, NULL, 10) : -1;
    uint64_t now_mono = vct_now_mono_ms();
    int64_t now_ep = vct_epoch_ms();
    bool changed = false;

    char msg[192];
    char lbl_a[64], lbl_b[64];

    if (parsed->who == 8 && strncmp(parsed->what, "1#", 2) == 0 && strchr(parsed->what + 2, '#') == NULL) {
        /* Paired call from scs_to_own_ctx(): *8*1#<caller>*<callee>## */
        int caller = (int)strtol(parsed->what + 2, NULL, 10);
        int callee = where_addr;
        unit_label_locked(caller, lbl_a, sizeof(lbl_a));
        unit_label_locked(callee, lbl_b, sizeof(lbl_b));
        snprintf(msg, sizeof(msg), "Call: %s -> %s", lbl_a, lbl_b);
        g_vct_call_active = true;
        g_vct_answered = false;
        g_vct_caller = caller;
        g_vct_callee = callee;
        g_vct_last_peer = callee;
        set_unit_state_locked(callee, "ringing", caller, msg, now_ep);
        set_unit_state_locked(caller, "calling", callee, msg, now_ep);
        record_event_locked("call", caller, callee, msg, raw_own, now_ep);
        changed = true;
    } else if (parsed->who == 8 && what == 1 && where_addr >= 0) {
        /* Activation/ring: *8*1*<addr12>## (B0/91/B2/9E) or *8*1*1<addr12>## (B3/B4) */
        int unit_addr = where_addr;
        if (where_addr >= 14000 && where_addr <= 14095) {
            unit_addr = where_addr - 10000;
        } else if (parsed->where[0] == '1' && parsed->where[1] != '\0' && where_addr < 4000) {
            if (!find_unit_cfg_locked(where_addr, NULL)) {
                int stripped = (int)strtol(parsed->where + 1, NULL, 10);
                if (stripped >= 0 && stripped < 4000) {
                    unit_addr = stripped;
                }
            }
        }
        unit_label_locked(unit_addr, lbl_a, sizeof(lbl_a));
        if (!g_vct_answered && unit_addr < 4000) {
            g_vct_answered = true;
            g_vct_last_peer = unit_addr;
        }
        snprintf(msg, sizeof(msg), "Active: %s", lbl_a);
        set_unit_state_locked(unit_addr, "in_call",
                              (unit_addr == g_vct_callee) ? g_vct_caller : g_vct_callee,
                              msg, now_ep);
        record_event_locked("active", unit_addr, -1, msg, raw_own, now_ep);
        changed = true;
    } else if (parsed->who == 6 && what == 9 && where_addr >= 0) {
        /* Call end: *6*9*<addr12>## */
        unit_label_locked(where_addr, lbl_a, sizeof(lbl_a));
        snprintf(msg, sizeof(msg), "Call ended (%s)", lbl_a);
        if (g_vct_caller >= 0) set_unit_state_locked(g_vct_caller, "idle", -1, msg, now_ep);
        if (g_vct_callee >= 0) set_unit_state_locked(g_vct_callee, "idle", -1, msg, now_ep);
        set_unit_state_locked(where_addr, "idle", -1, msg, now_ep);
        if (where_addr < 4000) g_vct_last_peer = where_addr;
        g_vct_call_active = false;
        g_vct_answered = false;
        g_vct_caller = -1;
        g_vct_callee = -1;
        g_vct_last_call_end_ms = now_mono;
        record_event_locked("call_end", where_addr, -1, msg, raw_own, now_ep);
        changed = true;
    } else if (parsed->who == 6 && what == 10 && where_addr >= 0) {
        /* Lock press: *6*10*<addr12>## */
        unit_label_locked(where_addr, lbl_a, sizeof(lbl_a));
        int by_addr = -1;
        if (g_vct_call_active && g_vct_callee >= 0 && g_vct_callee < 4000) {
            by_addr = g_vct_callee;
        } else if (g_vct_last_peer >= 0 && g_vct_last_call_end_ms > 0 &&
                   (now_mono - g_vct_last_call_end_ms) <= 15000ULL) {
            by_addr = g_vct_last_peer;
        }
        if (by_addr >= 0) {
            unit_label_locked(by_addr, lbl_b, sizeof(lbl_b));
            snprintf(msg, sizeof(msg), "Lock opened: %s (session: %s)", lbl_a, lbl_b);
        } else {
            snprintf(msg, sizeof(msg), "Lock opened: %s", lbl_a);
        }
        size_t idx = 0;
        const vct_unit_config_t *u = find_unit_cfg_locked(where_addr, &idx);
        if (u) {
            g_vct_units[idx].lock_on = true;
            mqtt_publish_unit_state_locked(u, &g_vct_units[idx]);
            if (g_vct_ha_rest_cb && u->ha_lock_entity[0]) {
                g_vct_ha_rest_cb(u->ha_lock_entity, "on", u->name[0] ? u->name : NULL,
                                 msg, by_addr, where_addr, now_ep);
            }
        }
        record_event_locked("lock_open", by_addr, where_addr, msg, raw_own, now_ep);
        changed = true;
    } else if (parsed->who == 6 && what == 23 && where_addr >= 0) {
        /* Lock release: *6*23*<addr12>## */
        size_t idx = 0;
        const vct_unit_config_t *u = find_unit_cfg_locked(where_addr, &idx);
        if (u) {
            g_vct_units[idx].lock_on = false;
            mqtt_publish_unit_state_locked(u, &g_vct_units[idx]);
            if (g_vct_ha_rest_cb && u->ha_lock_entity[0]) {
                g_vct_ha_rest_cb(u->ha_lock_entity, "off", u->name[0] ? u->name : NULL,
                                 "Lock released", -1, where_addr, now_ep);
            }
            changed = true;
        }
    } else if (parsed->who == 6 && what == 12 && where_addr >= 0) {
        /* Auxiliary actuator press: *6*12*<addr12>## (0xBD A4) */
        unit_label_locked(where_addr, lbl_a, sizeof(lbl_a));
        snprintf(msg, sizeof(msg), "Actuator ON: %s", lbl_a);
        size_t idx = 0;
        const vct_unit_config_t *u = find_unit_cfg_locked(where_addr, &idx);
        if (u) {
            g_vct_units[idx].lock_on = true;
            mqtt_publish_unit_state_locked(u, &g_vct_units[idx]);
            if (g_vct_ha_rest_cb && u->ha_lock_entity[0]) {
                g_vct_ha_rest_cb(u->ha_lock_entity, "on", u->name[0] ? u->name : NULL,
                                 msg, -1, where_addr, now_ep);
            }
        }
        record_event_locked("aux_on", -1, where_addr, msg, raw_own, now_ep);
        changed = true;
    } else if (parsed->who == 6 && what == 11 && where_addr >= 0) {
        /* Auxiliary actuator release: *6*11*<addr12>## (0xBD A0) */
        size_t idx = 0;
        const vct_unit_config_t *u = find_unit_cfg_locked(where_addr, &idx);
        if (u) {
            g_vct_units[idx].lock_on = false;
            mqtt_publish_unit_state_locked(u, &g_vct_units[idx]);
            if (g_vct_ha_rest_cb && u->ha_lock_entity[0]) {
                g_vct_ha_rest_cb(u->ha_lock_entity, "off", u->name[0] ? u->name : NULL,
                                 "Actuator released", -1, where_addr, now_ep);
            }
            changed = true;
        }
    } else if (parsed->who == 6 && (what == 1 || what == 0) && where_addr >= 0) {
        unit_label_locked(where_addr, lbl_a, sizeof(lbl_a));
        snprintf(msg, sizeof(msg), "View %s: %s", (what == 1) ? "started" : "stopped", lbl_a);
        record_event_locked((what == 1) ? "view_on" : "view_off", where_addr, -1, msg, raw_own, now_ep);
        changed = true;
    } else if (parsed->who == 6 && what == 31 && where_addr >= 0) {
        unit_label_locked(where_addr, lbl_a, sizeof(lbl_a));
        snprintf(msg, sizeof(msg), "Camera switch: %s", lbl_a);
        record_event_locked("camera_switch", where_addr, -1, msg, raw_own, now_ep);
        changed = true;
    }

    vct_change_cb_t cb = changed ? g_vct_change_cb : NULL;
    vct_unlock(&g_vct_mutex);
    if (cb) cb();
}

char *vct_service_get_state_json(int limit, int offset, const char *type_filter,
                                 int unit_filter, int64_t from_ms, int64_t to_ms) {
    cJSON *root = cJSON_CreateObject();
    ensure_vct_mutex();
    vct_lock(&g_vct_mutex);
    bool enabled = g_vct_cfg ? g_vct_cfg->vct.enabled : false;
    cJSON_AddBoolToObject(root, "enabled", enabled);
    cJSON_AddBoolToObject(root, "db_open", vct_db_is_open());
    cJSON_AddStringToObject(root, "db_path", vct_db_get_path());
    cJSON_AddBoolToObject(root, "mqtt_enabled", g_vct_cfg ? g_vct_cfg->mqtt.enabled : false);
    cJSON_AddBoolToObject(root, "mqtt_connected", mqtt_client_is_connected());
    cJSON_AddBoolToObject(root, "call_active", g_vct_call_active);
    cJSON_AddNumberToObject(root, "caller", g_vct_caller);
    cJSON_AddNumberToObject(root, "callee", g_vct_callee);

    if (limit <= 0) limit = (g_vct_cfg && g_vct_cfg->vct.max_events > 0) ? g_vct_cfg->vct.max_events : 100;

    cJSON *units = cJSON_AddArrayToObject(root, "units");
    if (g_vct_cfg) {
        for (size_t i = 0; i < g_vct_cfg->vct.unit_count; ++i) {
            const vct_unit_config_t *u = &g_vct_cfg->vct.units[i];
            const vct_unit_state_t *st = &g_vct_units[i];
            cJSON *o = cJSON_CreateObject();
            cJSON_AddNumberToObject(o, "address", u->address);
            cJSON_AddStringToObject(o, "name", u->name);
            cJSON_AddStringToObject(o, "kind", u->kind);
            cJSON_AddStringToObject(o, "cmd_mode", u->cmd_mode[0] ? u->cmd_mode : "lock");
            cJSON_AddBoolToObject(o, "has_lock", u->has_lock);
            cJSON_AddBoolToObject(o, "lock_on", st->lock_on);
            cJSON_AddStringToObject(o, "ha_entity", u->ha_entity);
            cJSON_AddStringToObject(o, "ha_lock_entity", u->ha_lock_entity);
            cJSON_AddStringToObject(o, "state", st->state[0] ? st->state : "idle");
            cJSON_AddNumberToObject(o, "peer_addr", st->peer_addr);
            cJSON_AddStringToObject(o, "last_event", st->last_event);
            cJSON_AddNumberToObject(o, "last_ts_ms", (double)st->last_ts_ms);
            cJSON_AddItemToArray(units, o);
        }
    }
    vct_unlock(&g_vct_mutex);

    int total_matching = 0;
    cJSON *events = vct_db_query_json(limit, offset, type_filter, unit_filter, from_ms, to_ms, &total_matching);
    cJSON_AddNumberToObject(root, "total_events", total_matching);
    cJSON_AddNumberToObject(root, "total_all_events", vct_db_count_total());
    cJSON_AddNumberToObject(root, "limit", limit);
    cJSON_AddNumberToObject(root, "offset", offset);
    cJSON_AddItemToObject(root, "events", events);

    char *res = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return res;
}

bool vct_service_clear_log(void) {
    bool ok = vct_db_clear();
    ensure_vct_mutex();
    vct_lock(&g_vct_mutex);
    vct_change_cb_t cb = g_vct_change_cb;
    vct_unlock(&g_vct_mutex);
    if (cb) cb();
    return ok;
}

bool vct_service_get_lock_cmds(int addr12, char *press_out, size_t press_cap,
                               char *release_out, size_t rel_cap) {
    if (!press_out || !release_out || addr12 < 0 || addr12 > 4095) return false;
    bool ok = false;
    ensure_vct_mutex();
    vct_lock(&g_vct_mutex);
    if (g_vct_cfg && g_vct_cfg->vct.enabled) {
        const vct_unit_config_t *u = find_unit_cfg_locked(addr12, NULL);
        if (u && (u->has_lock || strcmp(u->kind, "actuator") == 0)) {
            if (strcmp(u->cmd_mode, "aux") == 0) {
                snprintf(press_out, press_cap, "*6*12*%d##", addr12);
                snprintf(release_out, rel_cap, "*6*11*%d##", addr12);
            } else {
                snprintf(press_out, press_cap, "*6*10*%d##", addr12);
                snprintf(release_out, rel_cap, "*6*23*%d##", addr12);
            }
            ok = true;
        }
    }
    vct_unlock(&g_vct_mutex);
    return ok;
}
