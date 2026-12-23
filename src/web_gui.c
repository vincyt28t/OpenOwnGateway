#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "web_gui.h"
#include "web_gui_html.h"
#include "hometouch_server.h"
#include "vct_service.h"
#include "own_server.h"
#include "cJSON.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/evp.h>
#include <openssl/sha.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET wg_sock_t;
#define WG_INVALID_SOCK INVALID_SOCKET
#define wg_close_sock(s) closesocket(s)
typedef CRITICAL_SECTION wg_mutex_t;
#define wg_mutex_init(m) InitializeCriticalSection(m)
#define wg_mutex_lock(m) EnterCriticalSection(m)
#define wg_mutex_unlock(m) LeaveCriticalSection(m)
#define wg_mutex_destroy(m) DeleteCriticalSection(m)
typedef HANDLE wg_thread_t;
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int wg_sock_t;
#define WG_INVALID_SOCK (-1)
#define wg_close_sock(s) close(s)
typedef pthread_mutex_t wg_mutex_t;
static inline void wg_mutex_init(wg_mutex_t *m) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(m, &a);
    pthread_mutexattr_destroy(&a);
}
#define wg_mutex_lock(m) pthread_mutex_lock(m)
#define wg_mutex_unlock(m) pthread_mutex_unlock(m)
#define wg_mutex_destroy(m) pthread_mutex_destroy(m)
typedef pthread_t wg_thread_t;
#endif

#define WG_MAX_CLIENTS 16
#define WG_RX_CAP      262144
#define WG_WS_Q_CAP    256

typedef struct {
    bool used;
    wg_sock_t fd;
    bool is_ws;
    bool is_ha_ingress;
    char *rx_buf;
    size_t rx_len;
    size_t rx_cap;
    char ws_q[WG_WS_Q_CAP][512];
    size_t ws_head;
    size_t ws_tail;
    size_t ws_count;
} wg_client_t;

static gateway_config_t *g_wg_cfg = NULL;
static char g_wg_bind_ip[64] = "127.0.0.1";
static volatile bool g_wg_running = false;
static wg_sock_t g_wg_listen = WG_INVALID_SOCK;
static wg_mutex_t g_wg_mutex;
static bool g_wg_mutex_ready = false;
static wg_client_t g_wg_clients[WG_MAX_CLIENTS];
static wg_thread_t g_wg_thread;
static bool g_wg_thread_started = false;

static void safe_copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static bool send_all_raw(wg_sock_t fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send(fd, buf + sent, (int)(len - sent), 0);
        if (n <= 0) return false;
#else
        ssize_t n = send(fd, buf + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
#endif
        sent += (size_t)n;
    }
    return true;
}

static void send_http_json(wg_sock_t fd, int code, const char *status, const char *json) {
    size_t blen = json ? strlen(json) : 0;
    char hdr[512];
    int hlen = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: application/json; charset=utf-8\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n",
        code, status, blen);
    if (hlen > 0) send_all_raw(fd, hdr, (size_t)hlen);
    if (blen > 0) send_all_raw(fd, json, blen);
}

static void send_http_html_chunks(wg_sock_t fd) {
    size_t total = 0;
    for (size_t i = 0; WEB_GUI_HTML_CHUNKS[i] != NULL; ++i) {
        total += strlen(WEB_GUI_HTML_CHUNKS[i]);
    }
    char hdr[512];
    int hlen = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n",
        total);
    if (hlen > 0) send_all_raw(fd, hdr, (size_t)hlen);
    for (size_t i = 0; WEB_GUI_HTML_CHUNKS[i] != NULL; ++i) {
        send_all_raw(fd, WEB_GUI_HTML_CHUNKS[i], strlen(WEB_GUI_HTML_CHUNKS[i]));
    }
}

static bool send_ws_frame(wg_sock_t fd, uint8_t opcode, const char *data, size_t len) {
    uint8_t hdr[10];
    size_t hlen = 0;
    hdr[0] = (uint8_t)(0x80u | (opcode & 0x0Fu));
    if (len < 126) {
        hdr[1] = (uint8_t)len;
        hlen = 2;
    } else if (len <= 65535) {
        hdr[1] = 126;
        hdr[2] = (uint8_t)((len >> 8) & 0xFFu);
        hdr[3] = (uint8_t)(len & 0xFFu);
        hlen = 4;
    } else {
        return false;
    }
    if (!send_all_raw(fd, (const char *)hdr, hlen)) return false;
    if (len > 0 && !send_all_raw(fd, data, len)) return false;
    return true;
}

static void sanitize_utf8(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0, o = 0;
    while (src[i] && o + 1 < cap) {
        unsigned char c = (unsigned char)src[i];
        if (c < 0x80u) {
            dst[o++] = (char)c;
            i++;
        } else if ((c & 0xE0u) == 0xC0u && src[i + 1] && ((unsigned char)src[i + 1] & 0xC0u) == 0x80u && c >= 0xC2u) {
            if (o + 2 >= cap) break;
            dst[o++] = src[i++]; dst[o++] = src[i++];
        } else if ((c & 0xF0u) == 0xE0u && src[i + 1] && src[i + 2] &&
                   ((unsigned char)src[i + 1] & 0xC0u) == 0x80u && ((unsigned char)src[i + 2] & 0xC0u) == 0x80u) {
            if (o + 3 >= cap) break;
            dst[o++] = src[i++]; dst[o++] = src[i++]; dst[o++] = src[i++];
        } else if ((c & 0xF8u) == 0xF0u && src[i + 1] && src[i + 2] && src[i + 3] &&
                   ((unsigned char)src[i + 1] & 0xC0u) == 0x80u && ((unsigned char)src[i + 2] & 0xC0u) == 0x80u &&
                   ((unsigned char)src[i + 3] & 0xC0u) == 0x80u) {
            if (o + 4 >= cap) break;
            dst[o++] = src[i++]; dst[o++] = src[i++]; dst[o++] = src[i++]; dst[o++] = src[i++];
        } else {
            dst[o++] = '?';
            i++;
        }
    }
    dst[o] = '\0';
}

static void format_frame_ws_json(const own_frame_log_entry_t *e, char *out, size_t cap) {
    char raw_s[128], note_s[128];
    sanitize_utf8(e->raw, raw_s, sizeof(raw_s));
    sanitize_utf8(e->note, note_s, sizeof(note_s));

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "frame");
    cJSON *d = cJSON_AddObjectToObject(root, "data");
    cJSON_AddNumberToObject(d, "seq", (double)e->seq);
    cJSON_AddNumberToObject(d, "ts_ms", (double)e->ts_ms);
    cJSON_AddStringToObject(d, "proto", e->proto);
    cJSON_AddStringToObject(d, "dir", e->dir);
    cJSON_AddStringToObject(d, "raw", raw_s);
    cJSON *note_item = cJSON_AddStringToObject(d, "note", note_s);
    char *s = cJSON_PrintUnformatted(root);
    if (s && strlen(s) >= cap && note_item) {
        free(s);
        cJSON_SetValuestring(note_item, "");
        s = cJSON_PrintUnformatted(root);
    }
    cJSON_Delete(root);
    if (s) {
        safe_copy_str(out, cap, s);
        free(s);
    } else if (cap > 0) {
        out[0] = '\0';
    }
}

static void ws_broadcast_raw(const char *msg) {
    if (!g_wg_running || !g_wg_mutex_ready || !msg || !msg[0]) return;
    wg_mutex_lock(&g_wg_mutex);
    for (size_t i = 0; i < WG_MAX_CLIENTS; ++i) {
        wg_client_t *c = &g_wg_clients[i];
        if (c->used && c->is_ws) {
            if (c->ws_count == WG_WS_Q_CAP) {
                c->ws_head = (c->ws_head + 1) % WG_WS_Q_CAP;
                c->ws_count--;
            }
            safe_copy_str(c->ws_q[c->ws_tail], sizeof(c->ws_q[c->ws_tail]), msg);
            c->ws_tail = (c->ws_tail + 1) % WG_WS_Q_CAP;
            c->ws_count++;
        }
    }
    wg_mutex_unlock(&g_wg_mutex);
}

void web_gui_notify_vct(void) {
    ws_broadcast_raw("{\"type\":\"vct_update\"}");
}

static void on_own_frame_cb(const own_frame_log_entry_t *entry, void *ctx) {
    (void)ctx;
    if (!g_wg_running || !g_wg_mutex_ready || !entry) return;
    char msg[512];
    format_frame_ws_json(entry, msg, sizeof(msg));
    ws_broadcast_raw(msg);
}

static void drop_wg_client(wg_client_t *c) {
    if (!c->used) return;
    if (c->fd != WG_INVALID_SOCK) {
        wg_close_sock(c->fd);
        c->fd = WG_INVALID_SOCK;
    }
    free(c->rx_buf);
    c->rx_buf = NULL;
    c->rx_len = 0;
    c->rx_cap = 0;
    c->is_ws = false;
    c->ws_head = c->ws_tail = c->ws_count = 0;
    c->used = false;
}

static bool ci_starts_with(const char *s, const char *prefix) {
    while (*prefix) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return false;
        s++; prefix++;
    }
    return true;
}

static bool extract_http_header(const char *hdrs, const char *name, char *out, size_t cap) {
    const char *p = hdrs;
    size_t nlen = strlen(name);
    while (*p) {
        const char *eol = strstr(p, "\r\n");
        if (!eol) break;
        if (eol == p) break;
        if ((size_t)(eol - p) > nlen + 1 && ci_starts_with(p, name) && p[nlen] == ':') {
            const char *v = p + nlen + 1;
            while (v < eol && (*v == ' ' || *v == '\t')) v++;
            size_t vlen = (size_t)(eol - v);
            if (vlen >= cap) vlen = cap - 1;
            memcpy(out, v, vlen);
            out[vlen] = '\0';
            return true;
        }
        p = eol + 2;
    }
    return false;
}

static bool parse_hex_scs_frame(const char *hex_str, bool auto_chk, scs_frame_t *out) {
    if (!hex_str || !out) return false;
    uint8_t buf[SCS_EXT_LEN];
    size_t cnt = 0;
    const char *p = hex_str;
    while (*p) {
        while (*p && (isspace((unsigned char)*p) || *p == ',' || *p == ':')) p++;
        if (!*p) break;
        if (!isxdigit((unsigned char)p[0]) || !isxdigit((unsigned char)p[1])) return false;
        if (cnt >= SCS_EXT_LEN) return false;
        char tmp[3] = {p[0], p[1], '\0'};
        buf[cnt++] = (uint8_t)strtoul(tmp, NULL, 16);
        p += 2;
    }
    if (cnt != SCS_STD_LEN && cnt != SCS_EXT_LEN) return false;
    if (auto_chk) {
        buf[0] = 0xA8;
        buf[cnt - 1] = 0xA3;
        uint8_t x = 0;
        for (size_t i = 1; i + 2 < cnt; ++i) x ^= buf[i];
        buf[cnt - 2] = x;
    }
    out->len = cnt;
    memcpy(out->bytes, buf, cnt);
    return true;
}

static char *build_config_json(const gateway_config_t *cfg) {
    cJSON *root = cJSON_CreateObject();
    cJSON *gw = cJSON_AddObjectToObject(root, "gateway");
    cJSON_AddStringToObject(gw, "bind", cfg->bind_ip);
    cJSON_AddNumberToObject(gw, "port", cfg->port);
    cJSON_AddStringToObject(gw, "password", cfg->password[0] ? "***" : "");
    cJSON_AddStringToObject(gw, "password_file", cfg->password_file);
    cJSON_AddStringToObject(gw, "serial_device", cfg->serial_device);
    cJSON_AddBoolToObject(gw, "dry_run", cfg->dry_run);
    cJSON_AddBoolToObject(gw, "verbose", cfg->verbose);
    cJSON_AddNumberToObject(gw, "max_clients", cfg->max_clients > 0 ? cfg->max_clients : 16);
    cJSON_AddBoolToObject(gw, "unknown_log", cfg->unknown_log);
    cJSON_AddBoolToObject(gw, "ref_gateway_enabled", cfg->ref_gateway_enabled);
    cJSON_AddStringToObject(gw, "ref_gateway_host", cfg->ref_gateway_host);
    cJSON_AddNumberToObject(gw, "ref_gateway_port", cfg->ref_gateway_port > 0 ? cfg->ref_gateway_port : 20000);
    cJSON_AddStringToObject(gw, "ref_gateway_password", cfg->ref_gateway_password);
    cJSON_AddBoolToObject(gw, "deep_log_enabled", cfg->deep_log_enabled);
    cJSON_AddStringToObject(gw, "deep_log_whos", cfg->deep_log_whos);
    cJSON_AddStringToObject(gw, "deep_log_exclude_whos", cfg->deep_log_exclude_whos);
    cJSON_AddBoolToObject(gw, "deep_log_include_btgw", cfg->deep_log_include_btgw);
    cJSON_AddBoolToObject(gw, "deep_log_include_ht", cfg->deep_log_include_ht);

    cJSON *wg = cJSON_AddObjectToObject(root, "web_gui");
    cJSON_AddBoolToObject(wg, "enabled", cfg->web_gui.enabled);
    cJSON_AddNumberToObject(wg, "port", cfg->web_gui.port);
    cJSON_AddStringToObject(wg, "password", cfg->web_gui.password[0] ? "***" : "");

    cJSON *ha = cJSON_AddObjectToObject(root, "homeassistant");
    cJSON_AddStringToObject(ha, "url", cfg->ha.url);
    cJSON_AddStringToObject(ha, "token", cfg->ha.token[0] ? "***" : "");
    cJSON_AddStringToObject(ha, "token_file", cfg->ha.token_file);
    cJSON_AddNumberToObject(ha, "poll_sec", cfg->ha.poll_sec);

    cJSON *mq = cJSON_AddObjectToObject(root, "mqtt");
    cJSON_AddBoolToObject(mq, "enabled", cfg->mqtt.enabled);
    cJSON_AddStringToObject(mq, "host", cfg->mqtt.host);
    cJSON_AddNumberToObject(mq, "port", cfg->mqtt.port ? cfg->mqtt.port : 1883);
    cJSON_AddStringToObject(mq, "username", cfg->mqtt.username);
    cJSON_AddStringToObject(mq, "password", cfg->mqtt.password[0] ? "***" : "");
    cJSON_AddStringToObject(mq, "client_id", cfg->mqtt.client_id);
    cJSON_AddStringToObject(mq, "topic_prefix", cfg->mqtt.topic_prefix);
    cJSON_AddStringToObject(mq, "discovery_prefix", cfg->mqtt.discovery_prefix);

    cJSON *vct = cJSON_AddObjectToObject(root, "vct");
    cJSON_AddBoolToObject(vct, "enabled", cfg->vct.enabled);
    cJSON_AddNumberToObject(vct, "max_events", (cfg->vct.max_events >= 16 && cfg->vct.max_events <= 1000) ? cfg->vct.max_events : 200);
    cJSON_AddNumberToObject(vct, "retention_days", cfg->vct.retention_days >= 0 ? cfg->vct.retention_days : 5475);
    cJSON_AddStringToObject(vct, "db_path", cfg->vct.db_path);
    cJSON_AddStringToObject(vct, "ha_last_event_entity", cfg->vct.ha_last_event_entity);
    cJSON *vunits = cJSON_AddArrayToObject(vct, "units");
    for (size_t i = 0; i < cfg->vct.unit_count; ++i) {
        const vct_unit_config_t *u = &cfg->vct.units[i];
        cJSON *uo = cJSON_CreateObject();
        cJSON_AddNumberToObject(uo, "address", u->address);
        cJSON_AddStringToObject(uo, "name", u->name);
        cJSON_AddStringToObject(uo, "kind", u->kind);
        cJSON_AddStringToObject(uo, "cmd_mode", u->cmd_mode[0] ? u->cmd_mode : "lock");
        cJSON_AddBoolToObject(uo, "has_lock", u->has_lock);
        cJSON_AddStringToObject(uo, "ha_entity", u->ha_entity);
        cJSON_AddStringToObject(uo, "ha_lock_entity", u->ha_lock_entity);
        cJSON_AddItemToArray(vunits, uo);
    }

    cJSON *ht = cJSON_AddObjectToObject(root, "hometouch");
    cJSON_AddBoolToObject(ht, "enabled", cfg->ht.enabled);
    cJSON_AddNumberToObject(ht, "port", cfg->ht.port);
    cJSON_AddStringToObject(ht, "installer_code", cfg->ht.installer_code);
    cJSON_AddStringToObject(ht, "device_id", cfg->ht.device_id);
    cJSON_AddStringToObject(ht, "firmware_version", cfg->ht.firmware_version);
    cJSON_AddStringToObject(ht, "plant_name", cfg->ht.plant_name);
    cJSON_AddBoolToObject(ht, "mdns", cfg->ht.mdns);
    cJSON_AddNumberToObject(ht, "max_clients", cfg->ht.max_clients > 0 ? cfg->ht.max_clients : 8);
    cJSON_AddStringToObject(ht, "thermo_sys_id", cfg->ht.thermo_sys_id);

    cJSON *fls = cJSON_AddArrayToObject(ht, "floors");
    for (size_t i = 0; i < cfg->ht.floor_count; ++i) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", cfg->ht.floors[i].id);
        cJSON_AddStringToObject(o, "name", cfg->ht.floors[i].name);
        cJSON_AddNumberToObject(o, "number", cfg->ht.floors[i].number);
        cJSON_AddItemToArray(fls, o);
    }
    cJSON *rms = cJSON_AddArrayToObject(ht, "rooms");
    for (size_t i = 0; i < cfg->ht.room_count; ++i) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", cfg->ht.rooms[i].id);
        cJSON_AddStringToObject(o, "name", cfg->ht.rooms[i].name);
        cJSON_AddNumberToObject(o, "floor_idx", cfg->ht.rooms[i].floor_idx);
        cJSON_AddItemToArray(rms, o);
    }
    cJSON *dvs = cJSON_AddArrayToObject(ht, "devices");
    for (size_t i = 0; i < cfg->ht.device_count; ++i) {
        const ht_device_t *d = &cfg->ht.devices[i];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", d->id);
        cJSON_AddStringToObject(o, "name", d->name);
        cJSON_AddStringToObject(o, "device", d->device);
        cJSON_AddStringToObject(o, "type", d->type);
        cJSON_AddStringToObject(o, "address", d->address);
        cJSON_AddStringToObject(o, "own_cmd", d->own_cmd);
        cJSON_AddStringToObject(o, "ha_entity", d->ha_entity);
        cJSON_AddNumberToObject(o, "floor_idx", d->floor_idx);
        cJSON_AddNumberToObject(o, "room_idx", d->room_idx);
        cJSON_AddItemToArray(dvs, o);
    }

    cJSON *al = cJSON_AddObjectToObject(ht, "alarm");
    cJSON_AddBoolToObject(al, "enabled", cfg->ht.alarm.enabled);
    cJSON_AddStringToObject(al, "id", cfg->ht.alarm.id);
    cJSON_AddStringToObject(al, "name", cfg->ht.alarm.name);
    cJSON_AddStringToObject(al, "pin", cfg->ht.alarm.pin[0] ? "***" : "");
    cJSON_AddStringToObject(al, "ha_entity", cfg->ht.alarm.ha_entity);
    cJSON_AddStringToObject(al, "power_entity", cfg->ht.alarm.power_entity);
    cJSON_AddStringToObject(al, "battery_entity", cfg->ht.alarm.battery_entity);
    cJSON_AddStringToObject(al, "battery_level_entity", cfg->ht.alarm.battery_level_entity);
    cJSON_AddStringToObject(al, "gsm_entity", cfg->ht.alarm.gsm_entity);

    cJSON *pts = cJSON_AddArrayToObject(al, "partitions");
    for (size_t i = 0; i < cfg->ht.alarm.partition_count; ++i) {
        const ht_alarm_partition_t *pt = &cfg->ht.alarm.partitions[i];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", pt->id);
        cJSON_AddStringToObject(o, "name", pt->name);
        cJSON_AddStringToObject(o, "ha_entity", pt->ha_entity);
        cJSON_AddStringToObject(o, "alarm_entity", pt->alarm_entity);
        cJSON_AddItemToArray(pts, o);
    }
    cJSON *sns = cJSON_AddArrayToObject(al, "sensors");
    for (size_t i = 0; i < cfg->ht.alarm.sensor_count; ++i) {
        const ht_alarm_sensor_t *sn = &cfg->ht.alarm.sensors[i];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", sn->id);
        cJSON_AddStringToObject(o, "name", sn->name);
        cJSON_AddStringToObject(o, "ha_entity", sn->ha_entity);
        cJSON_AddStringToObject(o, "problem_entity", sn->problem_entity);
        cJSON_AddStringToObject(o, "battery_entity", sn->battery_entity);
        cJSON_AddStringToObject(o, "battery_level_entity", sn->battery_level_entity);
        cJSON_AddStringToObject(o, "bypass_entity", sn->bypass_entity);
        cJSON_AddItemToArray(sns, o);
    }

    char *res = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return res;
}

static void json_str(const cJSON *obj, const char *key, char *dst, size_t cap) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(v) && v->valuestring) safe_copy_str(dst, cap, v->valuestring);
}

static void json_secret(const cJSON *obj, const char *key, char *dst, size_t cap) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(v) && v->valuestring && strcmp(v->valuestring, "***") != 0) {
        safe_copy_str(dst, cap, v->valuestring);
    }
}

static bool apply_and_save_config_json(gateway_config_t *cfg, const char *body, char *err_buf, size_t err_cap) {
    cJSON *root = cJSON_Parse(body);
    if (!root) {
        snprintf(err_buf, err_cap, "Invalid JSON");
        return false;
    }
    gateway_config_t *next_p = (gateway_config_t *)malloc(sizeof(gateway_config_t));
    if (!next_p) {
        cJSON_Delete(root);
        snprintf(err_buf, err_cap, "Out of memory");
        return false;
    }
    *next_p = *cfg;
    const cJSON *gw = cJSON_GetObjectItemCaseSensitive(root, "gateway");
    if (gw) {
        json_str(gw, "bind", next_p->bind_ip, sizeof(next_p->bind_ip));
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(gw, "port");
        if (cJSON_IsNumber(p) && p->valueint > 0 && p->valueint <= 65535) next_p->port = (uint16_t)p->valueint;
        json_secret(gw, "password", next_p->password, sizeof(next_p->password));
        json_str(gw, "password_file", next_p->password_file, sizeof(next_p->password_file));
        json_str(gw, "serial_device", next_p->serial_device, sizeof(next_p->serial_device));
        const cJSON *dr = cJSON_GetObjectItemCaseSensitive(gw, "dry_run");
        if (cJSON_IsBool(dr)) next_p->dry_run = cJSON_IsTrue(dr);
        const cJSON *vb = cJSON_GetObjectItemCaseSensitive(gw, "verbose");
        if (cJSON_IsBool(vb)) next_p->verbose = cJSON_IsTrue(vb);
        const cJSON *mc = cJSON_GetObjectItemCaseSensitive(gw, "max_clients");
        if (cJSON_IsNumber(mc) && mc->valueint >= 1 && mc->valueint <= 32) next_p->max_clients = mc->valueint;
        const cJSON *ul = cJSON_GetObjectItemCaseSensitive(gw, "unknown_log");
        if (cJSON_IsBool(ul)) next_p->unknown_log = cJSON_IsTrue(ul);
        const cJSON *rge = cJSON_GetObjectItemCaseSensitive(gw, "ref_gateway_enabled");
        if (cJSON_IsBool(rge)) next_p->ref_gateway_enabled = cJSON_IsTrue(rge);
        json_str(gw, "ref_gateway_host", next_p->ref_gateway_host, sizeof(next_p->ref_gateway_host));
        const cJSON *rgp = cJSON_GetObjectItemCaseSensitive(gw, "ref_gateway_port");
        if (cJSON_IsNumber(rgp) && rgp->valueint > 0 && rgp->valueint <= 65535) next_p->ref_gateway_port = (uint16_t)rgp->valueint;
        json_secret(gw, "ref_gateway_password", next_p->ref_gateway_password, sizeof(next_p->ref_gateway_password));
        const cJSON *dle = cJSON_GetObjectItemCaseSensitive(gw, "deep_log_enabled");
        if (cJSON_IsBool(dle)) next_p->deep_log_enabled = cJSON_IsTrue(dle);
        json_str(gw, "deep_log_whos", next_p->deep_log_whos, sizeof(next_p->deep_log_whos));
        json_str(gw, "deep_log_exclude_whos", next_p->deep_log_exclude_whos, sizeof(next_p->deep_log_exclude_whos));
        const cJSON *dlb = cJSON_GetObjectItemCaseSensitive(gw, "deep_log_include_btgw");
        if (cJSON_IsBool(dlb)) next_p->deep_log_include_btgw = cJSON_IsTrue(dlb);
        const cJSON *dlh = cJSON_GetObjectItemCaseSensitive(gw, "deep_log_include_ht");
        if (cJSON_IsBool(dlh)) next_p->deep_log_include_ht = cJSON_IsTrue(dlh);
    }
    const cJSON *wg = cJSON_GetObjectItemCaseSensitive(root, "web_gui");
    if (wg) {
        const cJSON *en = cJSON_GetObjectItemCaseSensitive(wg, "enabled");
        if (cJSON_IsBool(en)) next_p->web_gui.enabled = cJSON_IsTrue(en);
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(wg, "port");
        if (cJSON_IsNumber(p) && p->valueint > 0 && p->valueint <= 65535) next_p->web_gui.port = (uint16_t)p->valueint;
        json_secret(wg, "password", next_p->web_gui.password, sizeof(next_p->web_gui.password));
    }
    const cJSON *ha = cJSON_GetObjectItemCaseSensitive(root, "homeassistant");
    if (ha) {
        json_str(ha, "url", next_p->ha.url, sizeof(next_p->ha.url));
        json_secret(ha, "token", next_p->ha.token, sizeof(next_p->ha.token));
        json_str(ha, "token_file", next_p->ha.token_file, sizeof(next_p->ha.token_file));
        const cJSON *ps = cJSON_GetObjectItemCaseSensitive(ha, "poll_sec");
        if (cJSON_IsNumber(ps) && ps->valueint > 0) next_p->ha.poll_sec = ps->valueint;
    }
    const cJSON *mq = cJSON_GetObjectItemCaseSensitive(root, "mqtt");
    if (mq) {
        const cJSON *men = cJSON_GetObjectItemCaseSensitive(mq, "enabled");
        if (cJSON_IsBool(men)) next_p->mqtt.enabled = cJSON_IsTrue(men);
        json_str(mq, "host", next_p->mqtt.host, sizeof(next_p->mqtt.host));
        const cJSON *mp = cJSON_GetObjectItemCaseSensitive(mq, "port");
        if (cJSON_IsNumber(mp) && mp->valueint > 0 && mp->valueint <= 65535) next_p->mqtt.port = (uint16_t)mp->valueint;
        json_str(mq, "username", next_p->mqtt.username, sizeof(next_p->mqtt.username));
        json_secret(mq, "password", next_p->mqtt.password, sizeof(next_p->mqtt.password));
        json_str(mq, "client_id", next_p->mqtt.client_id, sizeof(next_p->mqtt.client_id));
        json_str(mq, "topic_prefix", next_p->mqtt.topic_prefix, sizeof(next_p->mqtt.topic_prefix));
        json_str(mq, "discovery_prefix", next_p->mqtt.discovery_prefix, sizeof(next_p->mqtt.discovery_prefix));
    }
    const cJSON *vct = cJSON_GetObjectItemCaseSensitive(root, "vct");
    if (vct) {
        const cJSON *ven = cJSON_GetObjectItemCaseSensitive(vct, "enabled");
        if (cJSON_IsBool(ven)) next_p->vct.enabled = cJSON_IsTrue(ven);
        const cJSON *vme = cJSON_GetObjectItemCaseSensitive(vct, "max_events");
        if (cJSON_IsNumber(vme)) {
            int mv = vme->valueint;
            if (mv < 16) mv = 16;
            if (mv > 1000) mv = 1000;
            next_p->vct.max_events = mv;
        }
        const cJSON *vrd = cJSON_GetObjectItemCaseSensitive(vct, "retention_days");
        if (cJSON_IsNumber(vrd)) {
            next_p->vct.retention_days = vrd->valueint < 0 ? 0 : vrd->valueint;
        }
        json_str(vct, "db_path", next_p->vct.db_path, sizeof(next_p->vct.db_path));
        json_str(vct, "ha_last_event_entity", next_p->vct.ha_last_event_entity, sizeof(next_p->vct.ha_last_event_entity));
        const cJSON *vunits = cJSON_GetObjectItemCaseSensitive(vct, "units");
        if (cJSON_IsArray(vunits)) {
            next_p->vct.unit_count = 0;
            const cJSON *it = NULL;
            cJSON_ArrayForEach(it, vunits) {
                if (next_p->vct.unit_count >= CFG_MAX_VCT_UNITS) break;
                vct_unit_config_t *u = &next_p->vct.units[next_p->vct.unit_count++];
                memset(u, 0, sizeof(*u));
                const cJSON *ad = cJSON_GetObjectItemCaseSensitive(it, "address");
                u->address = cJSON_IsNumber(ad) ? ad->valueint : 0;
                if (u->address < 0) u->address = 0;
                if (u->address > 4095) u->address = 4095;
                json_str(it, "name", u->name, sizeof(u->name));
                json_str(it, "kind", u->kind, sizeof(u->kind));
                if (!u->kind[0]) snprintf(u->kind, sizeof(u->kind), "%s", (u->address >= 4000) ? "pe" : "pi");
                json_str(it, "cmd_mode", u->cmd_mode, sizeof(u->cmd_mode));
                if (!u->cmd_mode[0]) snprintf(u->cmd_mode, sizeof(u->cmd_mode), "lock");
                const cJSON *hl = cJSON_GetObjectItemCaseSensitive(it, "has_lock");
                u->has_lock = cJSON_IsBool(hl) && cJSON_IsTrue(hl);
                json_str(it, "ha_entity", u->ha_entity, sizeof(u->ha_entity));
                json_str(it, "ha_lock_entity", u->ha_lock_entity, sizeof(u->ha_lock_entity));
            }
        }
    }
    const cJSON *ht = cJSON_GetObjectItemCaseSensitive(root, "hometouch");
    if (ht) {
        const cJSON *en = cJSON_GetObjectItemCaseSensitive(ht, "enabled");
        if (cJSON_IsBool(en)) next_p->ht.enabled = cJSON_IsTrue(en);
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(ht, "port");
        if (cJSON_IsNumber(p) && p->valueint > 0 && p->valueint <= 65535) next_p->ht.port = (uint16_t)p->valueint;
        json_str(ht, "installer_code", next_p->ht.installer_code, sizeof(next_p->ht.installer_code));
        json_str(ht, "device_id", next_p->ht.device_id, sizeof(next_p->ht.device_id));
        json_str(ht, "firmware_version", next_p->ht.firmware_version, sizeof(next_p->ht.firmware_version));
        json_str(ht, "plant_name", next_p->ht.plant_name, sizeof(next_p->ht.plant_name));
        const cJSON *md = cJSON_GetObjectItemCaseSensitive(ht, "mdns");
        if (cJSON_IsBool(md)) next_p->ht.mdns = cJSON_IsTrue(md);
        json_str(ht, "thermo_sys_id", next_p->ht.thermo_sys_id, sizeof(next_p->ht.thermo_sys_id));

        const cJSON *fls = cJSON_GetObjectItemCaseSensitive(ht, "floors");
        if (cJSON_IsArray(fls)) {
            next_p->ht.floor_count = 0;
            const cJSON *it = NULL;
            cJSON_ArrayForEach(it, fls) {
                if (next_p->ht.floor_count >= CFG_MAX_FLOORS) break;
                ht_floor_t *fl = &next_p->ht.floors[next_p->ht.floor_count++];
                memset(fl, 0, sizeof(*fl));
                json_str(it, "id", fl->id, sizeof(fl->id));
                json_str(it, "name", fl->name, sizeof(fl->name));
                const cJSON *num = cJSON_GetObjectItemCaseSensitive(it, "number");
                fl->number = cJSON_IsNumber(num) ? num->valueint : (int)(next_p->ht.floor_count - 1);
            }
        }
        const cJSON *rms = cJSON_GetObjectItemCaseSensitive(ht, "rooms");
        if (cJSON_IsArray(rms)) {
            next_p->ht.room_count = 0;
            const cJSON *it = NULL;
            cJSON_ArrayForEach(it, rms) {
                if (next_p->ht.room_count >= CFG_MAX_ROOMS) break;
                ht_room_t *rm = &next_p->ht.rooms[next_p->ht.room_count++];
                memset(rm, 0, sizeof(*rm));
                json_str(it, "id", rm->id, sizeof(rm->id));
                json_str(it, "name", rm->name, sizeof(rm->name));
                const cJSON *fi = cJSON_GetObjectItemCaseSensitive(it, "floor_idx");
                rm->floor_idx = cJSON_IsNumber(fi) ? fi->valueint : 0;
            }
        }
        const cJSON *dvs = cJSON_GetObjectItemCaseSensitive(ht, "devices");
        if (cJSON_IsArray(dvs)) {
            next_p->ht.device_count = 0;
            const cJSON *it = NULL;
            cJSON_ArrayForEach(it, dvs) {
                if (next_p->ht.device_count >= CFG_MAX_DEVICES) break;
                ht_device_t *dv = &next_p->ht.devices[next_p->ht.device_count++];
                memset(dv, 0, sizeof(*dv));
                json_str(it, "id", dv->id, sizeof(dv->id));
                json_str(it, "name", dv->name, sizeof(dv->name));
                json_str(it, "device", dv->device, sizeof(dv->device));
                json_str(it, "type", dv->type, sizeof(dv->type));
                json_str(it, "address", dv->address, sizeof(dv->address));
                json_str(it, "own_cmd", dv->own_cmd, sizeof(dv->own_cmd));
                json_str(it, "ha_entity", dv->ha_entity, sizeof(dv->ha_entity));
                const cJSON *fi = cJSON_GetObjectItemCaseSensitive(it, "floor_idx");
                const cJSON *ri = cJSON_GetObjectItemCaseSensitive(it, "room_idx");
                dv->floor_idx = cJSON_IsNumber(fi) ? fi->valueint : -1;
                dv->room_idx = cJSON_IsNumber(ri) ? ri->valueint : -1;
            }
        }
        const cJSON *al = cJSON_GetObjectItemCaseSensitive(ht, "alarm");
        if (al) {
            const cJSON *en_a = cJSON_GetObjectItemCaseSensitive(al, "enabled");
            if (cJSON_IsBool(en_a)) next_p->ht.alarm.enabled = cJSON_IsTrue(en_a);
            json_str(al, "id", next_p->ht.alarm.id, sizeof(next_p->ht.alarm.id));
            json_str(al, "name", next_p->ht.alarm.name, sizeof(next_p->ht.alarm.name));
            json_secret(al, "pin", next_p->ht.alarm.pin, sizeof(next_p->ht.alarm.pin));
            json_str(al, "ha_entity", next_p->ht.alarm.ha_entity, sizeof(next_p->ht.alarm.ha_entity));
            json_str(al, "power_entity", next_p->ht.alarm.power_entity, sizeof(next_p->ht.alarm.power_entity));
            json_str(al, "battery_entity", next_p->ht.alarm.battery_entity, sizeof(next_p->ht.alarm.battery_entity));
            json_str(al, "battery_level_entity", next_p->ht.alarm.battery_level_entity, sizeof(next_p->ht.alarm.battery_level_entity));
            json_str(al, "gsm_entity", next_p->ht.alarm.gsm_entity, sizeof(next_p->ht.alarm.gsm_entity));

            const cJSON *pts = cJSON_GetObjectItemCaseSensitive(al, "partitions");
            if (cJSON_IsArray(pts)) {
                next_p->ht.alarm.partition_count = 0;
                const cJSON *it = NULL;
                cJSON_ArrayForEach(it, pts) {
                    if (next_p->ht.alarm.partition_count >= CFG_MAX_PARTITIONS) break;
                    ht_alarm_partition_t *pt = &next_p->ht.alarm.partitions[next_p->ht.alarm.partition_count++];
                    memset(pt, 0, sizeof(*pt));
                    json_str(it, "id", pt->id, sizeof(pt->id));
                    json_str(it, "name", pt->name, sizeof(pt->name));
                    json_str(it, "ha_entity", pt->ha_entity, sizeof(pt->ha_entity));
                    json_str(it, "alarm_entity", pt->alarm_entity, sizeof(pt->alarm_entity));
                    safe_copy_str(pt->status, sizeof(pt->status), "disarmed");
                }
            }
            const cJSON *sns = cJSON_GetObjectItemCaseSensitive(al, "sensors");
            if (cJSON_IsArray(sns)) {
                next_p->ht.alarm.sensor_count = 0;
                const cJSON *it = NULL;
                cJSON_ArrayForEach(it, sns) {
                    if (next_p->ht.alarm.sensor_count >= CFG_MAX_SENSORS) break;
                    ht_alarm_sensor_t *sn = &next_p->ht.alarm.sensors[next_p->ht.alarm.sensor_count++];
                    memset(sn, 0, sizeof(*sn));
                    json_str(it, "id", sn->id, sizeof(sn->id));
                    json_str(it, "name", sn->name, sizeof(sn->name));
                    json_str(it, "ha_entity", sn->ha_entity, sizeof(sn->ha_entity));
                    json_str(it, "problem_entity", sn->problem_entity, sizeof(sn->problem_entity));
                    json_str(it, "battery_entity", sn->battery_entity, sizeof(sn->battery_entity));
                    json_str(it, "battery_level_entity", sn->battery_level_entity, sizeof(sn->battery_level_entity));
                    json_str(it, "bypass_entity", sn->bypass_entity, sizeof(sn->bypass_entity));
                    safe_copy_str(sn->status, sizeof(sn->status), "normal");
                }
            }
        }
    }
    cJSON_Delete(root);

    gateway_config_finalize_ids(next_p);
    const char *save_path = next_p->config_path[0] ? next_p->config_path : "config.yaml";
    bool ok = gateway_config_save_yaml(next_p, save_path, err_buf, err_cap);
    if (ok) {
        *cfg = *next_p;
        own_server_set_verbose(cfg->verbose);
        own_server_set_max_clients(cfg->max_clients);
        char ulog[300] = {0};
        if (cfg->unknown_log_path[0]) {
            snprintf(ulog, sizeof(ulog), "%s", cfg->unknown_log_path);
        } else if (cfg->config_path[0]) {
            snprintf(ulog, sizeof(ulog), "%s", cfg->config_path);
            char *sl = strrchr(ulog, '/');
            char *bs = strrchr(ulog, '\\');
            char *sep = (sl && bs) ? (sl > bs ? sl : bs) : (sl ? sl : bs);
            if (sep && (size_t)(ulog + sizeof(ulog) - (sep + 1)) >= sizeof("unknown_frames.log")) {
                snprintf(sep + 1, (size_t)(ulog + sizeof(ulog) - (sep + 1)), "unknown_frames.log");
            } else {
                snprintf(ulog, sizeof(ulog), "unknown_frames.log");
            }
        } else {
            snprintf(ulog, sizeof(ulog), "unknown_frames.log");
        }
        own_server_set_unknown_log(cfg->unknown_log, ulog);
        own_server_set_ref_gateway(cfg->ref_gateway_enabled, cfg->ref_gateway_host,
                                   cfg->ref_gateway_port, cfg->ref_gateway_password);
        {
            char dlog[300] = {0}, dhlog[300] = {0};
            for (int which = 0; which < 2; ++which) {
                char *dst = (which == 0) ? dlog : dhlog;
                const char *custom = (which == 0) ? cfg->deep_log_path : cfg->deep_log_ht_path;
                const char *fname = (which == 0) ? "deep_frames.log" : "deep_hometouch.log";
                size_t flen = strlen(fname) + 1;
                if (custom[0]) {
                    snprintf(dst, 300, "%s", custom);
                } else if (cfg->config_path[0]) {
                    snprintf(dst, 300, "%s", cfg->config_path);
                    char *sl = strrchr(dst, '/');
                    char *bs = strrchr(dst, '\\');
                    char *sep = (sl && bs) ? (sl > bs ? sl : bs) : (sl ? sl : bs);
                    if (sep && (size_t)(dst + 300 - (sep + 1)) >= flen) {
                        snprintf(sep + 1, (size_t)(dst + 300 - (sep + 1)), "%s", fname);
                    } else {
                        snprintf(dst, 300, "%s", fname);
                    }
                } else {
                    snprintf(dst, 300, "%s", fname);
                }
            }
            own_server_set_deep_log(cfg->deep_log_enabled, dlog, dhlog,
                                    cfg->deep_log_whos, cfg->deep_log_exclude_whos,
                                    cfg->deep_log_include_btgw, cfg->deep_log_include_ht);
        }
    }
    free(next_p);
    return ok;
}

static bool check_web_auth(const wg_client_t *c, const char *hdrs) {
    if (!g_wg_cfg || g_wg_cfg->web_gui.password[0] == '\0') return true;
    char ing[128] = {0};
    if (c->is_ha_ingress && extract_http_header(hdrs, "X-Ingress-Path", ing, sizeof(ing))) {
        return true;
    }
    char auth[256] = {0};
    if (!extract_http_header(hdrs, "Authorization", auth, sizeof(auth))) return false;
    if (strncmp(auth, "Basic ", 6) != 0 && strncmp(auth, "basic ", 6) != 0) return false;
    const char *b64 = auth + 6;
    while (*b64 == ' ') b64++;
    unsigned char dec[192];
    int n = EVP_DecodeBlock(dec, (const unsigned char *)b64, (int)strlen(b64));
    if (n <= 0 || n >= (int)sizeof(dec)) return false;
    dec[n] = '\0';
    char *colon = strchr((char *)dec, ':');
    const char *pwd = colon ? (colon + 1) : (const char *)dec;
    size_t plen = strlen(pwd);
    while (plen > 0 && (pwd[plen - 1] == '\r' || pwd[plen - 1] == '\n' || pwd[plen - 1] == '\0')) plen--;
    return strlen(g_wg_cfg->web_gui.password) == plen &&
           strncmp(pwd, g_wg_cfg->web_gui.password, plen) == 0;
}

static void handle_http_request(wg_client_t *c, const char *method, const char *path,
                                const char *hdrs, const char *body) {
    if (!check_web_auth(c, hdrs)) {
        const char *unauth =
            "HTTP/1.1 401 Unauthorized\r\n"
            "WWW-Authenticate: Basic realm=\"OWN SCSGate\"\r\n"
            "Content-Type: text/plain\r\n"
            "Content-Length: 12\r\n"
            "Connection: close\r\n\r\n"
            "Unauthorized";
        send_all_raw(c->fd, unauth, strlen(unauth));
        drop_wg_client(c);
        return;
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/") == 0) {
        send_http_html_chunks(c->fd);
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(path, "/ws") == 0) {
        char ws_key[128] = {0};
        if (!extract_http_header(hdrs, "Sec-WebSocket-Key", ws_key, sizeof(ws_key))) {
            send_http_json(c->fd, 400, "Bad Request", "{\"error\":\"Missing Sec-WebSocket-Key\"}");
            drop_wg_client(c);
            return;
        }
        char concat[256];
        snprintf(concat, sizeof(concat), "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", ws_key);
        unsigned char sha[SHA_DIGEST_LENGTH];
        SHA1((const unsigned char *)concat, strlen(concat), sha);
        char accept_b64[64];
        EVP_EncodeBlock((unsigned char *)accept_b64, sha, SHA_DIGEST_LENGTH);

        char rsp[256];
        int rlen = snprintf(rsp, sizeof(rsp),
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Accept: %s\r\n\r\n", accept_b64);
        if (rlen <= 0 || !send_all_raw(c->fd, rsp, (size_t)rlen)) {
            drop_wg_client(c);
            return;
        }
        c->is_ws = true;
        c->rx_len = 0;

        /* Push recent history burst */
        own_frame_log_entry_t *hist = (own_frame_log_entry_t *)calloc(256, sizeof(own_frame_log_entry_t));
        if (hist) {
            size_t n = own_server_get_recent_frames(0, hist, 256);
            for (size_t i = 0; i < n; ++i) {
                char msg[512];
                format_frame_ws_json(&hist[i], msg, sizeof(msg));
                if (msg[0]) send_ws_frame(c->fd, 0x01, msg, strlen(msg));
            }
            free(hist);
        }
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/stats") == 0) {
        own_server_stats_t st;
        own_server_get_stats(&st);
        char *ht_s = hometouch_get_live_state_json();
        cJSON *ht_j = ht_s ? cJSON_Parse(ht_s) : NULL;
        free(ht_s);
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "start_ts_ms", (double)st.start_ts_ms);
        cJSON_AddNumberToObject(o, "scs_tx_count", (double)st.scs_tx_count);
        cJSON_AddNumberToObject(o, "scs_rx_count", (double)st.scs_rx_count);
        cJSON_AddNumberToObject(o, "own_rx_count", (double)st.own_rx_count);
        cJSON_AddNumberToObject(o, "own_evt_count", (double)st.own_evt_count);
        cJSON_AddNumberToObject(o, "scs_dropped_rx", (double)st.scs_dropped_rx);
        cJSON_AddNumberToObject(o, "own_cmd_clients", st.own_cmd_clients);
        cJSON_AddNumberToObject(o, "own_mon_clients", st.own_mon_clients);
        cJSON_AddBoolToObject(o, "dry_run", st.dry_run);
        cJSON_AddBoolToObject(o, "verbose", st.verbose);
        const cJSON *htc = ht_j ? cJSON_GetObjectItemCaseSensitive(ht_j, "ht_clients") : NULL;
        const cJSON *haws = ht_j ? cJSON_GetObjectItemCaseSensitive(ht_j, "ha_ws_connected") : NULL;
        cJSON_AddNumberToObject(o, "ht_clients", cJSON_IsNumber(htc) ? htc->valueint : 0);
        cJSON_AddBoolToObject(o, "ha_ws_connected", cJSON_IsBool(haws) && cJSON_IsTrue(haws));
        cJSON_Delete(ht_j);
        char *out = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        send_http_json(c->fd, 200, "OK", out ? out : "{}");
        free(out);
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/state") == 0) {
        char *s = hometouch_get_live_state_json();
        send_http_json(c->fd, 200, "OK", s ? s : "{}");
        free(s);
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/ha/entities") == 0) {
        char *s = hometouch_ha_fetch_states_json();
        if (s) {
            send_http_json(c->fd, 200, "OK", s);
            free(s);
        } else {
            send_http_json(c->fd, 502, "Bad Gateway", "{\"error\":\"HA unreachable or not configured\"}");
        }
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/config") == 0) {
        char *s = build_config_json(g_wg_cfg);
        send_http_json(c->fd, 200, "OK", s ? s : "{}");
        free(s);
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/config") == 0) {
        char err[192] = {0};
        if (apply_and_save_config_json(g_wg_cfg, body, err, sizeof(err))) {
            send_http_json(c->fd, 200, "OK", "{\"ok\":true}");
        } else {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddBoolToObject(o, "ok", false);
            cJSON_AddStringToObject(o, "error", err[0] ? err : "save failed");
            char *s = cJSON_PrintUnformatted(o);
            cJSON_Delete(o);
            send_http_json(c->fd, 400, "Bad Request", s ? s : "{\"ok\":false}");
            free(s);
        }
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/send/own") == 0) {
        cJSON *j = cJSON_Parse(body);
        const cJSON *f = j ? cJSON_GetObjectItemCaseSensitive(j, "frame") : NULL;
        bool ok = (cJSON_IsString(f) && f->valuestring && own_server_inject_own(f->valuestring));
        cJSON_Delete(j);
        send_http_json(c->fd, ok ? 200 : 400, ok ? "OK" : "Bad Request",
                       ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"invalid OWN frame\"}");
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/send/scs") == 0) {
        cJSON *j = cJSON_Parse(body);
        const cJSON *hx = j ? cJSON_GetObjectItemCaseSensitive(j, "hex") : NULL;
        const cJSON *ac = j ? cJSON_GetObjectItemCaseSensitive(j, "auto_checksum") : NULL;
        scs_frame_t frame;
        bool ok = (cJSON_IsString(hx) && hx->valuestring &&
                   parse_hex_scs_frame(hx->valuestring, !cJSON_IsBool(ac) || cJSON_IsTrue(ac), &frame) &&
                   own_server_inject_scs(&frame));
        cJSON_Delete(j);
        send_http_json(c->fd, ok ? 200 : 400, ok ? "OK" : "Bad Request",
                       ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"invalid 7/11-byte SCS hex\"}");
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/verbose") == 0) {
        cJSON *j = cJSON_Parse(body);
        const cJSON *vb = j ? cJSON_GetObjectItemCaseSensitive(j, "verbose") : NULL;
        if (cJSON_IsBool(vb)) own_server_set_verbose(cJSON_IsTrue(vb));
        cJSON_Delete(j);
        send_http_json(c->fd, 200, "OK", "{\"ok\":true}");
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/control/device") == 0) {
        cJSON *j = cJSON_Parse(body);
        const cJSON *id = j ? cJSON_GetObjectItemCaseSensitive(j, "id") : NULL;
        const cJSON *act = j ? cJSON_GetObjectItemCaseSensitive(j, "action") : NULL;
        const cJSON *val = j ? cJSON_GetObjectItemCaseSensitive(j, "value") : NULL;
        const cJSON *sv = j ? cJSON_GetObjectItemCaseSensitive(j, "str_val") : NULL;
        bool ok = (cJSON_IsString(id) && cJSON_IsString(act) &&
                   hometouch_web_control_device(id->valuestring, act->valuestring,
                       cJSON_IsNumber(val) ? val->valuedouble : 0.0,
                       cJSON_IsString(sv) ? sv->valuestring : NULL));
        cJSON_Delete(j);
        send_http_json(c->fd, ok ? 200 : 400, ok ? "OK" : "Bad Request",
                       ok ? "{\"ok\":true}" : "{\"ok\":false}");
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/control/alarm") == 0) {
        cJSON *j = cJSON_Parse(body);
        const cJSON *kd = j ? cJSON_GetObjectItemCaseSensitive(j, "kind") : NULL;
        const cJSON *id = j ? cJSON_GetObjectItemCaseSensitive(j, "id") : NULL;
        const cJSON *act = j ? cJSON_GetObjectItemCaseSensitive(j, "action") : NULL;
        bool ok = (cJSON_IsString(kd) && cJSON_IsString(id) && cJSON_IsString(act) &&
                   hometouch_web_control_alarm(kd->valuestring, id->valuestring, act->valuestring));
        cJSON_Delete(j);
        send_http_json(c->fd, ok ? 200 : 400, ok ? "OK" : "Bad Request",
                       ok ? "{\"ok\":true}" : "{\"ok\":false}");
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "GET") == 0 && (strcmp(path, "/api/vct") == 0 || strncmp(path, "/api/vct?", 9) == 0)) {
        int limit = 0, offset = 0, unit_filter = -1;
        int64_t from_ms = 0, to_ms = 0;
        char type_filter[32] = {0};
        const char *q = strchr(path, '?');
        if (q) {
            q++;
            while (*q) {
                const char *amp = strchr(q, '&');
                size_t kvl = amp ? (size_t)(amp - q) : strlen(q);
                char kv[96];
                if (kvl >= sizeof(kv)) kvl = sizeof(kv) - 1;
                memcpy(kv, q, kvl);
                kv[kvl] = '\0';
                char *eq = strchr(kv, '=');
                if (eq) {
                    *eq++ = '\0';
                    if (strcmp(kv, "limit") == 0) limit = (int)strtol(eq, NULL, 10);
                    else if (strcmp(kv, "offset") == 0) offset = (int)strtol(eq, NULL, 10);
                    else if (strcmp(kv, "type") == 0) snprintf(type_filter, sizeof(type_filter), "%s", eq);
                    else if (strcmp(kv, "unit") == 0 && *eq) unit_filter = (int)strtol(eq, NULL, 10);
                    else if (strcmp(kv, "from_ms") == 0) from_ms = (int64_t)strtoll(eq, NULL, 10);
                    else if (strcmp(kv, "to_ms") == 0) to_ms = (int64_t)strtoll(eq, NULL, 10);
                }
                if (!amp) break;
                q = amp + 1;
            }
        }
        char *out = vct_service_get_state_json(limit, offset, type_filter, unit_filter, from_ms, to_ms);
        send_http_json(c->fd, 200, "OK", out ? out : "{\"enabled\":false,\"units\":[],\"events\":[]}");
        free(out);
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/vct/clear") == 0) {
        vct_service_clear_log();
        send_http_json(c->fd, 200, "OK", "{\"ok\":true}");
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/vct/open_lock") == 0) {
        cJSON *j = cJSON_Parse(body);
        const cJSON *ad = j ? cJSON_GetObjectItemCaseSensitive(j, "address") : NULL;
        int addr12 = cJSON_IsNumber(ad) ? (int)ad->valuedouble : -1;
        cJSON_Delete(j);
        char press_cmd[32], rel_cmd[32];
        bool ok = false;
        if (vct_service_get_lock_cmds(addr12, press_cmd, sizeof(press_cmd), rel_cmd, sizeof(rel_cmd))) {
            ok = own_server_inject_own(press_cmd);
            if (ok) {
#ifdef _WIN32
                Sleep(350);
#else
                struct timespec ts = {0, 350000000L};
                nanosleep(&ts, NULL);
#endif
                ok = own_server_inject_own(rel_cmd);
            }
        }
        send_http_json(c->fd, ok ? 200 : 400, ok ? "OK" : "Bad Request",
                       ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"unit not configured with has_lock:true or vct disabled\"}");
        drop_wg_client(c);
        return;
    }

    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/unknown_log") == 0) {
        char ulog[300] = "unknown_frames.log";
        if (g_wg_cfg && g_wg_cfg->unknown_log_path[0]) {
            snprintf(ulog, sizeof(ulog), "%s", g_wg_cfg->unknown_log_path);
        } else if (g_wg_cfg && g_wg_cfg->config_path[0]) {
            snprintf(ulog, sizeof(ulog), "%s", g_wg_cfg->config_path);
            char *sl = strrchr(ulog, '/');
            char *bs = strrchr(ulog, '\\');
            char *sep = (sl && bs) ? (sl > bs ? sl : bs) : (sl ? sl : bs);
            if (sep && (size_t)(ulog + sizeof(ulog) - (sep + 1)) >= sizeof("unknown_frames.log")) {
                snprintf(sep + 1, (size_t)(ulog + sizeof(ulog) - (sep + 1)), "unknown_frames.log");
            } else {
                snprintf(ulog, sizeof(ulog), "unknown_frames.log");
            }
        }
        FILE *uf = fopen(ulog, "rb");
        char *buf = NULL;
        long sz = 0;
        if (uf) {
            fseek(uf, 0, SEEK_END);
            sz = ftell(uf);
            if (sz > 65536) { fseek(uf, sz - 65536, SEEK_SET); sz = 65536; }
            else fseek(uf, 0, SEEK_SET);
            if (sz > 0) {
                buf = (char *)malloc((size_t)sz + 1);
                if (buf) {
                    size_t nr = fread(buf, 1, (size_t)sz, uf);
                    buf[nr] = '\0';
                }
            }
            fclose(uf);
        }
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "path", ulog);
        cJSON_AddStringToObject(o, "content", buf ? buf : "");
        free(buf);
        char *out = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        send_http_json(c->fd, 200, "OK", out ? out : "{}");
        free(out);
        drop_wg_client(c);
        return;
    }

    if ((strcmp(method, "GET") == 0 && (strcmp(path, "/api/deep_log") == 0 || strcmp(path, "/api/deep_ht_log") == 0)) ||
        (strcmp(method, "POST") == 0 && (strcmp(path, "/api/deep_log/clear") == 0 || strcmp(path, "/api/deep_ht_log/clear") == 0))) {
        bool is_ht = (strstr(path, "deep_ht_log") != NULL);
        bool is_clear = (strcmp(method, "POST") == 0);
        const char *fname = is_ht ? "deep_hometouch.log" : "deep_frames.log";
        const char *custom = (g_wg_cfg ? (is_ht ? g_wg_cfg->deep_log_ht_path : g_wg_cfg->deep_log_path) : "");
        char lpath[300];
        if (custom && custom[0]) {
            snprintf(lpath, sizeof(lpath), "%s", custom);
        } else if (g_wg_cfg && g_wg_cfg->config_path[0]) {
            snprintf(lpath, sizeof(lpath), "%s", g_wg_cfg->config_path);
            char *sl = strrchr(lpath, '/');
            char *bs = strrchr(lpath, '\\');
            char *sep = (sl && bs) ? (sl > bs ? sl : bs) : (sl ? sl : bs);
            if (sep && (size_t)(lpath + sizeof(lpath) - (sep + 1)) >= strlen(fname) + 1) {
                snprintf(sep + 1, (size_t)(lpath + sizeof(lpath) - (sep + 1)), "%s", fname);
            } else {
                snprintf(lpath, sizeof(lpath), "%s", fname);
            }
        } else {
            snprintf(lpath, sizeof(lpath), "%s", fname);
        }
        if (is_clear) {
            FILE *cf = fopen(lpath, "wb");
            if (cf) fclose(cf);
            send_http_json(c->fd, 200, "OK", "{\"ok\":true}");
            drop_wg_client(c);
            return;
        }
        FILE *df = fopen(lpath, "rb");
        char *buf = NULL;
        long total_sz = 0;
        if (df) {
            fseek(df, 0, SEEK_END);
            total_sz = ftell(df);
            long read_sz = total_sz > 65536 ? 65536 : total_sz;
            if (total_sz > 65536) fseek(df, total_sz - 65536, SEEK_SET);
            else fseek(df, 0, SEEK_SET);
            if (read_sz > 0) {
                buf = (char *)malloc((size_t)read_sz + 1);
                if (buf) {
                    size_t nr = fread(buf, 1, (size_t)read_sz, df);
                    buf[nr] = '\0';
                }
            }
            fclose(df);
        }
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "path", lpath);
        cJSON_AddNumberToObject(o, "size_bytes", (double)total_sz);
        cJSON_AddStringToObject(o, "content", buf ? buf : "");
        free(buf);
        char *out = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        send_http_json(c->fd, 200, "OK", out ? out : "{}");
        free(out);
        drop_wg_client(c);
        return;
    }

    send_http_json(c->fd, 404, "Not Found", "{\"error\":\"not found\"}");
    drop_wg_client(c);
}

static void process_client_rx(wg_client_t *c) {
    if (c->is_ws) {
        while (c->rx_len >= 2) {
            uint8_t b0 = (uint8_t)c->rx_buf[0];
            uint8_t b1 = (uint8_t)c->rx_buf[1];
            uint8_t op = b0 & 0x0Fu;
            bool masked = (b1 & 0x80u) != 0;
            size_t plen = b1 & 0x7Fu;
            size_t hlen = 2;
            if (plen == 126) {
                if (c->rx_len < 4) return;
                plen = ((size_t)(uint8_t)c->rx_buf[2] << 8) | (uint8_t)c->rx_buf[3];
                hlen = 4;
            } else if (plen == 127) {
                drop_wg_client(c);
                return;
            }
            if (masked) hlen += 4;
            if (c->rx_len < hlen + plen) return;
            if (op == 0x08) {
                drop_wg_client(c);
                return;
            }
            if (op == 0x09) {
                char pong[128];
                size_t cp = plen < sizeof(pong) ? plen : sizeof(pong);
                for (size_t i = 0; i < cp; ++i) {
                    pong[i] = masked ? (char)(c->rx_buf[hlen + i] ^ c->rx_buf[hlen - 4 + (i % 4)]) : c->rx_buf[hlen + i];
                }
                send_ws_frame(c->fd, 0x0A, pong, cp);
            }
            size_t rem = c->rx_len - (hlen + plen);
            if (rem > 0) memmove(c->rx_buf, c->rx_buf + hlen + plen, rem);
            c->rx_len = rem;
        }
        return;
    }

    c->rx_buf[c->rx_len] = '\0';
    char *hdr_end = strstr(c->rx_buf, "\r\n\r\n");
    if (!hdr_end) return;
    size_t hdr_len = (size_t)(hdr_end - c->rx_buf) + 4;

    char cl_str[32] = {0};
    size_t content_len = 0;
    if (extract_http_header(c->rx_buf, "Content-Length", cl_str, sizeof(cl_str))) {
        content_len = (size_t)strtoul(cl_str, NULL, 10);
    }
    if (c->rx_len < hdr_len + content_len) return;

    char method[16] = {0}, path[256] = {0};
    if (sscanf(c->rx_buf, "%15s %255s", method, path) != 2) {
        drop_wg_client(c);
        return;
    }
    char *qmark = strchr(path, '?');
    if (qmark) *qmark = '\0';

    char *body = c->rx_buf + hdr_len;
    body[content_len] = '\0';
    handle_http_request(c, method, path, c->rx_buf, body);
}

#ifdef _WIN32
static DWORD WINAPI web_gui_worker(LPVOID arg)
#else
static void *web_gui_worker(void *arg)
#endif
{
    (void)arg;
    while (g_wg_running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(g_wg_listen, &rfds);
        wg_sock_t max_fd = g_wg_listen;
        for (size_t i = 0; i < WG_MAX_CLIENTS; ++i) {
            if (g_wg_clients[i].used) {
                FD_SET(g_wg_clients[i].fd, &rfds);
                if (g_wg_clients[i].fd > max_fd) max_fd = g_wg_clients[i].fd;
            }
        }
        struct timeval tv = {0, 50000};
        int sr = select((int)(max_fd + 1), &rfds, NULL, NULL, &tv);
        if (sr > 0) {
            if (FD_ISSET(g_wg_listen, &rfds)) {
                struct sockaddr_in peer;
                socklen_t plen = sizeof(peer);
                memset(&peer, 0, sizeof(peer));
                wg_sock_t cfd = accept(g_wg_listen, (struct sockaddr *)&peer, &plen);
                if (cfd != WG_INVALID_SOCK) {
                    int slot = -1;
                    for (int i = 0; i < WG_MAX_CLIENTS; ++i) {
                        if (!g_wg_clients[i].used) { slot = i; break; }
                    }
                    if (slot < 0) {
                        wg_close_sock(cfd);
                    } else {
                        wg_client_t *c = &g_wg_clients[slot];
                        memset(c, 0, sizeof(*c));
                        c->rx_buf = (char *)malloc(WG_RX_CAP + 1);
                        if (!c->rx_buf) {
                            wg_close_sock(cfd);
                        } else {
                            c->used = true;
                            c->fd = cfd;
                            c->rx_cap = WG_RX_CAP;
                            c->is_ha_ingress = (ntohl(peer.sin_addr.s_addr) == 0xAC1E2002u);
                        }
                    }
                }
            }
            for (size_t i = 0; i < WG_MAX_CLIENTS; ++i) {
                wg_client_t *c = &g_wg_clients[i];
                if (!c->used || !FD_ISSET(c->fd, &rfds)) continue;
                if (c->rx_len >= c->rx_cap) {
                    drop_wg_client(c);
                    continue;
                }
#ifdef _WIN32
                int n = recv(c->fd, c->rx_buf + c->rx_len, (int)(c->rx_cap - c->rx_len), 0);
#else
                ssize_t n = recv(c->fd, c->rx_buf + c->rx_len, c->rx_cap - c->rx_len, 0);
#endif
                if (n <= 0) {
                    drop_wg_client(c);
                } else {
                    c->rx_len += (size_t)n;
                    process_client_rx(c);
                }
            }
        }

        /* Flush queued WebSocket frame notifications */
        for (size_t i = 0; i < WG_MAX_CLIENTS; ++i) {
            wg_client_t *c = &g_wg_clients[i];
            if (!c->used || !c->is_ws) continue;
            while (true) {
                char msg[512];
                bool has = false;
                wg_mutex_lock(&g_wg_mutex);
                if (c->ws_count > 0) {
                    safe_copy_str(msg, sizeof(msg), c->ws_q[c->ws_head]);
                    c->ws_head = (c->ws_head + 1) % WG_WS_Q_CAP;
                    c->ws_count--;
                    has = true;
                }
                wg_mutex_unlock(&g_wg_mutex);
                if (!has) break;
                if (!send_ws_frame(c->fd, 0x01, msg, strlen(msg))) {
                    drop_wg_client(c);
                    break;
                }
            }
        }
    }
    return 0;
}

int web_gui_start(gateway_config_t *cfg, const char *bind_ip) {
    if (!cfg || !cfg->web_gui.enabled) return 0;
    g_wg_cfg = cfg;
    safe_copy_str(g_wg_bind_ip, sizeof(g_wg_bind_ip), bind_ip ? bind_ip : "127.0.0.1");
    if (!g_wg_mutex_ready) {
        wg_mutex_init(&g_wg_mutex);
        g_wg_mutex_ready = true;
    }
    memset(g_wg_clients, 0, sizeof(g_wg_clients));
    for (size_t i = 0; i < WG_MAX_CLIENTS; ++i) g_wg_clients[i].fd = WG_INVALID_SOCK;

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;
#endif

    g_wg_listen = socket(AF_INET, SOCK_STREAM, 0);
    if (g_wg_listen == WG_INVALID_SOCK) return 1;
    int opt = 1;
    setsockopt(g_wg_listen, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(cfg->web_gui.port);
    if (strcmp(g_wg_bind_ip, "0.0.0.0") == 0) {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, g_wg_bind_ip, &addr.sin_addr) != 1) {
        wg_close_sock(g_wg_listen);
        g_wg_listen = WG_INVALID_SOCK;
        return 1;
    }
    if (bind(g_wg_listen, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(g_wg_listen, 16) != 0) {
        fprintf(stderr, "[WebGUI] Failed to bind %s:%u\n", g_wg_bind_ip, (unsigned)cfg->web_gui.port);
        wg_close_sock(g_wg_listen);
        g_wg_listen = WG_INVALID_SOCK;
        return 1;
    }

    g_wg_running = true;
    own_server_set_frame_cb(on_own_frame_cb, NULL);

#ifdef _WIN32
    g_wg_thread = CreateThread(NULL, 0, web_gui_worker, NULL, 0, NULL);
    if (!g_wg_thread) {
        g_wg_running = false;
        wg_close_sock(g_wg_listen);
        g_wg_listen = WG_INVALID_SOCK;
        return 1;
    }
    g_wg_thread_started = true;
#else
    {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 1024 * 1024);
        int rc = pthread_create(&g_wg_thread, &attr, web_gui_worker, NULL);
        pthread_attr_destroy(&attr);
        if (rc != 0) {
            g_wg_running = false;
            wg_close_sock(g_wg_listen);
            g_wg_listen = WG_INVALID_SOCK;
            return 1;
        }
    }
    g_wg_thread_started = true;
#endif

    printf("Web GUI Studio listening on http://%s:%u/\n",
           strcmp(g_wg_bind_ip, "0.0.0.0") == 0 ? "127.0.0.1" : g_wg_bind_ip,
           (unsigned)cfg->web_gui.port);
    return 0;
}

void web_gui_stop(void) {
    if (!g_wg_running) return;
    own_server_set_frame_cb(NULL, NULL);
    g_wg_running = false;
#ifdef _WIN32
    if (g_wg_thread_started) {
        WaitForSingleObject(g_wg_thread, 3000);
        CloseHandle(g_wg_thread);
        g_wg_thread_started = false;
    }
#else
    if (g_wg_thread_started) {
        pthread_join(g_wg_thread, NULL);
        g_wg_thread_started = false;
    }
#endif
    for (size_t i = 0; i < WG_MAX_CLIENTS; ++i) drop_wg_client(&g_wg_clients[i]);
    if (g_wg_listen != WG_INVALID_SOCK) {
        wg_close_sock(g_wg_listen);
        g_wg_listen = WG_INVALID_SOCK;
    }
}
