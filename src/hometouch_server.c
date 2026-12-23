#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#include "hometouch_server.h"
#include "vct_service.h"
#include "own_protocol.h"
#include "own_server.h"
#include "cJSON.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/bn.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET ht_sock_t;
#define HT_INVALID_SOCK INVALID_SOCKET
#define ht_close_sock(s) closesocket(s)
typedef CRITICAL_SECTION ht_mutex_t;
#define ht_mutex_init(m) InitializeCriticalSection(m)
#define ht_mutex_lock(m) EnterCriticalSection(m)
#define ht_mutex_unlock(m) LeaveCriticalSection(m)
#define ht_mutex_destroy(m) DeleteCriticalSection(m)
typedef HANDLE ht_thread_t;
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int ht_sock_t;
#define HT_INVALID_SOCK (-1)
#define ht_close_sock(s) close(s)
typedef pthread_mutex_t ht_mutex_t;
static inline void ht_mutex_init(ht_mutex_t *m) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(m, &a);
    pthread_mutexattr_destroy(&a);
}
#define ht_mutex_lock(m) pthread_mutex_lock(m)
#define ht_mutex_unlock(m) pthread_mutex_unlock(m)
#define ht_mutex_destroy(m) pthread_mutex_destroy(m)
typedef pthread_t ht_thread_t;
#endif

#define HT_MAX_CLIENTS     16
#define HT_MAX_SALTS       32
#define HT_CMD_Q_CAP       64
#define HT_WS_OUT_CAP      32
#define HT_RX_CAP          16384

typedef struct {
    bool used;
    ht_sock_t fd;
    SSL *ssl;
    bool is_ws;
    bool ws_authed;
    char ws_salt[32];
    char rx_buf[HT_RX_CAP];
    size_t rx_len;
    char ws_out[HT_WS_OUT_CAP][1024];
    size_t ws_out_head;
    size_t ws_out_tail;
    size_t ws_out_count;
} ht_client_t;

typedef struct {
    char salt[32];
    time_t issued_at;
} ht_salt_entry_t;

static gateway_config_t *g_cfg = NULL;
static char g_bind_ip[64] = "0.0.0.0";
static bool g_verbose = false;
static volatile bool g_ha_ws_connected = false;
static volatile bool g_running = false;
static ht_mutex_t g_mutex;
static bool g_mutex_inited = false;

static ht_thread_t g_srv_thread;
static bool g_srv_thread_started = false;
static ht_thread_t g_mdns_thread;
static bool g_mdns_thread_started = false;
static ht_thread_t g_ha_thread;
static bool g_ha_thread_started = false;
static ht_thread_t g_ha_cmd_thread;
static bool g_ha_cmd_thread_started = false;

#define HA_CMD_Q_CAP 64
typedef struct {
    char path[128];
    char body[512];
    uint64_t due_ms;
} ha_cmd_item_t;
static ha_cmd_item_t g_ha_cmd_q[HA_CMD_Q_CAP];
static size_t g_ha_cmd_head = 0;
static size_t g_ha_cmd_tail = 0;
static size_t g_ha_cmd_count = 0;

static ht_sock_t g_listen_fd = HT_INVALID_SOCK;
static SSL_CTX *g_ssl_ctx = NULL;
static ht_client_t g_clients[HT_MAX_CLIENTS];

static ht_salt_entry_t g_salts[HT_MAX_SALTS];
static size_t g_salt_next = 0;

static char g_cmd_q[HT_CMD_Q_CAP][128];
static size_t g_cmd_head = 0;
static size_t g_cmd_tail = 0;
static size_t g_cmd_count = 0;

#define HT_INIT_POLL_CAP 256
static char g_init_poll_q[HT_INIT_POLL_CAP][64];
static size_t g_init_poll_head = 0, g_init_poll_tail = 0, g_init_poll_count = 0;
static long long g_init_poll_next_ms = 0;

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

static void push_init_poll_locked(const char *own_frame) {
    if (!own_frame || !*own_frame) return;
    if (g_init_poll_count < HT_INIT_POLL_CAP) {
        safe_copy(g_init_poll_q[g_init_poll_tail], sizeof(g_init_poll_q[g_init_poll_tail]), own_frame);
        g_init_poll_tail = (g_init_poll_tail + 1) % HT_INIT_POLL_CAP;
        g_init_poll_count++;
    }
}

static uint64_t ha_now_ms(void);

static bool alarm_pin_matches(const char *configured, const char *input) {
    if (!configured || configured[0] == '\0') return true;
    if (!input) input = "";
    const char *p = configured;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == ';') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t' && *p != ',' && *p != ';') p++;
        size_t len = (size_t)(p - start);
        if (len > 0 && strlen(input) == len && strncmp(start, input, len) == 0) {
            return true;
        }
    }
    return false;
}

static int ci_strcmp(const char *a, const char *b) {
    if (!a || !b) return (a == b) ? 0 : (a ? 1 : -1);
    while (*a && *b) {
        int da = tolower((unsigned char)*a);
        int db = tolower((unsigned char)*b);
        if (da != db) return da - db;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static const char *ci_strstr(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return hay;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return p;
    }
    return NULL;
}

static void generate_salt_hex(char out[17]) {
    uint8_t rnd[8];
    if (RAND_bytes(rnd, sizeof(rnd)) != 1) {
        uint64_t t = (uint64_t)time(NULL) ^ (uint64_t)(uintptr_t)out;
        memcpy(rnd, &t, sizeof(rnd));
    }
    static const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < 8; ++i) {
        out[i * 2] = hex[(rnd[i] >> 4) & 0xF];
        out[i * 2 + 1] = hex[rnd[i] & 0xF];
    }
    out[16] = '\0';
}

static void compute_salted_sha256(const char *code, const char *salt, char out_hex[65]) {
    unsigned char digest[SHA256_DIGEST_LENGTH];
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) {
        out_hex[0] = '\0';
        return;
    }
    EVP_DigestInit_ex(ctx, EVP_sha256(), NULL);
    if (code && *code) EVP_DigestUpdate(ctx, code, strlen(code));
    if (salt && *salt) EVP_DigestUpdate(ctx, salt, strlen(salt));
    unsigned int dlen = 0;
    EVP_DigestFinal_ex(ctx, digest, &dlen);
    EVP_MD_CTX_free(ctx);

    static const char hex[] = "0123456789abcdef";
    for (unsigned int i = 0; i < dlen && i < 32; ++i) {
        out_hex[i * 2] = hex[(digest[i] >> 4) & 0xF];
        out_hex[i * 2 + 1] = hex[digest[i] & 0xF];
    }
    out_hex[64] = '\0';
}

static void record_salt_locked(const char *salt) {
    safe_copy(g_salts[g_salt_next].salt, sizeof(g_salts[g_salt_next].salt), salt);
    g_salts[g_salt_next].issued_at = time(NULL);
    g_salt_next = (g_salt_next + 1) % HT_MAX_SALTS;
}

static bool verify_salted_hash(const char *provided_hex) {
    if (!g_cfg || !provided_hex || strlen(provided_hex) != 64) return false;
    time_t now = time(NULL);
    bool ok = false;
    ht_mutex_lock(&g_mutex);
    for (size_t i = 0; i < HT_MAX_SALTS; ++i) {
        if (g_salts[i].salt[0] == '\0') continue;
        if (now - g_salts[i].issued_at > 600) continue;
        char expected[65];
        compute_salted_sha256(g_cfg->ht.installer_code, g_salts[i].salt, expected);
        if (ci_strcmp(expected, provided_hex) == 0) {
            ok = true;
            break;
        }
    }
    ht_mutex_unlock(&g_mutex);
    return ok;
}

static void push_own_cmd(const char *own_frame) {
    if (!own_frame || !*own_frame) return;
    ht_mutex_lock(&g_mutex);
    if (g_cmd_count < HT_CMD_Q_CAP) {
        safe_copy(g_cmd_q[g_cmd_tail], sizeof(g_cmd_q[g_cmd_tail]), own_frame);
        g_cmd_tail = (g_cmd_tail + 1) % HT_CMD_Q_CAP;
        g_cmd_count++;
    }
    ht_mutex_unlock(&g_mutex);
}

bool hometouch_pop_own_cmd(char *out, size_t cap) {
    if (!g_mutex_inited || !out || cap == 0) return false;
    bool got = false;
    ht_mutex_lock(&g_mutex);
    if (g_cmd_count > 0) {
        safe_copy(out, cap, g_cmd_q[g_cmd_head]);
        g_cmd_head = (g_cmd_head + 1) % HT_CMD_Q_CAP;
        g_cmd_count--;
        got = true;
    } else if (g_init_poll_count > 0) {
        long long now = (long long)ha_now_ms();
        if (now >= g_init_poll_next_ms) {
            safe_copy(out, cap, g_init_poll_q[g_init_poll_head]);
            g_init_poll_head = (g_init_poll_head + 1) % HT_INIT_POLL_CAP;
            g_init_poll_count--;
            g_init_poll_next_ms = now + 250LL;
            got = true;
        }
    }
    ht_mutex_unlock(&g_mutex);
    return got;
}

static void queue_ws_broadcast_locked(const char *json_text) {
    if (!json_text) return;
    for (size_t i = 0; i < HT_MAX_CLIENTS; ++i) {
        ht_client_t *c = &g_clients[i];
        if (!c->used || !c->is_ws || !c->ws_authed) continue;
        if (c->ws_out_count < HT_WS_OUT_CAP) {
            safe_copy(c->ws_out[c->ws_out_tail], sizeof(c->ws_out[c->ws_out_tail]), json_text);
            c->ws_out_tail = (c->ws_out_tail + 1) % HT_WS_OUT_CAP;
            c->ws_out_count++;
        }
    }
}

static ht_device_t *find_device_by_id_locked(const char *id) {
    if (!g_cfg || !id || !*id) return NULL;
    for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
        if (strcmp(g_cfg->ht.devices[i].id, id) == 0) {
            return &g_cfg->ht.devices[i];
        }
    }
    return NULL;
}

static bool scs_addr_equal(const char *a, const char *b) {
    if (!a || !b) return false;
    if (strcmp(a, b) == 0) return true;
    char *ea = NULL;
    char *eb = NULL;
    long va = strtol(a, &ea, 10);
    long vb = strtol(b, &eb, 10);
    if (*a && *b && *ea == '\0' && *eb == '\0') {
        return va == vb;
    }
    return false;
}

static cJSON *build_sender_obj(const char *sys_name, const char *mod_id) {
    cJSON *sender = cJSON_CreateObject();
    cJSON_AddStringToObject(sender, "addressType", "addressLocation");
    cJSON *plant = cJSON_AddObjectToObject(sender, "plant");
    cJSON_AddStringToObject(plant, "id", g_cfg->ht.device_id);
    cJSON_AddStringToObject(plant, "name", "");
    if (mod_id && *mod_id) {
        const char *key = (strcmp(sys_name, "security") == 0) ? "coal" : "module";
        cJSON *mod = cJSON_AddObjectToObject(plant, key);
        cJSON_AddStringToObject(mod, "id", mod_id);
        cJSON_AddStringToObject(mod, "name", "");
    }
    cJSON_AddStringToObject(sender, "system", sys_name);
    return sender;
}

static cJSON *build_player_info_play(const ht_device_t *d) {
    cJSON *ip = cJSON_CreateObject();
    cJSON_AddStringToObject(ip, "track", d->player_track);
    cJSON_AddStringToObject(ip, "artist", d->player_artist);
    cJSON_AddStringToObject(ip, "album", d->player_album);
    cJSON_AddStringToObject(ip, "radio", d->player_radio);
    return ip;
}

static void broadcast_device_event_locked(const ht_device_t *d, const char *method) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "jsonrpc", "2.0");
    cJSON_AddStringToObject(root, "method", method);
    cJSON *params = cJSON_AddObjectToObject(root, "params");
    cJSON_AddStringToObject(params, "version", "1.0");
    cJSON *mods = cJSON_AddArrayToObject(params, "modules");
    cJSON *p = cJSON_CreateObject();
    if (strcmp(d->device, "light") == 0) {
        cJSON_AddItemToObject(p, "sender", build_sender_obj("light", d->id));
        cJSON_AddStringToObject(p, "status", d->is_on ? "on" : "off");
        if (ci_strstr(d->type, "Dimmer") != NULL) {
            cJSON_AddNumberToObject(p, "level", d->level);
        }
    } else if (strcmp(d->device, "automation") == 0) {
        cJSON_AddItemToObject(p, "sender", build_sender_obj("automation", d->id));
        cJSON_AddStringToObject(p, "action", d->action);
    } else if (strcmp(d->device, "thermostat") == 0) {
        cJSON_AddItemToObject(p, "sender", build_sender_obj("thermoregulation", d->id));
        if (strcmp(method, "thermostat.onMeasure") == 0) {
            cJSON *m = cJSON_AddObjectToObject(p, "measure");
            cJSON_AddStringToObject(m, "unit", "C");
            cJSON_AddNumberToObject(m, "value", d->temp_c);
        } else if (strcmp(method, "thermostat.onSetPoint") == 0) {
            cJSON *sp = cJSON_AddObjectToObject(p, "setPoint");
            cJSON_AddStringToObject(sp, "unit", "C");
            cJSON_AddNumberToObject(sp, "value", d->setpoint_c);
        } else if (strcmp(method, "thermostat.onActiveFunction") == 0) {
            cJSON_AddStringToObject(p, "activeFunction", d->active_function[0] ? d->active_function : "none");
        } else {
            cJSON_AddStringToObject(p, "mode", d->mode);
            cJSON_AddStringToObject(p, "function", d->function);
        }
    } else if (strcmp(d->device, "player") == 0) {
        cJSON_AddItemToObject(p, "sender", build_sender_obj("multimedia", d->id));
        if (strcmp(method, "player.onStatus") == 0) {
            cJSON_AddStringToObject(p, "status", d->player_status[0] ? d->player_status : "stop");
        } else if (strcmp(method, "player.onVolume") == 0) {
            cJSON_AddNumberToObject(p, "volume", d->level);
        } else if (strcmp(method, "player.onMute") == 0) {
            cJSON_AddBoolToObject(p, "mute", d->player_mute ? 1 : 0);
        } else if (strcmp(method, "player.onSource") == 0) {
            cJSON_AddStringToObject(p, "source", d->player_source[0] ? d->player_source : "library");
        } else if (strcmp(method, "player.onInfoPlay") == 0) {
            cJSON_AddItemToObject(p, "infoPlay", build_player_info_play(d));
        } else {
            cJSON_AddStringToObject(p, "status", d->player_status[0] ? d->player_status : "stop");
            cJSON_AddNumberToObject(p, "volume", d->level);
            cJSON_AddBoolToObject(p, "mute", d->player_mute ? 1 : 0);
            cJSON_AddStringToObject(p, "source", d->player_source[0] ? d->player_source : "library");
            cJSON_AddItemToObject(p, "infoPlay", build_player_info_play(d));
        }
    }
    cJSON_AddItemToArray(mods, p);
    char *txt = cJSON_PrintUnformatted(root);
    if (txt) {
        queue_ws_broadcast_locked(txt);
        cJSON_free(txt);
    }
    cJSON_Delete(root);
}

static void broadcast_alarm_sensor_locked(const ht_alarm_sensor_t *sn) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "jsonrpc", "2.0");
    cJSON_AddStringToObject(root, "method", "sensor.onSync");
    cJSON *params = cJSON_AddObjectToObject(root, "params");
    cJSON_AddStringToObject(params, "version", "1.0");
    cJSON *mods = cJSON_AddArrayToObject(params, "modules");
    cJSON *p = cJSON_CreateObject();
    cJSON_AddItemToObject(p, "sender", build_sender_obj("security", sn->id));
    cJSON_AddStringToObject(p, "status", sn->status);
    cJSON_AddBoolToObject(p, "bypass", sn->bypassed ? 1 : 0);
    cJSON_AddItemToArray(mods, p);
    char *txt = cJSON_PrintUnformatted(root);
    if (txt) {
        queue_ws_broadcast_locked(txt);
        cJSON_free(txt);
    }
    cJSON_Delete(root);
}

static void broadcast_alarm_partition_locked(const ht_alarm_partition_t *pt) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "jsonrpc", "2.0");
    cJSON_AddStringToObject(root, "method", "partition.onSync");
    cJSON *params = cJSON_AddObjectToObject(root, "params");
    cJSON_AddStringToObject(params, "version", "1.0");
    cJSON *mods = cJSON_AddArrayToObject(params, "modules");
    cJSON *p = cJSON_CreateObject();
    cJSON_AddItemToObject(p, "sender", build_sender_obj("security", pt->id));
    cJSON_AddStringToObject(p, "status", pt->status);
    cJSON_AddBoolToObject(p, "alarmed", pt->alarmed ? 1 : 0);
    cJSON_AddItemToArray(mods, p);
    char *txt = cJSON_PrintUnformatted(root);
    if (txt) {
        queue_ws_broadcast_locked(txt);
        cJSON_free(txt);
    }
    cJSON_Delete(root);
}

static void broadcast_alarm_central_locked(void) {
    if (!g_cfg->ht.alarm.enabled) return;
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "jsonrpc", "2.0");
    cJSON_AddStringToObject(root, "method", "centralUnit.onSync");
    cJSON *params = cJSON_AddObjectToObject(root, "params");
    cJSON_AddStringToObject(params, "version", "1.0");
    cJSON *mods = cJSON_AddArrayToObject(params, "modules");
    cJSON *p = cJSON_CreateObject();
    cJSON_AddItemToObject(p, "sender", build_sender_obj("security", g_cfg->ht.alarm.id));
    cJSON_AddStringToObject(p, "status", g_cfg->ht.alarm.armed ? "armed" : "disarmed");
    cJSON_AddBoolToObject(p, "alarmed", g_cfg->ht.alarm.alarmed ? 1 : 0);
    cJSON *scenes = cJSON_AddArrayToObject(p, "scenes");
    (void)scenes;
    cJSON_AddItemToArray(mods, p);
    char *txt = cJSON_PrintUnformatted(root);
    if (txt) {
        queue_ws_broadcast_locked(txt);
        cJSON_free(txt);
    }
    cJSON_Delete(root);
}

static bool parse_scs_temp(const char *s, double *out) {
    if (!s || strlen(s) != 4) return false;
    int sign = (s[0] == '1') ? -1 : 1;
    int tenths = (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    if (s[1] < '0' || s[1] > '9' || s[2] < '0' || s[2] > '9' || s[3] < '0' || s[3] > '9') return false;
    *out = sign * (tenths / 10.0);
    return true;
}

void hometouch_on_own_event(const char *own_frame) {
    if (!own_frame) return;
    own_frame_t parsed;
    if (!own_parse_frame(own_frame, &parsed)) return;

    if (parsed.who == 6 || parsed.who == 8) {
        vct_service_on_own_event(&parsed, own_frame);
        return;
    }
    if (!g_running || !g_cfg) return;

    int what_val = (parsed.what[0] != '\0') ? (int)strtol(parsed.what, NULL, 10) : -1;
    bool is_cmd = (parsed.type == OWN_TYPE_CMD);
    bool is_dim = (parsed.type == OWN_TYPE_DIM_WRITE || parsed.type == OWN_TYPE_DIM_REQ);

    ht_mutex_lock(&g_mutex);
    for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
        ht_device_t *d = &g_cfg->ht.devices[i];
        if (!scs_addr_equal(d->address, parsed.where)) continue;

        if (parsed.who == 1 && strcmp(d->device, "light") == 0 && is_cmd && what_val >= 0) {
            if (what_val == 0) {
                d->is_on = false;
                d->level = 0;
                broadcast_device_event_locked(d, "light.onSync");
            } else if (what_val == 1) {
                d->is_on = true;
                if (d->level == 0) d->level = 100;
                broadcast_device_event_locked(d, "light.onSync");
            } else if (what_val >= 2 && what_val <= 10) {
                d->is_on = true;
                d->level = what_val * 10;
                broadcast_device_event_locked(d, "light.onSync");
            }
        } else if (parsed.who == 1 && strcmp(d->device, "light") == 0 && is_dim && parsed.dim == 1 && parsed.val_count >= 1) {
            int raw_lv = (int)strtol(parsed.values[0], NULL, 10);
            int lv = (raw_lv >= 100) ? (raw_lv - 100) : raw_lv;
            if (lv < 0) lv = 0;
            if (lv > 100) lv = 100;
            d->level = lv;
            d->is_on = (lv > 0);
            broadcast_device_event_locked(d, "light.onSync");
        } else if (parsed.who == 2 && strcmp(d->device, "automation") == 0 && is_cmd && what_val >= 0) {
            if (what_val == 0) safe_copy(d->action, sizeof(d->action), "stop");
            else if (what_val == 1) safe_copy(d->action, sizeof(d->action), "up");
            else if (what_val == 2) safe_copy(d->action, sizeof(d->action), "down");
            else continue;
            broadcast_device_event_locked(d, "automation.onAction");
        } else if (parsed.who == 4 && strcmp(d->device, "thermostat") == 0) {
            if (is_dim && parsed.dim == 0 && parsed.val_count >= 1) {
                double t = 0.0;
                if (parse_scs_temp(parsed.values[0], &t)) {
                    d->temp_c = t;
                    broadcast_device_event_locked(d, "thermostat.onMeasure");
                }
            } else if (is_dim && (parsed.dim == 12 || parsed.dim == 14) && parsed.val_count >= 1) {
                double sp = 0.0;
                if (parse_scs_temp(parsed.values[0], &sp)) {
                    d->setpoint_c = sp;
                    broadcast_device_event_locked(d, "thermostat.onSetPoint");
                }
            } else if (is_cmd && what_val >= 0) {
                if (what_val == 1) safe_copy(d->function, sizeof(d->function), "heating");
                else if (what_val == 2) safe_copy(d->function, sizeof(d->function), "cooling");
                else if (what_val == 303) safe_copy(d->mode, sizeof(d->mode), "off");
                else if (what_val == 102 || what_val == 202 || what_val == 302) safe_copy(d->mode, sizeof(d->mode), "antifreeze");
                else if (what_val == 110 || what_val == 210 || what_val == 310) safe_copy(d->mode, sizeof(d->mode), "manual");
                else if (what_val >= 111 && what_val <= 311) safe_copy(d->mode, sizeof(d->mode), "auto");
                broadcast_device_event_locked(d, "thermostat.onMode");
            }
        } else if (parsed.who == 18 && strcmp(d->device, "energy") == 0 && is_dim && parsed.val_count >= 1) {
            double val = strtod(parsed.values[0], NULL);
            if (parsed.dim == 113) d->power_w = val;
            else if (parsed.dim == 51) d->energy_total_wh = val;
            else if (parsed.dim == 53) d->energy_month_wh = val;
            else if (parsed.dim == 54) d->energy_day_wh = val;
        }
    }
    ht_mutex_unlock(&g_mutex);
}

static const char *extract_receiver_module_id(const cJSON *params) {
    const cJSON *obj = cJSON_IsArray(params) ? cJSON_GetArrayItem(params, 0) : params;
    if (!cJSON_IsObject(obj)) return NULL;
    const cJSON *recv = cJSON_GetObjectItemCaseSensitive(obj, "receiver");
    if (!recv) {
        const cJSON *mods = cJSON_GetObjectItemCaseSensitive(obj, "modules");
        const cJSON *m0 = cJSON_IsArray(mods) ? cJSON_GetArrayItem(mods, 0) : NULL;
        recv = cJSON_IsObject(m0) ? cJSON_GetObjectItemCaseSensitive(m0, "receiver") : NULL;
    }
    if (!recv) return NULL;
    const cJSON *al = cJSON_GetObjectItemCaseSensitive(recv, "addressLocation");
    const cJSON *plant = cJSON_GetObjectItemCaseSensitive(al ? al : recv, "plant");
    const cJSON *mod = cJSON_GetObjectItemCaseSensitive(plant, "module");
    if (!mod) {
        const cJSON *coal = cJSON_GetObjectItemCaseSensitive(plant, "coal");
        mod = cJSON_GetObjectItemCaseSensitive(coal, "module");
        if (!mod) mod = coal;
    }
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(mod, "id");
    return cJSON_IsString(id) ? id->valuestring : NULL;
}

static const cJSON *first_param_obj(const cJSON *params) {
    if (cJSON_IsArray(params)) return cJSON_GetArrayItem(params, 0);
    if (cJSON_IsObject(params)) return params;
    return NULL;
}

static cJSON *make_rpc_result(const char *id_str, cJSON *result) {
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddStringToObject(resp, "id", id_str ? id_str : "1");
    cJSON_AddStringToObject(resp, "jsonrpc", "2.0");
    cJSON_AddItemToObject(resp, "result", result);
    return resp;
}

static cJSON *make_rpc_error(const char *id_str, int code, const char *msg) {
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddStringToObject(resp, "id", id_str ? id_str : "1");
    cJSON_AddStringToObject(resp, "jsonrpc", "2.0");
    cJSON *err = cJSON_AddObjectToObject(resp, "error");
    cJSON_AddNumberToObject(err, "code", code);
    cJSON_AddStringToObject(err, "message", msg);
    return resp;
}

static bool ssl_write_all(SSL *ssl, const char *buf, size_t len);

static bool parse_ha_url(const char *url, char *host, size_t hcap, uint16_t *port, bool *use_tls) {
    if (!url || !*url) return false;
    *use_tls = false;
    const char *p = url;
    if (strncmp(p, "https://", 8) == 0) {
        *use_tls = true;
        *port = 443;
        p += 8;
    } else if (strncmp(p, "http://", 7) == 0) {
        *port = 80;
        p += 7;
    } else {
        return false;
    }
    const char *slash = strchr(p, '/');
    const char *colon = strchr(p, ':');
    if (colon && (!slash || colon < slash)) {
        size_t hlen = (size_t)(colon - p);
        if (hlen >= hcap) hlen = hcap - 1;
        memcpy(host, p, hlen);
        host[hlen] = '\0';
        *port = (uint16_t)strtol(colon + 1, NULL, 10);
    } else {
        size_t hlen = slash ? (size_t)(slash - p) : strlen(p);
        if (hlen >= hcap) hlen = hcap - 1;
        memcpy(host, p, hlen);
        host[hlen] = '\0';
    }
    return host[0] != '\0';
}

static char *ha_http_request(const char *method, const char *path, const char *body) {
    if (!g_cfg || g_cfg->ha.url[0] == '\0' || g_cfg->ha.token[0] == '\0') return NULL;
    char host[128] = {0};
    uint16_t port = 80;
    bool use_tls = false;
    if (!parse_ha_url(g_cfg->ha.url, host, sizeof(host), &port, &use_tls)) return NULL;

    ht_sock_t sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == HT_INVALID_SOCK) return NULL;
#ifdef _WIN32
    DWORD tmo = 3000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tmo, sizeof(tmo));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tmo, sizeof(tmo));
#else
    struct timeval tv = {3, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) {
        ht_close_sock(sock);
        return NULL;
    }
    if (connect(sock, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        ht_close_sock(sock);
        return NULL;
    }

    SSL *ssl = NULL;
    SSL_CTX *ctx = NULL;
    if (use_tls) {
        ctx = SSL_CTX_new(TLS_client_method());
        ssl = ctx ? SSL_new(ctx) : NULL;
        if (!ssl) {
            if (ctx) SSL_CTX_free(ctx);
            ht_close_sock(sock);
            return NULL;
        }
        SSL_set_fd(ssl, (int)sock);
        if (SSL_connect(ssl) <= 0) {
            SSL_free(ssl);
            SSL_CTX_free(ctx);
            ht_close_sock(sock);
            return NULL;
        }
    }

    char req[2048];
    size_t blen = body ? strlen(body) : 0;
    int rlen = snprintf(req, sizeof(req),
                        "%s %s HTTP/1.1\r\n"
                        "Host: %s:%u\r\n"
                        "Authorization: Bearer %s\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: %zu\r\n"
                        "Connection: close\r\n\r\n",
                        method, path, host, (unsigned)port, g_cfg->ha.token, blen);
    if (rlen > 0) {
        if (ssl) {
            ssl_write_all(ssl, req, (size_t)rlen);
            if (blen > 0) ssl_write_all(ssl, body, blen);
        } else {
            send(sock, req, (int)rlen, 0);
            if (blen > 0) send(sock, body, (int)blen, 0);
        }
    }

    size_t cap = 65536, len = 0;
    char *buf = (char *)malloc(cap);
    if (buf) {
        for (;;) {
            if (len + 4096 >= cap) {
                if (cap >= 1048576) break;
                cap *= 2;
                char *nb = (char *)realloc(buf, cap);
                if (!nb) break;
                buf = nb;
            }
            int n = ssl ? SSL_read(ssl, buf + len, 4096) : recv(sock, buf + len, 4096, 0);
            if (n <= 0) break;
            len += (size_t)n;
        }
        buf[len] = '\0';
    }

    if (ssl) {
        SSL_shutdown(ssl);
        SSL_free(ssl);
        SSL_CTX_free(ctx);
    }
    ht_close_sock(sock);
    if (!buf) return NULL;
    char *sep = strstr(buf, "\r\n\r\n");
    if (!sep) {
        free(buf);
        return NULL;
    }
    char *out = (char *)malloc(strlen(sep + 4) + 1);
    if (out) strcpy(out, sep + 4);
    free(buf);
    return out;
}

static uint64_t ha_now_ms(void) {
#ifdef _WIN32
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

static void ha_post_async_delayed(const char *path, const char *body, uint32_t delay_ms) {
    if (!path || !*path) return;
    uint64_t due = ha_now_ms() + (uint64_t)delay_ms;
    ht_mutex_lock(&g_mutex);
    if (g_ha_cmd_count < HA_CMD_Q_CAP) {
        size_t idx = (g_ha_cmd_head + g_ha_cmd_count) % HA_CMD_Q_CAP;
        safe_copy(g_ha_cmd_q[idx].path, sizeof(g_ha_cmd_q[idx].path), path);
        safe_copy(g_ha_cmd_q[idx].body, sizeof(g_ha_cmd_q[idx].body), body ? body : "{}");
        g_ha_cmd_q[idx].due_ms = due;
        g_ha_cmd_tail = (g_ha_cmd_tail + 1) % HA_CMD_Q_CAP;
        g_ha_cmd_count++;
    }
    ht_mutex_unlock(&g_mutex);
}

static void ha_post_async(const char *path, const char *body) {
    ha_post_async_delayed(path, body, 0);
}

#ifdef _WIN32
static DWORD WINAPI ha_cmd_worker(LPVOID arg) {
#else
static void *ha_cmd_worker(void *arg) {
#endif
    (void)arg;
    while (g_running) {
        ha_cmd_item_t item;
        bool has_item = false;
        uint64_t now = ha_now_ms();
        ht_mutex_lock(&g_mutex);
        for (size_t k = 0; k < g_ha_cmd_count; ++k) {
            size_t idx = (g_ha_cmd_head + k) % HA_CMD_Q_CAP;
            if (g_ha_cmd_q[idx].due_ms <= now) {
                item = g_ha_cmd_q[idx];
                for (size_t j = k; j + 1 < g_ha_cmd_count; ++j) {
                    size_t dst = (g_ha_cmd_head + j) % HA_CMD_Q_CAP;
                    size_t src = (g_ha_cmd_head + j + 1) % HA_CMD_Q_CAP;
                    g_ha_cmd_q[dst] = g_ha_cmd_q[src];
                }
                g_ha_cmd_count--;
                g_ha_cmd_tail = (g_ha_cmd_head + g_ha_cmd_count) % HA_CMD_Q_CAP;
                has_item = true;
                break;
            }
        }
        ht_mutex_unlock(&g_mutex);
        if (has_item) {
            char *rsp = ha_http_request("POST", item.path, item.body);
            if (g_verbose) {
                printf("[HomeAssistant] POST %s -> rsp=%.120s\n", item.path, rsp ? rsp : "NULL");
                fflush(stdout);
            }
            free(rsp);
        } else {
#ifdef _WIN32
            Sleep(15);
#else
            struct timespec ts = {0, 15000000L};
            nanosleep(&ts, NULL);
#endif
        }
    }
    return 0;
}

static void ha_call_climate_service(const char *entity_id, const char *service, const char *key, double num_val, const char *str_val) {
    if (!entity_id || !*entity_id) return;
    char path[128];
    snprintf(path, sizeof(path), "/api/services/climate/%s", service);
    cJSON *body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, "entity_id", entity_id);
    if (str_val) cJSON_AddStringToObject(body, key, str_val);
    else cJSON_AddNumberToObject(body, key, num_val);
    char *txt = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (txt) {
        ha_post_async(path, txt);
        if (strcmp(service, "media_play") == 0 ||
            strcmp(service, "media_next_track") == 0 ||
            strcmp(service, "media_previous_track") == 0) {
            char ubody[160];
            snprintf(ubody, sizeof(ubody), "{\"entity_id\":\"%s\"}", entity_id);
            ha_post_async_delayed("/api/services/homeassistant/update_entity", ubody, 1500);
        }
        cJSON_free(txt);
    }
}

static void ha_apply_climate_item_locked(const cJSON *item) {
    const cJSON *eid_j = cJSON_GetObjectItemCaseSensitive(item, "entity_id");
    const cJSON *st_j = cJSON_GetObjectItemCaseSensitive(item, "state");
    if (!cJSON_IsString(eid_j) || !cJSON_IsString(st_j)) return;
    const char *eid = eid_j->valuestring;
    const char *st = st_j->valuestring;
    const cJSON *attrs = cJSON_GetObjectItemCaseSensitive(item, "attributes");

    for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
        ht_device_t *d = &g_cfg->ht.devices[i];
        if (strcmp(d->device, "thermostat") != 0 || d->ha_entity[0] == '\0') continue;
        if (strcmp(d->ha_entity, eid) != 0) continue;

        char new_act[16];
        safe_copy(new_act, sizeof(new_act), "none");
        if (strcmp(d->mode, "manual") != 0) {
            safe_copy(d->mode, sizeof(d->mode), "manual");
            broadcast_device_event_locked(d, "thermostat.onMode");
        }
        if (cJSON_IsObject(attrs)) {
            const cJSON *ha_act = cJSON_GetObjectItemCaseSensitive(attrs, "hvac_action");
            if (cJSON_IsString(ha_act)) {
                if (strcmp(ha_act->valuestring, "heating") == 0) safe_copy(new_act, sizeof(new_act), "heating");
                else if (strcmp(ha_act->valuestring, "cooling") == 0) safe_copy(new_act, sizeof(new_act), "cooling");
            }
            if (strcmp(d->active_function, new_act) != 0) {
                safe_copy(d->active_function, sizeof(d->active_function), new_act);
                if (strcmp(new_act, "heating") == 0 || strcmp(new_act, "cooling") == 0) {
                    safe_copy(d->function, sizeof(d->function), new_act);
                }
                broadcast_device_event_locked(d, "thermostat.onActiveFunction");
            }
            const cJSON *cur = cJSON_GetObjectItemCaseSensitive(attrs, "current_temperature");
            if (cJSON_IsNumber(cur) && fabs(cur->valuedouble - d->temp_c) >= 0.05) {
                d->temp_c = cur->valuedouble;
                broadcast_device_event_locked(d, "thermostat.onMeasure");
            }
            const cJSON *sp = cJSON_GetObjectItemCaseSensitive(attrs, "temperature");
            if (cJSON_IsNumber(sp) && fabs(sp->valuedouble - d->setpoint_c) >= 0.05) {
                d->setpoint_c = sp->valuedouble;
                broadcast_device_event_locked(d, "thermostat.onSetPoint");
            }
        }
        (void)st;
    }
}

static void map_ha_player_source(const char *src, char *out, size_t cap) {
    if (!src || !*src) {
        safe_copy(out, cap, "library");
        return;
    }
    if (ci_strstr(src, "spotify")) safe_copy(out, cap, "spotify");
    else if (ci_strstr(src, "deezer")) safe_copy(out, cap, "deezer");
    else if (ci_strstr(src, "napster")) safe_copy(out, cap, "napster");
    else if (ci_strstr(src, "bluetooth") || ci_strcmp(src, "bt") == 0) safe_copy(out, cap, "bluetooth");
    else if (ci_strstr(src, "line") || ci_strstr(src, "aux") || ci_strstr(src, "hdmi") || ci_strcmp(src, "tv") == 0) safe_copy(out, cap, "line-in");
    else if (ci_strstr(src, "radio") || ci_strstr(src, "tunein")) safe_copy(out, cap, "webradio");
    else if (ci_strstr(src, "mobile") || ci_strstr(src, "phone") || ci_strstr(src, "airplay") || ci_strstr(src, "cast")) safe_copy(out, cap, "mobile");
    else safe_copy(out, cap, "library");
}

static void ha_apply_player_item_locked(const cJSON *item) {
    const cJSON *eid_j = cJSON_GetObjectItemCaseSensitive(item, "entity_id");
    const cJSON *st_j = cJSON_GetObjectItemCaseSensitive(item, "state");
    if (!cJSON_IsString(eid_j) || !cJSON_IsString(st_j)) return;
    const char *eid = eid_j->valuestring;
    const char *st = st_j->valuestring;
    const cJSON *attrs = cJSON_GetObjectItemCaseSensitive(item, "attributes");

    for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
        ht_device_t *d = &g_cfg->ht.devices[i];
        if (strcmp(d->device, "player") != 0 || d->ha_entity[0] == '\0') continue;
        if (strcmp(d->ha_entity, eid) != 0) continue;

        char new_st[16];
        if (strcmp(st, "playing") == 0) safe_copy(new_st, sizeof(new_st), "play");
        else if (strcmp(st, "paused") == 0) safe_copy(new_st, sizeof(new_st), "pause");
        else safe_copy(new_st, sizeof(new_st), "stop");

        if (strcmp(d->player_status, new_st) != 0) {
            safe_copy(d->player_status, sizeof(d->player_status), new_st);
            broadcast_device_event_locked(d, "player.onStatus");
        }

        if (cJSON_IsObject(attrs)) {
            const cJSON *vl = cJSON_GetObjectItemCaseSensitive(attrs, "volume_level");
            if (cJSON_IsNumber(vl)) {
                int vol = (int)(vl->valuedouble * 100.0 + 0.5);
                if (vol < 0) vol = 0;
                if (vol > 100) vol = 100;
                if (d->level != vol) {
                    d->level = vol;
                    broadcast_device_event_locked(d, "player.onVolume");
                }
            }
            const cJSON *mt = cJSON_GetObjectItemCaseSensitive(attrs, "is_volume_muted");
            if (cJSON_IsBool(mt)) {
                bool muted = cJSON_IsTrue(mt);
                if (d->player_mute != muted) {
                    d->player_mute = muted;
                    broadcast_device_event_locked(d, "player.onMute");
                }
            }
            const cJSON *src_j = cJSON_GetObjectItemCaseSensitive(attrs, "app_name");
            if (!cJSON_IsString(src_j) || src_j->valuestring[0] == '\0') {
                src_j = cJSON_GetObjectItemCaseSensitive(attrs, "source");
            }
            char new_src[24];
            map_ha_player_source(cJSON_IsString(src_j) ? src_j->valuestring : "", new_src, sizeof(new_src));
            if (strcmp(d->player_source, new_src) != 0) {
                safe_copy(d->player_source, sizeof(d->player_source), new_src);
                broadcast_device_event_locked(d, "player.onSource");
            }

            const cJSON *tr_j = cJSON_GetObjectItemCaseSensitive(attrs, "media_title");
            const cJSON *ar_j = cJSON_GetObjectItemCaseSensitive(attrs, "media_artist");
            const cJSON *al_j = cJSON_GetObjectItemCaseSensitive(attrs, "media_album_name");
            const cJSON *rd_j = cJSON_GetObjectItemCaseSensitive(attrs, "media_channel");
            if (!cJSON_IsString(rd_j) || rd_j->valuestring[0] == '\0') {
                rd_j = cJSON_GetObjectItemCaseSensitive(attrs, "media_station");
            }
            char n_tr[128] = {0}, n_ar[128] = {0}, n_al[128] = {0}, n_rd[128] = {0};
            if (cJSON_IsString(tr_j)) safe_copy(n_tr, sizeof(n_tr), tr_j->valuestring);
            if (cJSON_IsString(ar_j)) safe_copy(n_ar, sizeof(n_ar), ar_j->valuestring);
            if (cJSON_IsString(al_j)) safe_copy(n_al, sizeof(n_al), al_j->valuestring);
            if (cJSON_IsString(rd_j)) safe_copy(n_rd, sizeof(n_rd), rd_j->valuestring);

            if (strcmp(d->player_track, n_tr) != 0 ||
                strcmp(d->player_artist, n_ar) != 0 ||
                strcmp(d->player_album, n_al) != 0 ||
                strcmp(d->player_radio, n_rd) != 0) {
                safe_copy(d->player_track, sizeof(d->player_track), n_tr);
                safe_copy(d->player_artist, sizeof(d->player_artist), n_ar);
                safe_copy(d->player_album, sizeof(d->player_album), n_al);
                safe_copy(d->player_radio, sizeof(d->player_radio), n_rd);
                if (g_verbose) {
                    printf("[HomeAssistant] Player %s infoPlay: track='%s' artist='%s' album='%s' radio='%s'\n",
                           d->name, d->player_track, d->player_artist, d->player_album, d->player_radio);
                    fflush(stdout);
                }
                broadcast_device_event_locked(d, "player.onInfoPlay");
                broadcast_device_event_locked(d, "player.onSync");
            }
        }
    }
}

static void ha_call_media_player_service(const char *entity_id, const char *service, const char *extra_key, double extra_num, bool has_bool, bool extra_bool) {
    if (!entity_id || !*entity_id) return;
    char path[128];
    snprintf(path, sizeof(path), "/api/services/media_player/%s", service);
    cJSON *body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, "entity_id", entity_id);
    if (extra_key && *extra_key) {
        if (has_bool) cJSON_AddBoolToObject(body, extra_key, extra_bool ? 1 : 0);
        else cJSON_AddNumberToObject(body, extra_key, extra_num);
    }
    char *txt = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (txt) {
        ha_post_async(path, txt);
        if (strcmp(service, "media_play") == 0 ||
            strcmp(service, "media_next_track") == 0 ||
            strcmp(service, "media_previous_track") == 0) {
            char ubody[160];
            snprintf(ubody, sizeof(ubody), "{\"entity_id\":\"%s\"}", entity_id);
            ha_post_async_delayed("/api/services/homeassistant/update_entity", ubody, 1500);
        }
        cJSON_free(txt);
    }
}

static void ha_call_alarm_service(const char *entity_id, const char *service, const char *pin) {
    if (!entity_id || !*entity_id) return;
    char path[128];
    snprintf(path, sizeof(path), "/api/services/alarm_control_panel/%s", service);
    cJSON *body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, "entity_id", entity_id);
    if (pin && *pin) cJSON_AddStringToObject(body, "code", pin);
    char *txt = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (txt) {
        ha_post_async(path, txt);
        cJSON_free(txt);
    }
}

static void ha_trigger_scene_entity(const char *entity_id) {
    if (!entity_id || !*entity_id) return;
    const char *path = "/api/services/homeassistant/turn_on";
    if (strncmp(entity_id, "automation.", 11) == 0) path = "/api/services/automation/trigger";
    else if (strncmp(entity_id, "button.", 7) == 0) path = "/api/services/button/press";
    else if (strncmp(entity_id, "input_button.", 13) == 0) path = "/api/services/input_button/press";
    cJSON *body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, "entity_id", entity_id);
    char *txt = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (txt) {
        ha_post_async(path, txt);
        cJSON_free(txt);
    }
}

static void ha_apply_entity_state_locked(const char *eid, const char *st) {
    if (!eid || !st) return;
    if (g_cfg->ht.alarm.power_entity[0] && strcmp(eid, g_cfg->ht.alarm.power_entity) == 0) {
        g_cfg->ht.alarm.fault_power = (strcmp(st, "off") == 0);
    }
    if (g_cfg->ht.alarm.battery_entity[0] && strcmp(eid, g_cfg->ht.alarm.battery_entity) == 0) {
        g_cfg->ht.alarm.fault_battery = (strcmp(st, "on") == 0);
    }
    if (g_cfg->ht.alarm.gsm_entity[0] && strcmp(eid, g_cfg->ht.alarm.gsm_entity) == 0) {
        g_cfg->ht.alarm.fault_gsm = (strcmp(st, "off") == 0);
    }

    for (size_t pi = 0; pi < g_cfg->ht.alarm.partition_count; ++pi) {
        ht_alarm_partition_t *pt = &g_cfg->ht.alarm.partitions[pi];
        if (strcmp(pt->ha_entity, eid) == 0) {
            const char *ht_st = "disarmed";
            if (strcmp(st, "arming") == 0 || strcmp(st, "pending") == 0) {
                ht_st = "delayed armed";
            } else if (strncmp(st, "armed", 5) == 0 || strcmp(st, "triggered") == 0) {
                ht_st = "armed";
            }
            bool new_alarmed = (strcmp(st, "triggered") == 0);
            if (strcmp(pt->status, ht_st) != 0 || pt->alarmed != new_alarmed) {
                safe_copy(pt->status, sizeof(pt->status), ht_st);
                pt->alarmed = new_alarmed;
                {
                    char note[128];
                    snprintf(note, sizeof(note), "Partition %s -> %s (alarmed=%d)", pt->name, pt->status, pt->alarmed ? 1 : 0);
                    own_server_log_event("HT", "EVT", "HA Partition", note);
                }
                if (g_verbose) {
                    printf("[HomeAssistant] Partition %s -> %s (alarmed=%d)\n", pt->name, pt->status, pt->alarmed ? 1 : 0);
                    fflush(stdout);
                }
                broadcast_alarm_partition_locked(pt);
            }
        }
    }
    for (size_t si = 0; si < g_cfg->ht.alarm.sensor_count; ++si) {
        ht_alarm_sensor_t *sn = &g_cfg->ht.alarm.sensors[si];
        char old_status[24];
        safe_copy(old_status, sizeof(old_status), sn->status);
        if (strcmp(sn->ha_entity, eid) == 0) {
            safe_copy(sn->status, sizeof(sn->status), (strcmp(st, "on") == 0) ? "alarm" : "normal");
        } else if (sn->problem_entity[0] && strcmp(sn->problem_entity, eid) == 0 && strcmp(st, "on") == 0) {
            safe_copy(sn->status, sizeof(sn->status), "tamper");
        } else if (sn->battery_entity[0] && strcmp(sn->battery_entity, eid) == 0 && strcmp(st, "on") == 0) {
            g_cfg->ht.alarm.fault_battery = true;
        } else if (sn->battery_level_entity[0] && strcmp(sn->battery_level_entity, eid) == 0) {
            double pct = strtod(st, NULL);
            if (pct > 0.0 && pct < 20.0) {
                g_cfg->ht.alarm.fault_battery = true;
            }
        }
        if (strcmp(old_status, sn->status) != 0) {
            {
                char note[128];
                snprintf(note, sizeof(note), "Sensor %s -> %s", sn->name, sn->status);
                own_server_log_event("HT", "EVT", "HA Sensor", note);
            }
            if (g_verbose) {
                printf("[HomeAssistant] Sensor %s -> %s\n", sn->name, sn->status);
                fflush(stdout);
            }
            broadcast_alarm_sensor_locked(sn);
        }
    }
}

static void ha_recompute_central_locked(void) {
    bool any_armed = false;
    bool any_alarmed = false;
    for (size_t pi = 0; pi < g_cfg->ht.alarm.partition_count; ++pi) {
        const ht_alarm_partition_t *pt = &g_cfg->ht.alarm.partitions[pi];
        if (strcmp(pt->status, "armed") == 0 || strcmp(pt->status, "delayed armed") == 0) any_armed = true;
        if (pt->alarmed) any_alarmed = true;
    }
    if (g_cfg->ht.alarm.armed != any_armed || g_cfg->ht.alarm.alarmed != any_alarmed) {
        g_cfg->ht.alarm.armed = any_armed;
        g_cfg->ht.alarm.alarmed = any_alarmed;
        broadcast_alarm_central_locked();
    } else {
        g_cfg->ht.alarm.armed = any_armed;
        g_cfg->ht.alarm.alarmed = any_alarmed;
    }
}

static bool sock_read_exact(ht_sock_t sock, SSL *ssl, uint8_t *buf, size_t n) {
    size_t got = 0;
    while (got < n && g_running) {
        int r = ssl ? SSL_read(ssl, buf + got, (int)(n - got)) : recv(sock, (char *)(buf + got), (int)(n - got), 0);
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return got == n;
}

static bool ha_ws_send_frame(ht_sock_t sock, SSL *ssl, uint8_t opcode, const uint8_t *data, size_t len) {
    uint8_t hdr[14];
    size_t hlen = 0;
    hdr[hlen++] = (uint8_t)(0x80 | (opcode & 0x0F));
    if (len < 126) {
        hdr[hlen++] = (uint8_t)(0x80 | len);
    } else if (len <= 65535) {
        hdr[hlen++] = (uint8_t)(0x80 | 126);
        hdr[hlen++] = (uint8_t)((len >> 8) & 0xFF);
        hdr[hlen++] = (uint8_t)(len & 0xFF);
    } else {
        hdr[hlen++] = (uint8_t)(0x80 | 127);
        for (int i = 7; i >= 0; --i) hdr[hlen++] = (uint8_t)((len >> (i * 8)) & 0xFF);
    }
    uint8_t mask[4] = {0x37, 0xFA, 0x21, 0x3D};
    memcpy(hdr + hlen, mask, 4);
    hlen += 4;
    uint8_t *frame = (uint8_t *)malloc(hlen + len);
    if (!frame) return false;
    memcpy(frame, hdr, hlen);
    for (size_t i = 0; i < len; ++i) frame[hlen + i] = (uint8_t)(data[i] ^ mask[i & 3]);
    bool ok = true;
    if (ssl) ok = ssl_write_all(ssl, (const char *)frame, hlen + len);
    else {
        size_t sent = 0;
        while (sent < hlen + len) {
            int n = send(sock, (const char *)(frame + sent), (int)(hlen + len - sent), 0);
            if (n <= 0) { ok = false; break; }
            sent += (size_t)n;
        }
    }
    free(frame);
    return ok;
}

static char *ha_ws_recv_text(ht_sock_t sock, SSL *ssl, uint8_t *out_opcode) {
    uint8_t h[2];
    if (!sock_read_exact(sock, ssl, h, 2)) return NULL;
    uint8_t opcode = (uint8_t)(h[0] & 0x0F);
    bool masked = (h[1] & 0x80) != 0;
    uint64_t plen = (uint64_t)(h[1] & 0x7F);
    if (plen == 126) {
        uint8_t ext[2];
        if (!sock_read_exact(sock, ssl, ext, 2)) return NULL;
        plen = ((uint64_t)ext[0] << 8) | ext[1];
    } else if (plen == 127) {
        uint8_t ext[8];
        if (!sock_read_exact(sock, ssl, ext, 8)) return NULL;
        plen = 0;
        for (int i = 0; i < 8; ++i) plen = (plen << 8) | ext[i];
    }
    uint8_t mask[4] = {0};
    if (masked && !sock_read_exact(sock, ssl, mask, 4)) return NULL;
    if (plen > 4 * 1024 * 1024) return NULL;
    char *payload = (char *)malloc((size_t)plen + 1);
    if (!payload) return NULL;
    if (plen > 0 && !sock_read_exact(sock, ssl, (uint8_t *)payload, (size_t)plen)) {
        free(payload);
        return NULL;
    }
    if (masked) {
        for (size_t i = 0; i < (size_t)plen; ++i) payload[i] ^= (char)mask[i & 3];
    }
    payload[plen] = '\0';
    if (out_opcode) *out_opcode = opcode;
    return payload;
}

static void ha_ws_listen_loop(void) {
    char host[128] = {0};
    uint16_t port = 80;
    bool use_tls = false;
    if (!parse_ha_url(g_cfg->ha.url, host, sizeof(host), &port, &use_tls)) return;

    ht_sock_t sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == HT_INVALID_SOCK) return;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1 ||
        connect(sock, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        ht_close_sock(sock);
        return;
    }

    SSL *ssl = NULL;
    SSL_CTX *ctx = NULL;
    if (use_tls) {
        ctx = SSL_CTX_new(TLS_client_method());
        ssl = ctx ? SSL_new(ctx) : NULL;
        if (!ssl || (SSL_set_fd(ssl, (int)sock), SSL_connect(ssl) <= 0)) {
            if (ssl) SSL_free(ssl);
            if (ctx) SSL_CTX_free(ctx);
            ht_close_sock(sock);
            return;
        }
    }

    char req[512];
    int rlen = snprintf(req, sizeof(req),
                        "GET /api/websocket HTTP/1.1\r\n"
                        "Host: %s:%u\r\n"
                        "Upgrade: websocket\r\n"
                        "Connection: Upgrade\r\n"
                        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                        "Sec-WebSocket-Version: 13\r\n\r\n",
                        host, (unsigned)port);
    bool sent_ok = ssl ? ssl_write_all(ssl, req, (size_t)rlen) : (send(sock, req, rlen, 0) == rlen);
    char hdr[2048];
    size_t hlen = 0;
    bool upgraded = false;
    while (sent_ok && hlen + 1 < sizeof(hdr)) {
        char c = 0;
        int n = ssl ? SSL_read(ssl, &c, 1) : recv(sock, &c, 1, 0);
        if (n <= 0) break;
        hdr[hlen++] = c;
        hdr[hlen] = '\0';
        if (hlen >= 4 && strcmp(hdr + hlen - 4, "\r\n\r\n") == 0) {
            upgraded = (strstr(hdr, "101") != NULL);
            break;
        }
    }

    if (upgraded) {
        if (g_verbose) {
            printf("[HomeAssistant] WebSocket real-time stream connected\n");
            fflush(stdout);
        }
        while (g_running) {
            uint8_t op = 0;
            char *msg = ha_ws_recv_text(sock, ssl, &op);
            if (!msg) break;
            if (op == 0x08) { free(msg); break; }
            if (op == 0x09) { ha_ws_send_frame(sock, ssl, 0x0A, (const uint8_t *)msg, strlen(msg)); free(msg); continue; }
            if (op == 0x01) {
                cJSON *j = cJSON_Parse(msg);
                if (j) {
                    const cJSON *tp = cJSON_GetObjectItemCaseSensitive(j, "type");
                    const char *type_s = cJSON_IsString(tp) ? tp->valuestring : "";
                    if (strcmp(type_s, "auth_required") == 0) {
                        cJSON *auth = cJSON_CreateObject();
                        cJSON_AddStringToObject(auth, "type", "auth");
                        cJSON_AddStringToObject(auth, "access_token", g_cfg->ha.token);
                        char *atxt = cJSON_PrintUnformatted(auth);
                        cJSON_Delete(auth);
                        if (atxt) { ha_ws_send_frame(sock, ssl, 0x01, (const uint8_t *)atxt, strlen(atxt)); cJSON_free(atxt); }
                    } else if (strcmp(type_s, "auth_ok") == 0) {
                        const char *sub = "{\"id\":1,\"type\":\"subscribe_events\",\"event_type\":\"state_changed\"}";
                        ha_ws_send_frame(sock, ssl, 0x01, (const uint8_t *)sub, strlen(sub));
                        g_ha_ws_connected = true;
                    } else if (strcmp(type_s, "event") == 0) {
                        const cJSON *ev = cJSON_GetObjectItemCaseSensitive(j, "event");
                        const cJSON *dt = cJSON_GetObjectItemCaseSensitive(ev, "data");
                        const cJSON *ns = cJSON_GetObjectItemCaseSensitive(dt, "new_state");
                        const cJSON *eid_j = cJSON_GetObjectItemCaseSensitive(ns, "entity_id");
                        const cJSON *st_j = cJSON_GetObjectItemCaseSensitive(ns, "state");
                        if (cJSON_IsString(eid_j) && cJSON_IsString(st_j)) {
                            ht_mutex_lock(&g_mutex);
                            ha_apply_entity_state_locked(eid_j->valuestring, st_j->valuestring);
                            ha_apply_climate_item_locked(ns);
                            ha_apply_player_item_locked(ns);
                            ha_recompute_central_locked();
                            ht_mutex_unlock(&g_mutex);
                        }
                    }
                    cJSON_Delete(j);
                }
            }
            free(msg);
        }
    }

    if (ssl) { SSL_shutdown(ssl); SSL_free(ssl); SSL_CTX_free(ctx); }
    ht_close_sock(sock);
    g_ha_ws_connected = false;
}

static void ha_sync_once(void) {
    char *raw = ha_http_request("GET", "/api/states", NULL);
    if (!raw) return;
    cJSON *arr = cJSON_Parse(raw);
    free(raw);
    if (cJSON_IsArray(arr)) {
        ht_mutex_lock(&g_mutex);
        int count = cJSON_GetArraySize(arr);
        for (int i = 0; i < count; ++i) {
            const cJSON *item = cJSON_GetArrayItem(arr, i);
            const cJSON *eid_j = cJSON_GetObjectItemCaseSensitive(item, "entity_id");
            const cJSON *st_j = cJSON_GetObjectItemCaseSensitive(item, "state");
            if (!cJSON_IsString(eid_j) || !cJSON_IsString(st_j)) continue;
            ha_apply_entity_state_locked(eid_j->valuestring, st_j->valuestring);
            ha_apply_climate_item_locked(item);
            ha_apply_player_item_locked(item);
        }
        ha_recompute_central_locked();
        ht_mutex_unlock(&g_mutex);
    }
    if (arr) cJSON_Delete(arr);
}

#ifdef _WIN32
static DWORD WINAPI ha_sync_worker(LPVOID arg)
#else
static void *ha_sync_worker(void *arg)
#endif
{
    (void)arg;
    int poll_ms = (g_cfg->ha.poll_sec > 0 ? g_cfg->ha.poll_sec : 2) * 1000;
    while (g_running) {
        ha_sync_once();
        ha_ws_listen_loop();
        for (int waited = 0; waited < poll_ms && g_running; waited += 100) {
#ifdef _WIN32
            Sleep(100);
#else
            struct timespec ts = {0, 100000000L};
            nanosleep(&ts, NULL);
#endif
        }
    }
    return 0;
}

static cJSON *dispatch_jsonrpc(const cJSON *req, ht_client_t *ws_client) {
    const cJSON *id_item = cJSON_GetObjectItemCaseSensitive(req, "id");
    const char *id_str = cJSON_IsString(id_item) ? id_item->valuestring : "1";
    const cJSON *method_item = cJSON_GetObjectItemCaseSensitive(req, "method");
    const char *method = cJSON_IsString(method_item) ? method_item->valuestring : "";
    const cJSON *params = cJSON_GetObjectItemCaseSensitive(req, "params");

    if (strcmp(method, "gateway.getInfo") == 0) {
        cJSON *res = cJSON_CreateObject();
        cJSON_AddStringToObject(res, "deviceId", g_cfg->ht.device_id);
        cJSON_AddStringToObject(res, "firmwareVersion", g_cfg->ht.firmware_version);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "gateway.getSalt") == 0) {
        char salt[17];
        generate_salt_hex(salt);
        ht_mutex_lock(&g_mutex);
        record_salt_locked(salt);
        ht_mutex_unlock(&g_mutex);
        cJSON *res = cJSON_CreateObject();
        cJSON_AddStringToObject(res, "salt", salt);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "gateway.setAuth") == 0 && ws_client) {
        const cJSON *p0 = first_param_obj(params);
        const cJSON *key = cJSON_GetObjectItemCaseSensitive(p0, "key");
        if (!cJSON_IsString(key)) {
            return make_rpc_error(id_str, -32602, "Missing key");
        }
        char expected[65];
        compute_salted_sha256(g_cfg->ht.installer_code, ws_client->ws_salt, expected);
        if (ci_strcmp(expected, key->valuestring) == 0) {
            ws_client->ws_authed = true;
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        return make_rpc_error(id_str, -32001, "Unauthorized");
    }

    if (strcmp(method, "gateway.getConfiguration") == 0) {
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        ht_mutex_lock(&g_mutex);
        cJSON *tsys = cJSON_CreateObject();
        cJSON_AddStringToObject(tsys, "address", "0");
        cJSON_AddStringToObject(tsys, "id", g_cfg->ht.thermo_sys_id);
        cJSON_AddItemToArray(mods, tsys);

        for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
            const ht_device_t *d = &g_cfg->ht.devices[i];
            if (strcmp(d->device, "scene") == 0) continue;
            cJSON *m = cJSON_CreateObject();
            cJSON_AddStringToObject(m, "address", d->address);
            cJSON_AddStringToObject(m, "id", d->id);
            if (strcmp(d->device, "light") == 0 || strcmp(d->device, "automation") == 0) {
                cJSON_AddBoolToObject(m, "pul", 0);
            } else if (strcmp(d->device, "thermostat") == 0) {
                cJSON_AddBoolToObject(m, "temperatureAC", 1);
                cJSON_AddNumberToObject(m, "temperatureAntifreeze", 7.0);
                cJSON_AddNumberToObject(m, "temperatureMaxC", 40.0);
                cJSON_AddNumberToObject(m, "temperatureMinC", 3.0);
                cJSON_AddNumberToObject(m, "temperatureMaxH", 40.0);
                cJSON_AddNumberToObject(m, "temperatureMinH", 3.0);
                cJSON_AddNumberToObject(m, "temperatureMode", 2);
                cJSON_AddNumberToObject(m, "temperatureUnit", 0);
                cJSON_AddBoolToObject(m, "temperatureVisualization", 1);
            } else if (strcmp(d->device, "energy") == 0 && strcmp(d->type, "Energy Meter") == 0) {
                cJSON_AddStringToObject(m, "energy_line_type", "partial");
                cJSON_AddBoolToObject(m, "production_measure", 0);
            }
            cJSON_AddItemToArray(mods, m);
        }
        if (g_cfg->ht.alarm.enabled) {
            cJSON *cu = cJSON_CreateObject();
            cJSON_AddStringToObject(cu, "address", "0");
            cJSON_AddStringToObject(cu, "id", g_cfg->ht.alarm.id);
            cJSON_AddItemToArray(mods, cu);
            for (size_t pi = 0; pi < g_cfg->ht.alarm.partition_count; ++pi) {
                char paddr[32];
                snprintf(paddr, sizeof(paddr), "%zu", pi + 1);
                cJSON *pm = cJSON_CreateObject();
                cJSON_AddStringToObject(pm, "address", paddr);
                cJSON_AddStringToObject(pm, "id", g_cfg->ht.alarm.partitions[pi].id);
                cJSON_AddItemToArray(mods, pm);
            }
            for (size_t si = 0; si < g_cfg->ht.alarm.sensor_count; ++si) {
                char saddr[32];
                snprintf(saddr, sizeof(saddr), "%zu", si + 1);
                cJSON *sm = cJSON_CreateObject();
                cJSON_AddStringToObject(sm, "address", saddr);
                cJSON_AddStringToObject(sm, "id", g_cfg->ht.alarm.sensors[si].id);
                cJSON_AddItemToArray(mods, sm);
            }
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "gateway.getFloorsRoomsConfiguration") == 0) {
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        ht_mutex_lock(&g_mutex);
        for (size_t i = 0; i < g_cfg->ht.floor_count; ++i) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddBoolToObject(m, "defaultName", 1);
            cJSON_AddStringToObject(m, "id", g_cfg->ht.floors[i].id);
            cJSON_AddItemToArray(mods, m);
        }
        for (size_t i = 0; i < g_cfg->ht.room_count; ++i) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddBoolToObject(m, "defaultName", 1);
            cJSON_AddStringToObject(m, "id", g_cfg->ht.rooms[i].id);
            cJSON_AddItemToArray(mods, m);
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "plant.getTopology") == 0) {
        cJSON *res = cJSON_CreateObject();
        cJSON_AddStringToObject(res, "addressType", "addressLocation");
        cJSON *plant = cJSON_AddObjectToObject(res, "plant");
        cJSON *floors = cJSON_AddArrayToObject(plant, "floors");

        ht_mutex_lock(&g_mutex);
        for (size_t fi = 0; fi < g_cfg->ht.floor_count; ++fi) {
            const ht_floor_t *fl = &g_cfg->ht.floors[fi];
            cJSON *fl_obj = cJSON_CreateObject();
            cJSON *ambients = cJSON_AddArrayToObject(fl_obj, "ambients");
            for (size_t ri = 0; ri < g_cfg->ht.room_count; ++ri) {
                const ht_room_t *rm = &g_cfg->ht.rooms[ri];
                if (rm->floor_idx != (int)fi) continue;
                cJSON *rm_obj = cJSON_CreateObject();
                cJSON_AddStringToObject(rm_obj, "id", rm->id);
                cJSON *rm_mods = cJSON_AddArrayToObject(rm_obj, "modules");
                for (size_t di = 0; di < g_cfg->ht.device_count; ++di) {
                    const ht_device_t *d = &g_cfg->ht.devices[di];
                    if (d->room_idx != (int)ri) continue;
                    cJSON *m = cJSON_CreateObject();
                    cJSON_AddStringToObject(m, "device", d->device);
                    cJSON_AddStringToObject(m, "id", d->id);
                    if (strcmp(d->device, "light") == 0) {
                        cJSON *met = cJSON_AddArrayToObject(m, "metrics");
                        cJSON *ms = cJSON_CreateObject();
                        cJSON_AddStringToObject(ms, "label", "status");
                        cJSON_AddStringToObject(ms, "metricType", "Text");
                        cJSON_AddItemToArray(met, ms);
                        if (ci_strstr(d->type, "Dimmer") != NULL) {
                            cJSON *ml = cJSON_CreateObject();
                            cJSON_AddStringToObject(ml, "label", "level");
                            cJSON_AddStringToObject(ml, "metricType", "Number");
                            cJSON_AddItemToArray(met, ml);
                        }
                    } else if (strcmp(d->device, "automation") == 0) {
                        cJSON *met = cJSON_AddArrayToObject(m, "metrics");
                        cJSON *ma = cJSON_CreateObject();
                        cJSON_AddStringToObject(ma, "label", "action");
                        cJSON_AddStringToObject(ma, "metricType", "Text");
                        cJSON_AddItemToArray(met, ma);
                    }
                    cJSON_AddStringToObject(m, "name", d->name);
                    cJSON_AddStringToObject(m, "type", d->type);
                    cJSON_AddItemToArray(rm_mods, m);
                }
                cJSON_AddStringToObject(rm_obj, "name", rm->name);
                cJSON_AddStringToObject(rm_obj, "type", "");
                cJSON_AddItemToArray(ambients, rm_obj);
            }
            cJSON_AddStringToObject(fl_obj, "id", fl->id);
            cJSON_AddStringToObject(fl_obj, "name", fl->name);
            cJSON_AddItemToArray(floors, fl_obj);
        }

        cJSON_AddStringToObject(plant, "id", g_cfg->ht.device_id);
        cJSON *p_mods = cJSON_AddArrayToObject(plant, "modules");
        for (size_t di = 0; di < g_cfg->ht.device_count; ++di) {
            const ht_device_t *d = &g_cfg->ht.devices[di];
            if (strcmp(d->device, "scene") != 0) continue;
            cJSON *sm = cJSON_CreateObject();
            cJSON_AddStringToObject(sm, "device", "scene");
            cJSON_AddStringToObject(sm, "id", d->id);
            cJSON_AddStringToObject(sm, "name", d->name);
            cJSON_AddStringToObject(sm, "type", "");
            cJSON_AddItemToArray(p_mods, sm);
        }
        cJSON *ts = cJSON_CreateObject();
        cJSON_AddStringToObject(ts, "device", "thermoStandAloneSystem");
        cJSON_AddStringToObject(ts, "id", g_cfg->ht.thermo_sys_id);
        cJSON_AddStringToObject(ts, "name", "");
        cJSON_AddStringToObject(ts, "type", "ThermoStandAloneSystem");
        cJSON_AddItemToArray(p_mods, ts);

        if (g_cfg->ht.alarm.enabled) {
            cJSON *cu = cJSON_CreateObject();
            cJSON_AddStringToObject(cu, "device", "centralUnit");
            cJSON_AddStringToObject(cu, "id", g_cfg->ht.alarm.id);
            cJSON_AddStringToObject(cu, "name", g_cfg->ht.alarm.name);
            cJSON_AddStringToObject(cu, "type", "");
            cJSON_AddItemToArray(p_mods, cu);

            for (size_t pi = 0; pi < g_cfg->ht.alarm.partition_count; ++pi) {
                const ht_alarm_partition_t *pt = &g_cfg->ht.alarm.partitions[pi];
                cJSON *pm = cJSON_CreateObject();
                cJSON_AddStringToObject(pm, "device", "partition");
                cJSON_AddStringToObject(pm, "id", pt->id);
                cJSON_AddStringToObject(pm, "name", pt->name);
                cJSON_AddStringToObject(pm, "type", "");
                cJSON_AddItemToArray(p_mods, pm);
            }
            for (size_t si = 0; si < g_cfg->ht.alarm.sensor_count; ++si) {
                const ht_alarm_sensor_t *sn = &g_cfg->ht.alarm.sensors[si];
                cJSON *sm = cJSON_CreateObject();
                cJSON_AddStringToObject(sm, "device", "sensor");
                cJSON_AddStringToObject(sm, "id", sn->id);
                cJSON_AddStringToObject(sm, "name", sn->name);
                cJSON_AddStringToObject(sm, "type", "Sensor");
                cJSON_AddItemToArray(p_mods, sm);
            }
        }
        ht_mutex_unlock(&g_mutex);

        cJSON_AddStringToObject(plant, "name", "");
        cJSON_AddStringToObject(plant, "type", "tipoPlant");

        cJSON *sender = cJSON_AddObjectToObject(res, "sender");
        cJSON *al = cJSON_AddObjectToObject(sender, "addressLocation");
        cJSON *sp = cJSON_AddObjectToObject(al, "plant");
        cJSON_AddStringToObject(sp, "id", g_cfg->ht.device_id);
        cJSON_AddStringToObject(sp, "name", "");
        cJSON_AddStringToObject(sp, "type", "tipoPlant");
        cJSON_AddStringToObject(sender, "system", "information");
        cJSON_AddStringToObject(res, "version", "1.0");
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "light.getSync") == 0) {
        const char *mid = extract_receiver_module_id(params);
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "light") == 0) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddItemToObject(m, "sender", build_sender_obj("light", d->id));
            cJSON_AddStringToObject(m, "status", d->is_on ? "on" : "off");
            if (ci_strstr(d->type, "Dimmer") != NULL) {
                cJSON_AddNumberToObject(m, "level", d->level);
            }
            cJSON_AddItemToArray(mods, m);
            if (g_verbose) {
                printf("[HomeTouch] %s -> %s status=%s vol=%d track='%s'\n",
                       method, d->name, d->player_status, d->level, d->player_track);
                fflush(stdout);
            }
            ht_mutex_unlock(&g_mutex);
            return make_rpc_result(id_str, res);
        }
        ht_mutex_unlock(&g_mutex);
        cJSON_Delete(res);
        return make_rpc_error(id_str, -30092, "the object does not exist or is not a light");
    }

    if (strcmp(method, "light.setStatus") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(p0, "status");
        const char *st_s = cJSON_IsString(st) ? st->valuestring : "";
        bool on = (ci_strcmp(st_s, "on") == 0 || strcmp(st_s, "1") == 0);

        char own[128] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "light") == 0) {
            d->is_on = on;
            if (on && d->level == 0) d->level = 100;
            if (!on) d->level = 0;
            snprintf(own, sizeof(own), "*1*%d*%s##", on ? 1 : 0, d->address);
            broadcast_device_event_locked(d, "light.onSync");
            ht_mutex_unlock(&g_mutex);
            push_own_cmd(own);
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -30092, "the object does not exist or is not a light");
    }

    if (strcmp(method, "light.setLevel") == 0 || strcmp(method, "light.adjustLevel") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *lv = cJSON_GetObjectItemCaseSensitive(p0, "level");
        int lvl = cJSON_IsNumber(lv) ? (int)lv->valuedouble : 100;
        if (lvl < 0) lvl = 0;
        if (lvl > 100) lvl = 100;

        char own[128] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "light") == 0) {
            d->level = lvl;
            d->is_on = (lvl > 0);
            int what = (lvl == 0) ? 0 : ((lvl + 9) / 10);
            if (what == 1) what = 2; /* in OWN WHO=1, WHAT=1 is ON, 2..10 are dimmer 20..100% */
            snprintf(own, sizeof(own), "*1*%d*%s##", what, d->address);
            broadcast_device_event_locked(d, "light.onSync");
            ht_mutex_unlock(&g_mutex);
            push_own_cmd(own);
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -30092, "the object does not exist or is not a light");
    }

    if (strcmp(method, "automation.getSync") == 0) {
        const char *mid = extract_receiver_module_id(params);
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "automation") == 0) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddStringToObject(m, "action", d->action);
            cJSON_AddItemToObject(m, "sender", build_sender_obj("automation", d->id));
            cJSON_AddItemToArray(mods, m);
            if (g_verbose) {
                printf("[HomeTouch] %s -> %s status=%s vol=%d track='%s'\n",
                       method, d->name, d->player_status, d->level, d->player_track);
                fflush(stdout);
            }
            ht_mutex_unlock(&g_mutex);
            return make_rpc_result(id_str, res);
        }
        ht_mutex_unlock(&g_mutex);
        cJSON_Delete(res);
        return make_rpc_error(id_str, -32099, "shutter doesn't exist");
    }

    if (strcmp(method, "automation.setAction") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *act = cJSON_GetObjectItemCaseSensitive(p0, "action");
        const char *act_s = cJSON_IsString(act) ? act->valuestring : "stop";
        int what = 0;
        if (ci_strcmp(act_s, "up") == 0) what = 1;
        else if (ci_strcmp(act_s, "down") == 0) what = 2;

        char own[128] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "automation") == 0) {
            safe_copy(d->action, sizeof(d->action), what == 1 ? "up" : (what == 2 ? "down" : "stop"));
            snprintf(own, sizeof(own), "*2*%d*%s##", what, d->address);
            broadcast_device_event_locked(d, "automation.onAction");
            ht_mutex_unlock(&g_mutex);
            push_own_cmd(own);
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -32099, "shutter doesn't exist");
    }

    if (strcmp(method, "thermostat.getSync") == 0) {
        const char *mid = extract_receiver_module_id(params);
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "thermostat") == 0) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddStringToObject(m, "activationTime", "");
            cJSON_AddStringToObject(m, "activeFunction", d->active_function[0] ? d->active_function : "none");
            cJSON_AddStringToObject(m, "function", d->function);
            cJSON *meas = cJSON_AddObjectToObject(m, "measure");
            cJSON_AddStringToObject(meas, "unit", "C");
            cJSON_AddNumberToObject(meas, "value", d->temp_c);
            cJSON_AddStringToObject(m, "mode", d->mode);
            cJSON_AddItemToObject(m, "sender", build_sender_obj("thermoregulation", d->id));
            cJSON *sp = cJSON_AddObjectToObject(m, "setPoint");
            cJSON_AddStringToObject(sp, "unit", "C");
            cJSON_AddNumberToObject(sp, "value", d->setpoint_c);
            cJSON_AddItemToArray(mods, m);
            if (g_verbose) {
                printf("[HomeTouch] %s -> %s status=%s vol=%d track='%s'\n",
                       method, d->name, d->player_status, d->level, d->player_track);
                fflush(stdout);
            }
            ht_mutex_unlock(&g_mutex);
            return make_rpc_result(id_str, res);
        }
        ht_mutex_unlock(&g_mutex);
        cJSON_Delete(res);
        return make_rpc_error(id_str, -32099, "thermostat not found");
    }

    if (strcmp(method, "thermostat.setSetPoint") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *sp_obj = cJSON_GetObjectItemCaseSensitive(p0, "setPoint");
        const cJSON *val = sp_obj ? cJSON_GetObjectItemCaseSensitive(sp_obj, "value")
                                  : cJSON_GetObjectItemCaseSensitive(p0, "value");
        double sp = cJSON_IsNumber(val) ? val->valuedouble : 20.0;
        int tenths = (int)lround(sp * 10.0);
        if (tenths < 30) tenths = 30;
        if (tenths > 400) tenths = 400;

        char own[128] = {0};
        char ha_eid[96] = {0};
        char target_hvac[16] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "thermostat") == 0) {
            bool mode_changed = (strcmp(d->mode, "manual") != 0);
            safe_copy(d->mode, sizeof(d->mode), "manual");
            d->setpoint_c = tenths / 10.0;
            if (d->ha_entity[0] != '\0') {
                safe_copy(ha_eid, sizeof(ha_eid), d->ha_entity);
                if (mode_changed) {
                    safe_copy(target_hvac, sizeof(target_hvac),
                              (strcmp(d->function, "cooling") == 0) ? "cool" : "heat");
                }
            } else {
                snprintf(own, sizeof(own), "*#4*%s*#14*%04d*1##", d->address, tenths);
            }
            if (mode_changed) broadcast_device_event_locked(d, "thermostat.onMode");
            broadcast_device_event_locked(d, "thermostat.onSetPoint");
            ht_mutex_unlock(&g_mutex);
            if (ha_eid[0] != '\0') {
                if (target_hvac[0] != '\0') ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, target_hvac);
                ha_call_climate_service(ha_eid, "set_temperature", "temperature", tenths / 10.0, NULL);
            } else {
                push_own_cmd(own);
            }
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -32099, "thermostat not found");
    }

    if (strcmp(method, "thermostat.setMode") == 0 || strcmp(method, "thermostat.setModeManual") == 0 ||
        strcmp(method, "thermoCentralUnit.setMode") == 0 || strcmp(method, "thermoCentralUnit.setModeManual") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *md = cJSON_GetObjectItemCaseSensitive(p0, "mode");
        const char *mode_s = cJSON_IsString(md) ? md->valuestring : "manual";
        const cJSON *sp_obj = cJSON_GetObjectItemCaseSensitive(p0, "setPoint");
        const cJSON *sp_val = sp_obj ? cJSON_GetObjectItemCaseSensitive(sp_obj, "value")
                                     : cJSON_GetObjectItemCaseSensitive(p0, "value");
        bool has_sp = cJSON_IsNumber(sp_val);
        double sp = has_sp ? sp_val->valuedouble : 20.0;
        int sp_tenths = (int)lround(sp * 10.0);
        if (sp_tenths < 30) sp_tenths = 30;
        if (sp_tenths > 400) sp_tenths = 400;
        const cJSON *th_arr = cJSON_GetObjectItemCaseSensitive(p0, "thermostats");
        int what = 110; /* manual heating */
        if (ci_strcmp(mode_s, "off") == 0) what = 303;
        else if (ci_strcmp(mode_s, "antifreeze") == 0 || ci_strcmp(mode_s, "protection") == 0) what = 102;
        else if (ci_strcmp(mode_s, "auto") == 0 || ci_strcmp(mode_s, "automatic") == 0) what = 111;

        char own[128] = {0};
        char ha_eids[64][96];
        char own_cmds[64][128];
        size_t ha_cnt = 0, own_cnt = 0;
        ht_mutex_lock(&g_mutex);
        bool mid_is_thermo = (mid && *mid && find_device_by_id_locked(mid) != NULL);
        bool has_th_arr = (cJSON_IsArray(th_arr) && cJSON_GetArraySize(th_arr) > 0);
        bool is_central = (!mid_is_thermo && !has_th_arr);
        if (g_verbose) {
            printf("[HomeTouch THERMO] %s mid=%s mode=%s has_sp=%d sp=%.1f th_arr=%d is_central=%d\n",
                   method, mid ? mid : "NULL", mode_s, has_sp ? 1 : 0, sp, has_th_arr ? 1 : 0, is_central ? 1 : 0);
            fflush(stdout);
        }
        for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
            ht_device_t *d = &g_cfg->ht.devices[i];
            if (strcmp(d->device, "thermostat") != 0) continue;
            bool match = is_central;
            if (!match && mid_is_thermo && strcmp(d->id, mid) == 0) match = true;
            if (!match && has_th_arr) {
                int n = cJSON_GetArraySize(th_arr);
                for (int k = 0; k < n; ++k) {
                    const cJSON *ti = cJSON_GetArrayItem(th_arr, k);
                    const cJSON *tid = cJSON_IsObject(ti) ? cJSON_GetObjectItemCaseSensitive(ti, "id") : ti;
                    if (cJSON_IsString(tid) && strcmp(tid->valuestring, d->id) == 0) { match = true; break; }
                }
            }
            if (!match) continue;
            if (ci_strcmp(mode_s, "cooling") == 0) {
                safe_copy(d->mode, sizeof(d->mode), "manual");
                safe_copy(d->function, sizeof(d->function), "cooling");
            } else if (ci_strcmp(mode_s, "heating") == 0 || ci_strcmp(mode_s, "normal") == 0) {
                safe_copy(d->mode, sizeof(d->mode), "manual");
                safe_copy(d->function, sizeof(d->function), "heating");
            } else {
                safe_copy(d->mode, sizeof(d->mode), mode_s);
            }
            if (has_sp) {
                d->setpoint_c = sp_tenths / 10.0;
                broadcast_device_event_locked(d, "thermostat.onSetPoint");
            }
            if (d->ha_entity[0] != '\0') {
                if (ha_cnt < 64) safe_copy(ha_eids[ha_cnt++], sizeof(ha_eids[0]), d->ha_entity);
            } else if (own_cnt < 64) {
                snprintf(own, sizeof(own), "*4*%d*%s##", what, d->address);
                safe_copy(own_cmds[own_cnt++], sizeof(own_cmds[0]), own);
                if (has_sp && own_cnt < 64) {
                    snprintf(own, sizeof(own), "*#4*%s*#14*%04d*1##", d->address, sp_tenths);
                    safe_copy(own_cmds[own_cnt++], sizeof(own_cmds[0]), own);
                }
            }
            broadcast_device_event_locked(d, "thermostat.onMode");
        }
        ht_mutex_unlock(&g_mutex);
        if (ha_cnt > 0 || own_cnt > 0) {
            for (size_t i = 0; i < ha_cnt; ++i) {
                const char *ha_eid = ha_eids[i];
                if (ci_strcmp(mode_s, "off") == 0) {
                    ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "off");
                } else if (ci_strcmp(mode_s, "heating") == 0) {
                    ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "heat");
                } else if (ci_strcmp(mode_s, "cooling") == 0) {
                    ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "cool");
                } else if (ci_strcmp(mode_s, "antifreeze") == 0 || ci_strcmp(mode_s, "protection") == 0 || ci_strcmp(mode_s, "frost") == 0) {
                    ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "heat");
                    ha_call_climate_service(ha_eid, "set_preset_mode", "preset_mode", 0.0, "frost");
                } else if (ci_strcmp(mode_s, "auto") == 0 || ci_strcmp(mode_s, "automatic") == 0 || ci_strcmp(mode_s, "eco") == 0) {
                    ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "heat");
                    ha_call_climate_service(ha_eid, "set_preset_mode", "preset_mode", 0.0, "eco");
                } else if (ci_strcmp(mode_s, "boost") == 0) {
                    ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "heat");
                    ha_call_climate_service(ha_eid, "set_preset_mode", "preset_mode", 0.0, "boost");
                } else {
                    ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "heat");
                    ha_call_climate_service(ha_eid, "set_preset_mode", "preset_mode", 0.0, "comfort");
                }
                if (has_sp) {
                    ha_call_climate_service(ha_eid, "set_temperature", "temperature", sp_tenths / 10.0, NULL);
                }
            }
            for (size_t i = 0; i < own_cnt; ++i) {
                push_own_cmd(own_cmds[i]);
            }
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        return make_rpc_error(id_str, -32099, "thermostat not found");
    }

    if (strcmp(method, "thermoCentralUnit.getProgramList") == 0) {
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        cJSON *m = cJSON_CreateObject();
        cJSON_AddItemToObject(m, "sender", build_sender_obj("thermoregulation", "thermo_cu"));
        cJSON *progs = cJSON_AddArrayToObject(m, "programs");
        const char *pnames[3] = {"Frost", "Eco", "Comfort"};
        for (int i = 0; i < 3; ++i) {
            cJSON *pr = cJSON_CreateObject();
            cJSON_AddNumberToObject(pr, "number", (double)(i + 1));
            cJSON_AddStringToObject(pr, "name", pnames[i]);
            cJSON_AddStringToObject(pr, "type", "weekly");
            cJSON_AddItemToArray(progs, pr);
        }
        cJSON_AddItemToArray(mods, m);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "thermoCentralUnit.activateProgram") == 0) {
        const cJSON *p0 = first_param_obj(params);
        const cJSON *pr = cJSON_GetObjectItemCaseSensitive(p0, "program");
        const cJSON *num_j = cJSON_GetObjectItemCaseSensitive(pr ? pr : p0, "number");
        int num = cJSON_IsNumber(num_j) ? (int)num_j->valuedouble : 1;
        const char *preset = (num == 1) ? "frost" : ((num == 2) ? "eco" : "comfort");
        const char *ht_mode = (num == 1) ? "antifreeze" : ((num == 2) ? "automatic" : "manual");
        char eids[64][96];
        size_t ecnt = 0;
        ht_mutex_lock(&g_mutex);
        for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
            ht_device_t *d = &g_cfg->ht.devices[i];
            if (strcmp(d->device, "thermostat") != 0) continue;
            safe_copy(d->mode, sizeof(d->mode), ht_mode);
            broadcast_device_event_locked(d, "thermostat.onMode");
            if (d->ha_entity[0] != '\0' && ecnt < 64) {
                safe_copy(eids[ecnt++], sizeof(eids[0]), d->ha_entity);
            }
        }
        ht_mutex_unlock(&g_mutex);
        for (size_t i = 0; i < ecnt; ++i) {
            ha_call_climate_service(eids[i], "set_hvac_mode", "hvac_mode", 0.0, "heat");
            ha_call_climate_service(eids[i], "set_preset_mode", "preset_mode", 0.0, preset);
        }
        return make_rpc_result(id_str, cJSON_CreateTrue());
    }

    if (strcmp(method, "thermoCentralUnit.setFunction") == 0) {
        const cJSON *p0 = first_param_obj(params);
        const cJSON *fn = cJSON_GetObjectItemCaseSensitive(p0, "function");
        const char *fn_s = cJSON_IsString(fn) ? fn->valuestring : "heating";
        const char *norm_fn = (ci_strstr(fn_s, "cool") != NULL) ? "cooling" : "heating";
        const char *ha_mode = (strcmp(norm_fn, "cooling") == 0) ? "cool" : "heat";
        char eids[64][96];
        size_t ecnt = 0;
        ht_mutex_lock(&g_mutex);
        for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
            ht_device_t *d = &g_cfg->ht.devices[i];
            if (strcmp(d->device, "thermostat") != 0) continue;
            safe_copy(d->function, sizeof(d->function), norm_fn);
            broadcast_device_event_locked(d, "thermostat.onMode");
            if (d->ha_entity[0] != '\0' && strcmp(d->mode, "off") != 0 && ecnt < 64) {
                safe_copy(eids[ecnt++], sizeof(eids[0]), d->ha_entity);
            }
        }
        ht_mutex_unlock(&g_mutex);
        for (size_t i = 0; i < ecnt; ++i) {
            ha_call_climate_service(eids[i], "set_hvac_mode", "hvac_mode", 0.0, ha_mode);
        }
        return make_rpc_result(id_str, cJSON_CreateTrue());
    }

    if (strcmp(method, "scene.setStatus") == 0) {
        const char *mid = extract_receiver_module_id(params);
        char own[128] = {0};
        char ha_eid[128] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "scene") == 0) {
            if (d->ha_entity[0] != '\0') {
                safe_copy(ha_eid, sizeof(ha_eid), d->ha_entity);
            } else if (d->own_cmd[0] != '\0') {
                safe_copy(own, sizeof(own), d->own_cmd);
            } else {
                snprintf(own, sizeof(own), "*15*01*%s##", d->address);
            }
            ht_mutex_unlock(&g_mutex);
            if (ha_eid[0] != '\0') ha_trigger_scene_entity(ha_eid);
            else push_own_cmd(own);
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -32099, "scene not found");
    }

    if (strcmp(method, "centralUnit.getScenes") == 0) {
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        if (g_cfg->ht.alarm.enabled) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddItemToObject(m, "sender", build_sender_obj("security", g_cfg->ht.alarm.id));
            cJSON *scenes = cJSON_AddArrayToObject(m, "scenes");
            (void)scenes;
            cJSON_AddItemToArray(mods, m);
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "player.getSync") == 0 ||
        strcmp(method, "player.getStatus") == 0 ||
        strcmp(method, "player.getVolume") == 0 ||
        strcmp(method, "player.getMute") == 0 ||
        strcmp(method, "player.getSource") == 0 ||
        strcmp(method, "player.getInfoPlay") == 0) {
        const char *mid = extract_receiver_module_id(params);
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "player") == 0) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddItemToObject(m, "sender", build_sender_obj("multimedia", d->id));
            if (strcmp(method, "player.getSync") == 0 || strcmp(method, "player.getStatus") == 0) {
                cJSON_AddStringToObject(m, "status", d->player_status[0] ? d->player_status : "stop");
            }
            if (strcmp(method, "player.getSync") == 0 || strcmp(method, "player.getVolume") == 0) {
                cJSON_AddNumberToObject(m, "volume", d->level);
            }
            if (strcmp(method, "player.getSync") == 0 || strcmp(method, "player.getMute") == 0) {
                cJSON_AddBoolToObject(m, "mute", d->player_mute ? 1 : 0);
            }
            if (strcmp(method, "player.getSync") == 0 || strcmp(method, "player.getSource") == 0) {
                cJSON_AddStringToObject(m, "source", d->player_source[0] ? d->player_source : "library");
            }
            if (strcmp(method, "player.getSync") == 0 || strcmp(method, "player.getInfoPlay") == 0) {
                cJSON_AddItemToObject(m, "infoPlay", build_player_info_play(d));
            }
            cJSON_AddItemToArray(mods, m);
            if (g_verbose) {
                printf("[HomeTouch] %s -> %s status=%s vol=%d track='%s'\n",
                       method, d->name, d->player_status, d->level, d->player_track);
                fflush(stdout);
            }
            ht_mutex_unlock(&g_mutex);
            return make_rpc_result(id_str, res);
        }
        ht_mutex_unlock(&g_mutex);
        cJSON_Delete(res);
        return make_rpc_error(id_str, -30092, "the object does not exist or is not a player");
    }

    if (strcmp(method, "player.setStatus") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(p0, "status");
        const char *st_s = cJSON_IsString(st) ? st->valuestring : "stop";
        char ha_eid[96] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "player") == 0) {
            safe_copy(d->player_status, sizeof(d->player_status), st_s);
            safe_copy(ha_eid, sizeof(ha_eid), d->ha_entity);
            broadcast_device_event_locked(d, "player.onStatus");
            ht_mutex_unlock(&g_mutex);
            if (ha_eid[0]) {
                const char *svc = (strcmp(st_s, "play") == 0) ? "media_play" :
                                  (strcmp(st_s, "pause") == 0) ? "media_pause" : "media_stop";
                ha_call_media_player_service(ha_eid, svc, NULL, 0.0, false, false);
            }
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -30092, "the object does not exist or is not a player");
    }

    if (strcmp(method, "player.setVolume") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *vl = cJSON_GetObjectItemCaseSensitive(p0, "volume");
        int vol = cJSON_IsNumber(vl) ? (int)vl->valuedouble : 0;
        if (vol < 0) vol = 0;
        if (vol > 100) vol = 100;
        char ha_eid[96] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "player") == 0) {
            d->level = vol;
            safe_copy(ha_eid, sizeof(ha_eid), d->ha_entity);
            broadcast_device_event_locked(d, "player.onVolume");
            ht_mutex_unlock(&g_mutex);
            if (ha_eid[0]) ha_call_media_player_service(ha_eid, "volume_set", "volume_level", (double)vol / 100.0, false, false);
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -30092, "the object does not exist or is not a player");
    }

    if (strcmp(method, "player.setMute") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *mt = cJSON_GetObjectItemCaseSensitive(p0, "mute");
        bool muted = cJSON_IsTrue(mt);
        char ha_eid[96] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "player") == 0) {
            d->player_mute = muted;
            safe_copy(ha_eid, sizeof(ha_eid), d->ha_entity);
            broadcast_device_event_locked(d, "player.onMute");
            ht_mutex_unlock(&g_mutex);
            if (ha_eid[0]) ha_call_media_player_service(ha_eid, "volume_mute", "is_volume_muted", 0.0, true, muted);
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -30092, "the object does not exist or is not a player");
    }

    if (strcmp(method, "player.adjustTrack") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(p0, "stepTrack");
        int step = cJSON_IsNumber(st) ? (int)st->valuedouble : 1;
        char ha_eid[96] = {0};
        ht_mutex_lock(&g_mutex);
        ht_device_t *d = find_device_by_id_locked(mid);
        if (d && strcmp(d->device, "player") == 0) {
            safe_copy(ha_eid, sizeof(ha_eid), d->ha_entity);
            ht_mutex_unlock(&g_mutex);
            if (ha_eid[0]) {
                ha_call_media_player_service(ha_eid, (step < 0) ? "media_previous_track" : "media_next_track", NULL, 0.0, false, false);
            }
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_error(id_str, -30092, "the object does not exist or is not a player");
    }

    if (strcmp(method, "centralUnit.getDiagnostic") == 0) {
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        if (g_cfg->ht.alarm.enabled) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddItemToObject(m, "sender", build_sender_obj("security", g_cfg->ht.alarm.id));
            cJSON *faults = cJSON_AddArrayToObject(m, "faults");
            if (g_cfg->ht.alarm.fault_power) cJSON_AddItemToArray(faults, cJSON_CreateString("a_noPowerSupply"));
            if (g_cfg->ht.alarm.fault_battery) cJSON_AddItemToArray(faults, cJSON_CreateString("d_lowBattery"));
            if (g_cfg->ht.alarm.fault_gsm) cJSON_AddItemToArray(faults, cJSON_CreateString("f_koGsm"));
            cJSON_AddItemToArray(mods, m);
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "centralUnit.getSync") == 0 ||
        strcmp(method, "centralUnit.getAlarmed") == 0) {
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        if (g_cfg->ht.alarm.enabled) {
            cJSON *m = cJSON_CreateObject();
            cJSON_AddItemToObject(m, "sender", build_sender_obj("security", g_cfg->ht.alarm.id));
            cJSON_AddStringToObject(m, "status", g_cfg->ht.alarm.armed ? "armed" : "disarmed");
            cJSON_AddBoolToObject(m, "alarmed", g_cfg->ht.alarm.alarmed ? 1 : 0);
            cJSON_AddBoolToObject(m, "powerFault", g_cfg->ht.alarm.fault_power ? 1 : 0);
            cJSON_AddBoolToObject(m, "batteryFault", g_cfg->ht.alarm.fault_battery ? 1 : 0);
            cJSON_AddBoolToObject(m, "gsmFault", g_cfg->ht.alarm.fault_gsm ? 1 : 0);
            cJSON *scenes = cJSON_AddArrayToObject(m, "scenes");
            (void)scenes;
            cJSON_AddItemToArray(mods, m);
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "partition.getSync") == 0 ||
        strcmp(method, "partition.getStatus") == 0 ||
        strcmp(method, "partition.getAlarmed") == 0) {
        const char *mid = extract_receiver_module_id(params);
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        for (size_t i = 0; i < g_cfg->ht.alarm.partition_count; ++i) {
            const ht_alarm_partition_t *pt = &g_cfg->ht.alarm.partitions[i];
            if (mid && *mid && strcmp(pt->id, mid) != 0) continue;
            cJSON *m = cJSON_CreateObject();
            cJSON_AddItemToObject(m, "sender", build_sender_obj("security", pt->id));
            cJSON_AddStringToObject(m, "status", pt->status);
            cJSON_AddBoolToObject(m, "alarmed", pt->alarmed ? 1 : 0);
            cJSON_AddItemToArray(mods, m);
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "sensor.getSync") == 0 ||
        strcmp(method, "sensor.getStatus") == 0 ||
        strcmp(method, "sensor.getBypass") == 0) {
        const char *mid = extract_receiver_module_id(params);
        cJSON *res = cJSON_CreateObject();
        cJSON *mods = cJSON_AddArrayToObject(res, "modules");
        cJSON_AddStringToObject(res, "version", "1.0");
        ht_mutex_lock(&g_mutex);
        for (size_t i = 0; i < g_cfg->ht.alarm.sensor_count; ++i) {
            const ht_alarm_sensor_t *sn = &g_cfg->ht.alarm.sensors[i];
            if (mid && *mid && strcmp(sn->id, mid) != 0) continue;
            cJSON *m = cJSON_CreateObject();
            cJSON_AddItemToObject(m, "sender", build_sender_obj("security", sn->id));
            cJSON_AddStringToObject(m, "status", sn->status);
            cJSON_AddBoolToObject(m, "bypass", sn->bypassed ? 1 : 0);
            cJSON_AddItemToArray(mods, m);
        }
        ht_mutex_unlock(&g_mutex);
        return make_rpc_result(id_str, res);
    }

    if (strcmp(method, "centralUnit.activateScene") == 0) {
        const cJSON *p0 = first_param_obj(params);
        const cJSON *pin_j = cJSON_GetObjectItemCaseSensitive(p0, "pin");
        const char *pin = cJSON_IsString(pin_j) ? pin_j->valuestring : "";
        bool pin_ok = alarm_pin_matches(g_cfg->ht.alarm.pin, pin);
        const cJSON *scenes = cJSON_GetObjectItemCaseSensitive(p0, "scenes");
        const cJSON *s0 = cJSON_IsArray(scenes) ? cJSON_GetArrayItem(scenes, 0) : NULL;
        const cJSON *num_j = cJSON_GetObjectItemCaseSensitive(s0, "number");
        int num = cJSON_IsNumber(num_j) ? (int)num_j->valuedouble : 0;
        if (g_verbose) {
            printf("[HomeTouch ALARM] activateScene pin_ok=%d pin_len=%zu num=%d\n",
                   pin_ok ? 1 : 0, strlen(pin), num);
            fflush(stdout);
        }
        if (!pin_ok) {
            return make_rpc_error(id_str, -32001, "Wrong PIN");
        }
        char target_eid[96] = {0};
        ht_mutex_lock(&g_mutex);
        if (num >= 1 && (size_t)num <= g_cfg->ht.alarm.partition_count) {
            safe_copy(target_eid, sizeof(target_eid), g_cfg->ht.alarm.partitions[num - 1].ha_entity);
        }
        ht_mutex_unlock(&g_mutex);
        if (target_eid[0] != '\0') {
            ha_call_alarm_service(target_eid, "alarm_arm_away", NULL);
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        return make_rpc_error(id_str, -32099, "alarm scene not found");
    }

    if (strcmp(method, "sensor.setBypass") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *pin_j = cJSON_GetObjectItemCaseSensitive(p0, "pin");
        const char *pin = cJSON_IsString(pin_j) ? pin_j->valuestring : "";
        bool pin_ok = alarm_pin_matches(g_cfg->ht.alarm.pin, pin);
        if (g_verbose) {
            printf("[HomeTouch ALARM] setBypass pin_ok=%d pin_len=%zu mid=%s\n",
                   pin_ok ? 1 : 0, strlen(pin), mid ? mid : "NULL");
            fflush(stdout);
        }
        if (!pin_ok) {
            return make_rpc_error(id_str, -32001, "Wrong PIN");
        }
        const cJSON *byp_j = cJSON_GetObjectItemCaseSensitive(p0, "bypass");
        bool byp = false;
        if (cJSON_IsBool(byp_j)) byp = cJSON_IsTrue(byp_j);
        else if (cJSON_IsString(byp_j)) byp = (ci_strstr(byp_j->valuestring, "true") != NULL);
        bool found = false;
        ht_mutex_lock(&g_mutex);
        for (size_t i = 0; i < g_cfg->ht.alarm.sensor_count; ++i) {
            if (mid && strcmp(g_cfg->ht.alarm.sensors[i].id, mid) == 0) {
                g_cfg->ht.alarm.sensors[i].bypassed = byp;
                broadcast_alarm_sensor_locked(&g_cfg->ht.alarm.sensors[i]);
                found = true;
                break;
            }
        }
        ht_mutex_unlock(&g_mutex);
        if (found) return make_rpc_result(id_str, cJSON_CreateTrue());
        return make_rpc_error(id_str, -32099, "sensor not found");
    }

    if (strcmp(method, "partition.setStatus") == 0) {
        const char *mid = extract_receiver_module_id(params);
        const cJSON *p0 = first_param_obj(params);
        const cJSON *pin_j = cJSON_GetObjectItemCaseSensitive(p0, "pin");
        const char *pin = cJSON_IsString(pin_j) ? pin_j->valuestring : "";
        bool pin_ok = alarm_pin_matches(g_cfg->ht.alarm.pin, pin);
        if (g_verbose) {
            printf("[HomeTouch ALARM] partition.setStatus pin_ok=%d pin_len=%zu mid=%s\n",
                   pin_ok ? 1 : 0, strlen(pin), mid ? mid : "NULL");
            fflush(stdout);
        }
        if (!pin_ok) {
            return make_rpc_error(id_str, -32001, "Wrong PIN");
        }
        const cJSON *st_j = cJSON_GetObjectItemCaseSensitive(p0, "status");
        const char *st = cJSON_IsString(st_j) ? st_j->valuestring : "disarm";
        const char *svc = (ci_strstr(st, "disarm") != NULL) ? "alarm_disarm" : "alarm_arm_away";
        char target_eid[96] = {0};
        ht_mutex_lock(&g_mutex);
        for (size_t i = 0; i < g_cfg->ht.alarm.partition_count; ++i) {
            if (mid && strcmp(g_cfg->ht.alarm.partitions[i].id, mid) == 0) {
                safe_copy(target_eid, sizeof(target_eid), g_cfg->ht.alarm.partitions[i].ha_entity);
                break;
            }
        }
        ht_mutex_unlock(&g_mutex);
        if (target_eid[0] != '\0') {
            ha_call_alarm_service(target_eid, svc, NULL);
            return make_rpc_result(id_str, cJSON_CreateTrue());
        }
        return make_rpc_error(id_str, -32099, "partition not found");
    }

    if (strcmp(method, "plant.startScan") == 0) {
        return make_rpc_result(id_str, cJSON_CreateTrue());
    }

    return make_rpc_error(id_str, -32601, "Method not found.");
}

static bool ssl_write_all(SSL *ssl, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int n = SSL_write(ssl, buf + sent, (int)(len - sent));
        if (n <= 0) {
            int err = SSL_get_error(ssl, n);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) continue;
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

static void ws_send_frame(SSL *ssl, uint8_t opcode, const uint8_t *payload, size_t len) {
    uint8_t hdr[10];
    size_t hlen = 0;
    hdr[hlen++] = (uint8_t)(0x80u | (opcode & 0x0Fu));
    if (len < 126) {
        hdr[hlen++] = (uint8_t)len;
    } else if (len < 65536) {
        hdr[hlen++] = 126;
        hdr[hlen++] = (uint8_t)((len >> 8) & 0xFFu);
        hdr[hlen++] = (uint8_t)(len & 0xFFu);
    } else {
        hdr[hlen++] = 127;
        for (int i = 7; i >= 0; --i) {
            hdr[hlen++] = (uint8_t)((len >> (i * 8)) & 0xFFu);
        }
    }
    if (!ssl_write_all(ssl, (const char *)hdr, hlen)) return;
    if (len > 0) ssl_write_all(ssl, (const char *)payload, len);
}

static void ws_send_text(SSL *ssl, const char *txt) {
    if (!txt) return;
    ws_send_frame(ssl, 0x01, (const uint8_t *)txt, strlen(txt));
}

static void base64_encode(const uint8_t *in, size_t in_len, char *out, size_t out_cap) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < in_len && o + 4 < out_cap; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < in_len) v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < in_len) v |= (uint32_t)in[i + 2];
        out[o++] = b64[(v >> 18) & 0x3F];
        out[o++] = b64[(v >> 12) & 0x3F];
        out[o++] = (i + 1 < in_len) ? b64[(v >> 6) & 0x3F] : '=';
        out[o++] = (i + 2 < in_len) ? b64[v & 0x3F] : '=';
    }
    out[o] = '\0';
}

static void send_http_response(SSL *ssl, int status_code, const char *status_text, const char *body) {
    char hdr[512];
    size_t blen = body ? strlen(body) : 0;
    int hlen = snprintf(hdr, sizeof(hdr),
                        "HTTP/1.1 %d %s\r\n"
                        "Content-Type: application/json\r\n"
                        "Content-Length: %zu\r\n"
                        "Connection: close\r\n\r\n",
                        status_code, status_text, blen);
    if (hlen > 0) {
        ssl_write_all(ssl, hdr, (size_t)hlen);
        if (blen > 0) ssl_write_all(ssl, body, blen);
    }
}

static bool extract_http_header(const char *headers, const char *name, char *out, size_t cap) {
    const char *p = headers;
    size_t nlen = strlen(name);
    while (p && *p) {
        const char *eol = strstr(p, "\r\n");
        size_t line_len = eol ? (size_t)(eol - p) : strlen(p);
        if (line_len == 0) break;
        if (line_len > nlen + 1) {
            bool match = true;
            for (size_t i = 0; i < nlen; ++i) {
                if (tolower((unsigned char)p[i]) != tolower((unsigned char)name[i])) {
                    match = false;
                    break;
                }
            }
            if (match && p[nlen] == ':') {
                const char *v = p + nlen + 1;
                while (*v == ' ' || *v == '\t') v++;
                size_t vlen = (size_t)(p + line_len - v);
                while (vlen > 0 && (v[vlen - 1] == ' ' || v[vlen - 1] == '\t')) vlen--;
                if (vlen >= cap) vlen = cap - 1;
                memcpy(out, v, vlen);
                out[vlen] = '\0';
                return true;
            }
        }
        if (!eol) break;
        p = eol + 2;
    }
    return false;
}

static void drop_ht_client(ht_client_t *c) {
    if (!c || !c->used) return;
    if (c->ssl) {
        SSL_shutdown(c->ssl);
        SSL_free(c->ssl);
    }
    if (c->fd != HT_INVALID_SOCK) {
        ht_close_sock(c->fd);
    }
    memset(c, 0, sizeof(*c));
    c->fd = HT_INVALID_SOCK;
}

static bool handle_http_or_upgrade(ht_client_t *c) {
    c->rx_buf[c->rx_len] = '\0';
    char *hdr_end = strstr(c->rx_buf, "\r\n\r\n");
    if (!hdr_end) return true; /* need more data */

    size_t hdr_len = (size_t)(hdr_end - c->rx_buf);
    char upgrade_hdr[64] = {0};
    char ws_key[128] = {0};
    if (extract_http_header(c->rx_buf, "Upgrade", upgrade_hdr, sizeof(upgrade_hdr)) &&
        ci_strcmp(upgrade_hdr, "websocket") == 0 &&
        extract_http_header(c->rx_buf, "Sec-WebSocket-Key", ws_key, sizeof(ws_key))) {
        static const char ws_guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        char concat[256];
        snprintf(concat, sizeof(concat), "%s%s", ws_key, ws_guid);
        unsigned char sha1_buf[SHA_DIGEST_LENGTH];
        SHA1((const unsigned char *)concat, strlen(concat), sha1_buf);
        char accept_b64[64];
        base64_encode(sha1_buf, SHA_DIGEST_LENGTH, accept_b64, sizeof(accept_b64));

        char resp[512];
        int rlen = snprintf(resp, sizeof(resp),
                            "HTTP/1.1 101 Switching Protocols\r\n"
                            "Upgrade: websocket\r\n"
                            "Connection: Upgrade\r\n"
                            "Sec-WebSocket-Accept: %s\r\n\r\n",
                            accept_b64);
        if (rlen > 0) ssl_write_all(c->ssl, resp, (size_t)rlen);

        c->is_ws = true;
        c->ws_authed = false;
        generate_salt_hex(c->ws_salt);
        size_t consumed = hdr_len + 4;
        if (c->rx_len > consumed) {
            memmove(c->rx_buf, c->rx_buf + consumed, c->rx_len - consumed);
            c->rx_len -= consumed;
        } else {
            c->rx_len = 0;
        }

        char salt_push[256];
        snprintf(salt_push, sizeof(salt_push),
                 "{\"id\":\"gateway.onSalt\",\"jsonrpc\":\"2.0\",\"method\":\"gateway.onSalt\",\"params\":[{\"salt\":\"%s\"}]}",
                 c->ws_salt);
        ws_send_text(c->ssl, salt_push);
        own_server_log_event("HT", "EVT", "WSS connected", "gateway.onSalt sent");
        if (g_verbose) {
            printf("[HomeTouch WSS] Client connected, sent gateway.onSalt (%s)\n", c->ws_salt);
            fflush(stdout);
        }
        return true;
    }

    char cl_str[32] = {0};
    size_t content_len = 0;
    if (extract_http_header(c->rx_buf, "Content-Length", cl_str, sizeof(cl_str))) {
        long cl = strtol(cl_str, NULL, 10);
        if (cl < 0 || (size_t)cl > HT_RX_CAP - hdr_len - 4) {
            send_http_response(c->ssl, 413, "Payload Too Large", "{\"error\":\"too large\"}");
            return false;
        }
        content_len = (size_t)cl;
    }

    size_t total_needed = hdr_len + 4 + content_len;
    if (c->rx_len < total_needed) return true; /* wait for body */

    char *body = c->rx_buf + hdr_len + 4;
    char saved = body[content_len];
    body[content_len] = '\0';

    cJSON *req = cJSON_Parse(body);
    body[content_len] = saved;
    if (!req || !cJSON_IsObject(req)) {
        if (req) cJSON_Delete(req);
        send_http_response(c->ssl, 400, "Bad Request",
                           "{\"jsonrpc\":\"2.0\",\"id\":\"1\",\"error\":{\"code\":-32700,\"message\":\"Parsing JSON error\"}}");
        return false;
    }

    const cJSON *m_item = cJSON_GetObjectItemCaseSensitive(req, "method");
    const char *method = cJSON_IsString(m_item) ? m_item->valuestring : "";
    bool needs_auth = (strcmp(method, "gateway.getInfo") != 0 && strcmp(method, "gateway.getSalt") != 0);
    if (needs_auth) {
        char salted_hdr[128] = {0};
        if (!extract_http_header(c->rx_buf, "salted_hash", salted_hdr, sizeof(salted_hdr)) ||
            !verify_salted_hash(salted_hdr)) {
            cJSON_Delete(req);
            send_http_response(c->ssl, 401, "Unauthorized",
                               "{\"jsonrpc\":\"2.0\",\"id\":\"1\",\"error\":{\"code\":401,\"message\":\"Unauthorized\"}}");
            return false;
        }
    }

    own_server_log_event("HT", "RX", method, "HTTPS /services");
    if (g_verbose) {
        printf("[HomeTouch HTTPS] %s\n", method);
        fflush(stdout);
    }

    cJSON *resp = dispatch_jsonrpc(req, NULL);
    cJSON_Delete(req);
    char *resp_txt = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);
    own_server_log_event("HT", "TX", method, resp_txt ? resp_txt : "{}");
    send_http_response(c->ssl, 200, "OK", resp_txt ? resp_txt : "{}");
    if (resp_txt) cJSON_free(resp_txt);
    return false;
}

static bool handle_ws_frames(ht_client_t *c) {
    while (c->rx_len >= 2) {
        uint8_t b0 = (uint8_t)c->rx_buf[0];
        uint8_t b1 = (uint8_t)c->rx_buf[1];
        uint8_t opcode = (uint8_t)(b0 & 0x0Fu);
        bool masked = (b1 & 0x80u) != 0;
        uint64_t plen = (uint64_t)(b1 & 0x7Fu);
        size_t pos = 2;

        if (plen == 126) {
            if (c->rx_len < pos + 2) return true;
            plen = ((uint64_t)(uint8_t)c->rx_buf[pos] << 8) | (uint8_t)c->rx_buf[pos + 1];
            pos += 2;
        } else if (plen == 127) {
            if (c->rx_len < pos + 8) return true;
            plen = 0;
            for (int i = 0; i < 8; ++i) {
                plen = (plen << 8) | (uint8_t)c->rx_buf[pos + i];
            }
            pos += 8;
        }
        if (plen > HT_RX_CAP - 16) return false;

        uint8_t mask[4] = {0};
        if (masked) {
            if (c->rx_len < pos + 4) return true;
            memcpy(mask, c->rx_buf + pos, 4);
            pos += 4;
        }
        if (c->rx_len < pos + (size_t)plen) return true;

        char msg[HT_RX_CAP];
        memcpy(msg, c->rx_buf + pos, (size_t)plen);
        if (masked) {
            for (size_t i = 0; i < (size_t)plen; ++i) {
                msg[i] ^= (char)mask[i % 4];
            }
        }
        msg[plen] = '\0';

        size_t frame_len = pos + (size_t)plen;
        if (c->rx_len > frame_len) {
            memmove(c->rx_buf, c->rx_buf + frame_len, c->rx_len - frame_len);
            c->rx_len -= frame_len;
        } else {
            c->rx_len = 0;
        }

        if (opcode == 0x08) {
            ws_send_frame(c->ssl, 0x08, NULL, 0);
            return false;
        }
        if (opcode == 0x09) {
            ws_send_frame(c->ssl, 0x0A, (const uint8_t *)msg, (size_t)plen);
            continue;
        }
        if (opcode == 0x01) {
            cJSON *req = cJSON_Parse(msg);
            if (!req) continue;
            const cJSON *m_item = cJSON_GetObjectItemCaseSensitive(req, "method");
            const char *method = cJSON_IsString(m_item) ? m_item->valuestring : "";
            if (!c->ws_authed && strcmp(method, "gateway.setAuth") != 0 && strcmp(method, "gateway.getSalt") != 0) {
                const cJSON *id_item = cJSON_GetObjectItemCaseSensitive(req, "id");
                const char *id_str = cJSON_IsString(id_item) ? id_item->valuestring : "1";
                cJSON *err = make_rpc_error(id_str, 401, "Unauthorized");
                char *etxt = cJSON_PrintUnformatted(err);
                cJSON_Delete(err);
                if (etxt) {
                    ws_send_text(c->ssl, etxt);
                    cJSON_free(etxt);
                }
                cJSON_Delete(req);
                continue;
            }
            own_server_log_event("HT", "RX", method, "WSS request");
            if (g_verbose) {
                printf("[HomeTouch WSS] <- %s\n", method);
                fflush(stdout);
            }
            cJSON *resp = dispatch_jsonrpc(req, c);
            cJSON_Delete(req);
            char *rtxt = cJSON_PrintUnformatted(resp);
            cJSON_Delete(resp);
            if (rtxt) {
                own_server_log_event("HT", "TX", method, rtxt);
                ws_send_text(c->ssl, rtxt);
                cJSON_free(rtxt);
            }
        }
    }
    return true;
}

static SSL_CTX *create_ssl_ctx(const ht_config_t *ht) {
    SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx) return NULL;
    SSL_CTX_set_min_proto_version(ctx, TLS1_VERSION);
    SSL_CTX_set_cipher_list(ctx, "DEFAULT:@SECLEVEL=0");

    if (ht->tls_cert[0] != '\0' && ht->tls_key[0] != '\0') {
        if (SSL_CTX_use_certificate_file(ctx, ht->tls_cert, SSL_FILETYPE_PEM) != 1 ||
            SSL_CTX_use_PrivateKey_file(ctx, ht->tls_key, SSL_FILETYPE_PEM) != 1) {
            SSL_CTX_free(ctx);
            return NULL;
        }
        return ctx;
    }

    /* Generate self-signed RSA-2048 cert in memory (HomeTouch calls ignoreSslErrors) */
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, NULL);
    EVP_PKEY *pkey = NULL;
    if (!pctx || EVP_PKEY_keygen_init(pctx) <= 0 ||
        EVP_PKEY_CTX_set_rsa_keygen_bits(pctx, 2048) <= 0 ||
        EVP_PKEY_keygen(pctx, &pkey) <= 0) {
        if (pctx) EVP_PKEY_CTX_free(pctx);
        SSL_CTX_free(ctx);
        return NULL;
    }
    EVP_PKEY_CTX_free(pctx);

    X509 *x509 = X509_new();
    ASN1_INTEGER_set(X509_get_serialNumber(x509), 1);
    X509_gmtime_adj(X509_getm_notBefore(x509), 0);
    X509_gmtime_adj(X509_getm_notAfter(x509), 315360000L);
    X509_set_pubkey(x509, pkey);
    X509_NAME *name = X509_NAME_new();
    X509_NAME_add_entry_by_txt(name, "C", MBSTRING_ASC, (const unsigned char *)"IT", -1, -1, 0);
    X509_NAME_add_entry_by_txt(name, "O", MBSTRING_ASC, (const unsigned char *)"Bticino spa", -1, -1, 0);
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, (const unsigned char *)"MyHomeServer1", -1, -1, 0);
    X509_set_subject_name(x509, name);
    X509_set_issuer_name(x509, name);
    X509_NAME_free(name);
    X509_sign(x509, pkey, EVP_sha256());

    SSL_CTX_use_certificate(ctx, x509);
    SSL_CTX_use_PrivateKey(ctx, pkey);
    X509_free(x509);
    EVP_PKEY_free(pkey);
    return ctx;
}

#ifdef _WIN32
static DWORD WINAPI ht_server_worker(LPVOID arg)
#else
static void *ht_server_worker(void *arg)
#endif
{
    (void)arg;
    while (g_running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(g_listen_fd, &rfds);
        ht_sock_t max_fd = g_listen_fd;

        for (size_t i = 0; i < HT_MAX_CLIENTS; ++i) {
            if (!g_clients[i].used) continue;
            FD_SET(g_clients[i].fd, &rfds);
            if (g_clients[i].fd > max_fd) max_fd = g_clients[i].fd;

            /* Flush any pending WSS push notifications */
            if (g_clients[i].is_ws && g_clients[i].ws_authed) {
                char out_msg[1024];
                for (;;) {
                    bool has = false;
                    ht_mutex_lock(&g_mutex);
                    if (g_clients[i].ws_out_count > 0) {
                        safe_copy(out_msg, sizeof(out_msg), g_clients[i].ws_out[g_clients[i].ws_out_head]);
                        g_clients[i].ws_out_head = (g_clients[i].ws_out_head + 1) % HT_WS_OUT_CAP;
                        g_clients[i].ws_out_count--;
                        has = true;
                    }
                    ht_mutex_unlock(&g_mutex);
                    if (!has) break;
                    {
                        const char *mp = strstr(out_msg, "\"method\":\"");
                        char mname[64] = "WSS push";
                        if (mp) {
                            mp += 10;
                            const char *eq = strchr(mp, '"');
                            if (eq && (size_t)(eq - mp) < sizeof(mname)) {
                                memcpy(mname, mp, (size_t)(eq - mp));
                                mname[eq - mp] = '\0';
                            }
                        }
                        own_server_log_event("HT", "TX", mname, out_msg);
                    }
                    ws_send_text(g_clients[i].ssl, out_msg);
                }
            }
        }

        struct timeval tv = {0, 50000};
#ifdef _WIN32
        int r = select(0, &rfds, NULL, NULL, &tv);
#else
        int r = select((int)max_fd + 1, &rfds, NULL, NULL, &tv);
#endif
        if (r < 0) continue;

        if (r > 0 && FD_ISSET(g_listen_fd, &rfds)) {
            struct sockaddr_in peer;
            socklen_t plen = sizeof(peer);
            ht_sock_t cfd = accept(g_listen_fd, (struct sockaddr *)&peer, &plen);
            if (cfd != HT_INVALID_SOCK) {
                size_t limit = (g_cfg && g_cfg->ht.max_clients > 0 && g_cfg->ht.max_clients <= HT_MAX_CLIENTS)
                                   ? (size_t)g_cfg->ht.max_clients
                                   : HT_MAX_CLIENTS;
                size_t slot = HT_MAX_CLIENTS;
                for (size_t i = 0; i < limit; ++i) {
                    if (!g_clients[i].used) {
                        slot = i;
                        break;
                    }
                }
                if (slot == HT_MAX_CLIENTS) {
                    ht_close_sock(cfd);
                } else {
                    SSL *ssl = SSL_new(g_ssl_ctx);
                    SSL_set_fd(ssl, (int)cfd);
                    {
                        char ipbuf[32] = {0}, note[96];
                        inet_ntop(AF_INET, &peer.sin_addr, ipbuf, sizeof(ipbuf));
                        snprintf(note, sizeof(note), "Accept from %s:%u", ipbuf, (unsigned)ntohs(peer.sin_port));
                        own_server_log_event("HT", "EVT", "TCP Accept", note);
                        if (g_verbose) {
                            printf("[HomeTouch TCP] %s\n", note);
                            fflush(stdout);
                        }
                    }
                    if (SSL_accept(ssl) <= 0) {
                        if (g_verbose) {
                            fprintf(stderr, "[HomeTouch TLS] SSL_accept failed:\n");
                            ERR_print_errors_fp(stderr);
                            fflush(stderr);
                        }
                        SSL_free(ssl);
                        ht_close_sock(cfd);
                    } else {
                        memset(&g_clients[slot], 0, sizeof(g_clients[slot]));
                        g_clients[slot].used = true;
                        g_clients[slot].fd = cfd;
                        g_clients[slot].ssl = ssl;
                    }
                }
            }
        }

        for (size_t i = 0; i < HT_MAX_CLIENTS; ++i) {
            ht_client_t *c = &g_clients[i];
            if (!c->used || !FD_ISSET(c->fd, &rfds)) continue;
            if (c->rx_len + 1 >= HT_RX_CAP) {
                drop_ht_client(c);
                continue;
            }
            int n = SSL_read(c->ssl, c->rx_buf + c->rx_len, (int)(HT_RX_CAP - 1 - c->rx_len));
            if (n <= 0) {
                int err = SSL_get_error(c->ssl, n);
                if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) continue;
                {
                    char note[96];
                    snprintf(note, sizeof(note), "SSL_read closed (n=%d, err=%d, rx_len=%zu)", n, err, c->rx_len);
                    own_server_log_event("HT", "EVT", "TLS Closed", note);
                    if (g_verbose) {
                        printf("[HomeTouch TLS] %s\n", note);
                        fflush(stdout);
                    }
                }
                drop_ht_client(c);
                continue;
            }
            c->rx_len += (size_t)n;
            bool keep = c->is_ws ? handle_ws_frames(c) : handle_http_or_upgrade(c);
            if (!keep) {
                drop_ht_client(c);
            }
        }
    }
    return 0;
}

static size_t encode_dns_name(const char *fqdn, uint8_t *out, size_t cap) {
    size_t pos = 0;
    const char *p = fqdn;
    while (*p) {
        const char *dot = strchr(p, '.');
        size_t llen = dot ? (size_t)(dot - p) : strlen(p);
        if (llen == 0 || pos + 1 + llen >= cap) break;
        out[pos++] = (uint8_t)llen;
        memcpy(out + pos, p, llen);
        pos += llen;
        if (!dot) break;
        p = dot + 1;
    }
    if (pos < cap) out[pos++] = 0;
    return pos;
}

static struct in_addr detect_lan_ipv4(const char *bind_ip) {
    struct in_addr res;
    res.s_addr = htonl(INADDR_LOOPBACK);
    if (bind_ip && strcmp(bind_ip, "0.0.0.0") != 0 && inet_pton(AF_INET, bind_ip, &res) == 1) {
        return res;
    }
    ht_sock_t s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s != HT_INVALID_SOCK) {
        struct sockaddr_in dst;
        memset(&dst, 0, sizeof(dst));
        dst.sin_family = AF_INET;
        dst.sin_port = htons(53);
        inet_pton(AF_INET, "8.8.8.8", &dst.sin_addr);
        if (connect(s, (struct sockaddr *)&dst, sizeof(dst)) == 0) {
            struct sockaddr_in local;
            socklen_t llen = sizeof(local);
            if (getsockname(s, (struct sockaddr *)&local, &llen) == 0 && local.sin_addr.s_addr != 0) {
                res = local.sin_addr;
            }
        }
        ht_close_sock(s);
    }
    return res;
}

#ifdef _WIN32
static DWORD WINAPI ht_mdns_worker(LPVOID arg)
#else
static void *ht_mdns_worker(void *arg)
#endif
{
    (void)arg;
    ht_sock_t sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock == HT_INVALID_SOCK) return 0;

    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
#ifdef SO_REUSEPORT
    setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, (const char *)&reuse, sizeof(reuse));
#endif

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(5353);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        ht_close_sock(sock);
        return 0;
    }

    int loop = 0;
    setsockopt(sock, IPPROTO_IP, IP_MULTICAST_LOOP, (const char *)&loop, sizeof(loop));

    struct in_addr lan_ip = detect_lan_ipv4(g_bind_ip);
    struct ip_mreq mreq;
    memset(&mreq, 0, sizeof(mreq));
    inet_pton(AF_INET, "224.0.0.251", &mreq.imr_multiaddr);
    mreq.imr_interface = lan_ip;
    setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char *)&mreq, sizeof(mreq));
    setsockopt(sock, IPPROTO_IP, IP_MULTICAST_IF, (const char *)&lan_ip, sizeof(lan_ip));

    struct sockaddr_in mcast_dst;
    memset(&mcast_dst, 0, sizeof(mcast_dst));
    mcast_dst.sin_family = AF_INET;
    mcast_dst.sin_port = htons(5353);
    inet_pton(AF_INET, "224.0.0.251", &mcast_dst.sin_addr);

    while (g_running) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sock, &rfds);
        struct timeval tv = {0, 250000};
#ifdef _WIN32
        int r = select(0, &rfds, NULL, NULL, &tv);
#else
        int r = select((int)sock + 1, &rfds, NULL, NULL, &tv);
#endif
        if (r <= 0 || !FD_ISSET(sock, &rfds)) continue;

        uint8_t buf[512];
        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        int n = recvfrom(sock, (char *)buf, sizeof(buf), 0, (struct sockaddr *)&from, &flen);
        if (n < 12) continue;

        /* Only answer DNS queries (QR == 0) with QDCOUNT > 0; ignore all responses */
        if ((buf[2] & 0x80) != 0) continue;
        if (buf[4] == 0 && buf[5] == 0) continue;

        /* Check if query mentions "_netcom" */
        bool match = false;
        for (int i = 12; i + 7 < n; ++i) {
            if (memcmp(buf + i, "_netcom", 7) == 0) {
                match = true;
                break;
            }
        }
        if (!match) continue;
        {
            static time_t last_reply = 0;
            time_t now = time(NULL);
            if (now - last_reply < 2) continue;
            last_reply = now;
        }
        {
            char ipbuf[32] = {0}, note[96];
            inet_ntop(AF_INET, &from.sin_addr, ipbuf, sizeof(ipbuf));
            snprintf(note, sizeof(note), "Query _netcom from %s:%u", ipbuf, (unsigned)ntohs(from.sin_port));
            own_server_log_event("HT", "EVT", "mDNS Query", note);
            if (g_verbose) {
                printf("[HomeTouch mDNS] %s\n", note);
                fflush(stdout);
            }
        }

        uint8_t rsp[768];
        memset(rsp, 0, sizeof(rsp));
        rsp[2] = 0x84; /* QR=1, AA=1 */
        rsp[7] = 4;    /* ANCOUNT = 4 (PTR + TXT + SRV + A) */
        size_t pos = 12;

        char svc_inst[128];
        char host_fqdn[128];
        snprintf(svc_inst, sizeof(svc_inst), "MyHomeServer1-%s._netcom._tcp.local", g_cfg->ht.device_id);
        snprintf(host_fqdn, sizeof(host_fqdn), "MyHomeServer1-02-00-00-01-39-c1-%s.local", g_cfg->ht.device_id);

        /* 1. PTR _netcom._tcp.local -> svc_inst */
        pos += encode_dns_name("_netcom._tcp.local", rsp + pos, sizeof(rsp) - pos);
        rsp[pos++] = 0; rsp[pos++] = 12; /* PTR */
        rsp[pos++] = 0; rsp[pos++] = 1;  /* IN */
        rsp[pos++] = 0; rsp[pos++] = 0; rsp[pos++] = 0; rsp[pos++] = 120;
        uint8_t rdata[256];
        size_t rdlen = encode_dns_name(svc_inst, rdata, sizeof(rdata));
        rsp[pos++] = (uint8_t)(rdlen >> 8);
        rsp[pos++] = (uint8_t)(rdlen & 0xFFu);
        memcpy(rsp + pos, rdata, rdlen);
        pos += rdlen;

        /* 2. TXT svc_inst */
        pos += encode_dns_name(svc_inst, rsp + pos, sizeof(rsp) - pos);
        rsp[pos++] = 0; rsp[pos++] = 16; /* TXT */
        rsp[pos++] = 0; rsp[pos++] = 1;
        rsp[pos++] = 0; rsp[pos++] = 0; rsp[pos++] = 0; rsp[pos++] = 120;
        char txt1[48], txt2[48], txt3[48], txt4[48];
        snprintf(txt1, sizeof(txt1), "mac_address=02:00:00:01:39:c1");
        snprintf(txt2, sizeof(txt2), "fw_version=%s", g_cfg->ht.firmware_version);
        snprintf(txt3, sizeof(txt3), "device_id=%s", g_cfg->ht.device_id);
        snprintf(txt4, sizeof(txt4), "md=MyHomeServer1");
        const char *txts[4] = {txt1, txt2, txt3, txt4};
        rdlen = 0;
        for (int t = 0; t < 4; ++t) {
            size_t tl = strlen(txts[t]);
            rdata[rdlen++] = (uint8_t)tl;
            memcpy(rdata + rdlen, txts[t], tl);
            rdlen += tl;
        }
        rsp[pos++] = (uint8_t)(rdlen >> 8);
        rsp[pos++] = (uint8_t)(rdlen & 0xFFu);
        memcpy(rsp + pos, rdata, rdlen);
        pos += rdlen;

        /* 3. SRV svc_inst -> port, host_fqdn */
        pos += encode_dns_name(svc_inst, rsp + pos, sizeof(rsp) - pos);
        rsp[pos++] = 0; rsp[pos++] = 33; /* SRV */
        rsp[pos++] = 0; rsp[pos++] = 1;
        rsp[pos++] = 0; rsp[pos++] = 0; rsp[pos++] = 0; rsp[pos++] = 120;
        size_t hlen = encode_dns_name(host_fqdn, rdata + 6, sizeof(rdata) - 6);
        rdata[0] = 0; rdata[1] = 0; /* priority */
        rdata[2] = 0; rdata[3] = 0; /* weight */
        rdata[4] = (uint8_t)(g_cfg->ht.port >> 8);
        rdata[5] = (uint8_t)(g_cfg->ht.port & 0xFFu);
        rdlen = 6 + hlen;
        rsp[pos++] = (uint8_t)(rdlen >> 8);
        rsp[pos++] = (uint8_t)(rdlen & 0xFFu);
        memcpy(rsp + pos, rdata, rdlen);
        pos += rdlen;

        /* 4. A host_fqdn -> lan_ip */
        pos += encode_dns_name(host_fqdn, rsp + pos, sizeof(rsp) - pos);
        rsp[pos++] = 0; rsp[pos++] = 1; /* A */
        rsp[pos++] = 0; rsp[pos++] = 1;
        rsp[pos++] = 0; rsp[pos++] = 0; rsp[pos++] = 0; rsp[pos++] = 120;
        rsp[pos++] = 0; rsp[pos++] = 4;
        memcpy(rsp + pos, &lan_ip.s_addr, 4);
        pos += 4;

        sendto(sock, (const char *)rsp, (int)pos, 0, (struct sockaddr *)&from, flen);
        sendto(sock, (const char *)rsp, (int)pos, 0, (struct sockaddr *)&mcast_dst, sizeof(mcast_dst));
    }

    ht_close_sock(sock);
    return 0;
}

int hometouch_server_start(gateway_config_t *cfg, const char *bind_ip, bool verbose) {
    if (!cfg || !cfg->ht.enabled) return 0;
    if (g_running) return 0;

    g_cfg = cfg;
    g_verbose = verbose;
    safe_copy(g_bind_ip, sizeof(g_bind_ip), bind_ip ? bind_ip : "0.0.0.0");

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "HomeTouch: WSAStartup failed\n");
        return 1;
    }
#endif

    if (!g_mutex_inited) {
        ht_mutex_init(&g_mutex);
        g_mutex_inited = true;
    }

    g_ssl_ctx = create_ssl_ctx(&cfg->ht);
    if (!g_ssl_ctx) {
        fprintf(stderr, "HomeTouch: failed to initialize OpenSSL TLS context\n");
        return 1;
    }

    g_listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (g_listen_fd == HT_INVALID_SOCK) {
        fprintf(stderr, "HomeTouch: failed to create listening socket\n");
        SSL_CTX_free(g_ssl_ctx);
        g_ssl_ctx = NULL;
        return 1;
    }
    int opt = 1;
    setsockopt(g_listen_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(cfg->ht.port);
    if (strcmp(g_bind_ip, "0.0.0.0") == 0) {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, g_bind_ip, &addr.sin_addr) != 1) {
        ht_close_sock(g_listen_fd);
        g_listen_fd = HT_INVALID_SOCK;
        SSL_CTX_free(g_ssl_ctx);
        g_ssl_ctx = NULL;
        return 1;
    }

    if (bind(g_listen_fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(g_listen_fd, 16) != 0) {
        fprintf(stderr, "HomeTouch: failed to bind %s:%u\n", g_bind_ip, (unsigned)cfg->ht.port);
        ht_close_sock(g_listen_fd);
        g_listen_fd = HT_INVALID_SOCK;
        SSL_CTX_free(g_ssl_ctx);
        g_ssl_ctx = NULL;
        return 1;
    }

    for (size_t i = 0; i < HT_MAX_CLIENTS; ++i) {
        memset(&g_clients[i], 0, sizeof(g_clients[i]));
        g_clients[i].fd = HT_INVALID_SOCK;
    }

    g_running = true;
#ifdef _WIN32
    g_srv_thread = CreateThread(NULL, 0, ht_server_worker, NULL, 0, NULL);
    g_srv_thread_started = (g_srv_thread != NULL);
    if (cfg->ht.mdns) {
        g_mdns_thread = CreateThread(NULL, 0, ht_mdns_worker, NULL, 0, NULL);
        g_mdns_thread_started = (g_mdns_thread != NULL);
    }
#else
    g_srv_thread_started = (pthread_create(&g_srv_thread, NULL, ht_server_worker, NULL) == 0);
    if (cfg->ht.mdns) {
        g_mdns_thread_started = (pthread_create(&g_mdns_thread, NULL, ht_mdns_worker, NULL) == 0);
    }
#endif

    if (g_cfg->ha.url[0] != '\0' && g_cfg->ha.token[0] != '\0') {
        ha_sync_once();
#ifdef _WIN32
        g_ha_thread = CreateThread(NULL, 0, ha_sync_worker, NULL, 0, NULL);
        g_ha_thread_started = (g_ha_thread != NULL);
        g_ha_cmd_thread = CreateThread(NULL, 0, ha_cmd_worker, NULL, 0, NULL);
        g_ha_cmd_thread_started = (g_ha_cmd_thread != NULL);
#else
        g_ha_thread_started = (pthread_create(&g_ha_thread, NULL, ha_sync_worker, NULL) == 0);
        g_ha_cmd_thread_started = (pthread_create(&g_ha_cmd_thread, NULL, ha_cmd_worker, NULL) == 0);
#endif
        if (g_verbose) {
            printf("[HomeAssistant] Sync active for %s (%zu partitions, %zu sensors)\n",
                   g_cfg->ha.url, g_cfg->ht.alarm.partition_count, g_cfg->ht.alarm.sensor_count);
            fflush(stdout);
        }
    }

    /* Staggered startup polling of every configured SCS device so Web GUI shows real state after boot */
    ht_mutex_lock(&g_mutex);
    g_init_poll_head = g_init_poll_tail = g_init_poll_count = 0;
    g_init_poll_next_ms = (long long)ha_now_ms() + 1000LL;
    for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
        const ht_device_t *dv = &g_cfg->ht.devices[i];
        if (!dv->address[0]) continue;
        char q[64];
        if (strcmp(dv->device, "light") == 0) {
            snprintf(q, sizeof(q), "*#1*%s##", dv->address);
            push_init_poll_locked(q);
        } else if (strcmp(dv->device, "automation") == 0) {
            snprintf(q, sizeof(q), "*#2*%s##", dv->address);
            push_init_poll_locked(q);
        } else if (strcmp(dv->device, "thermostat") == 0 && !dv->ha_entity[0]) {
            snprintf(q, sizeof(q), "*#4*%s##", dv->address);
            push_init_poll_locked(q);
            snprintf(q, sizeof(q), "*#4*%s*0##", dv->address);
            push_init_poll_locked(q);
            snprintf(q, sizeof(q), "*#4*%s*14##", dv->address);
            push_init_poll_locked(q);
        } else if (strcmp(dv->device, "energy") == 0) {
            static const int dims[4] = {113, 51, 53, 54};
            for (int k = 0; k < 4; ++k) {
                snprintf(q, sizeof(q), "*#18*%s*%d##", dv->address, dims[k]);
                push_init_poll_locked(q);
            }
        }
    }
    ht_mutex_unlock(&g_mutex);

    printf("HomeTouch HTTPS/WSS server listening on %s:%u (deviceId=%s, devices=%zu, mdns=%s)\n",
           g_bind_ip, (unsigned)cfg->ht.port, cfg->ht.device_id,
           cfg->ht.device_count, cfg->ht.mdns ? "on" : "off");
    return 0;
}

void hometouch_server_stop(void) {
    if (!g_running) return;
    g_running = false;
#ifdef _WIN32
    if (g_srv_thread_started) {
        WaitForSingleObject(g_srv_thread, 3000);
        CloseHandle(g_srv_thread);
        g_srv_thread_started = false;
    }
    if (g_mdns_thread_started) {
        WaitForSingleObject(g_mdns_thread, 3000);
        CloseHandle(g_mdns_thread);
        g_mdns_thread_started = false;
    }
#else
    if (g_srv_thread_started) {
        pthread_join(g_srv_thread, NULL);
        g_srv_thread_started = false;
    }
    if (g_mdns_thread_started) {
        pthread_join(g_mdns_thread, NULL);
        g_mdns_thread_started = false;
    }
#endif
#ifdef _WIN32
    if (g_ha_thread_started) {
        WaitForSingleObject(g_ha_thread, 3000);
        CloseHandle(g_ha_thread);
        g_ha_thread_started = false;
    }
    if (g_ha_cmd_thread_started) {
        WaitForSingleObject(g_ha_cmd_thread, 3000);
        CloseHandle(g_ha_cmd_thread);
        g_ha_cmd_thread_started = false;
    }
#else
    if (g_ha_thread_started) {
        pthread_join(g_ha_thread, NULL);
        g_ha_thread_started = false;
    }
    if (g_ha_cmd_thread_started) {
        pthread_join(g_ha_cmd_thread, NULL);
        g_ha_cmd_thread_started = false;
    }
#endif
    for (size_t i = 0; i < HT_MAX_CLIENTS; ++i) {
        drop_ht_client(&g_clients[i]);
    }
    if (g_listen_fd != HT_INVALID_SOCK) {
        ht_close_sock(g_listen_fd);
        g_listen_fd = HT_INVALID_SOCK;
    }
    if (g_ssl_ctx) {
        SSL_CTX_free(g_ssl_ctx);
        g_ssl_ctx = NULL;
    }
#ifdef _WIN32
    WSACleanup();
#endif
}

char *hometouch_get_live_state_json(void) {
    cJSON *root = cJSON_CreateObject();
    if (!g_cfg) {
        cJSON_AddBoolToObject(root, "enabled", false);
        char *s = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);
        return s;
    }

    ht_mutex_lock(&g_mutex);
    cJSON_AddBoolToObject(root, "enabled", g_cfg->ht.enabled);
    cJSON_AddBoolToObject(root, "ha_ws_connected", g_ha_ws_connected);

    int ht_c = 0;
    for (size_t i = 0; i < HT_MAX_CLIENTS; ++i) {
        if (g_clients[i].used && g_clients[i].is_ws && g_clients[i].ws_authed) ht_c++;
    }
    cJSON_AddNumberToObject(root, "ht_clients", ht_c);

    cJSON *devs = cJSON_AddArrayToObject(root, "devices");
    for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
        const ht_device_t *d = &g_cfg->ht.devices[i];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", d->id);
        cJSON_AddStringToObject(o, "name", d->name);
        cJSON_AddStringToObject(o, "device", d->device);
        cJSON_AddStringToObject(o, "type", d->type);
        cJSON_AddStringToObject(o, "address", d->address);
        cJSON_AddStringToObject(o, "own_cmd", d->own_cmd);
        cJSON_AddStringToObject(o, "ha_entity", d->ha_entity);
        cJSON_AddStringToObject(o, "floor",
            (d->floor_idx >= 0 && (size_t)d->floor_idx < g_cfg->ht.floor_count) ? g_cfg->ht.floors[d->floor_idx].name : "");
        cJSON_AddStringToObject(o, "room",
            (d->room_idx >= 0 && (size_t)d->room_idx < g_cfg->ht.room_count) ? g_cfg->ht.rooms[d->room_idx].name : "");
        cJSON_AddBoolToObject(o, "is_on", d->is_on);
        cJSON_AddNumberToObject(o, "level", d->level);
        cJSON_AddStringToObject(o, "action", d->action);
        cJSON_AddNumberToObject(o, "temp_c", d->temp_c);
        cJSON_AddNumberToObject(o, "setpoint_c", d->setpoint_c);
        cJSON_AddStringToObject(o, "mode", d->mode);
        cJSON_AddStringToObject(o, "function", d->function);
        cJSON_AddStringToObject(o, "active_function", d->active_function);
        cJSON_AddStringToObject(o, "fan_speed", d->fan_speed);
        cJSON_AddNumberToObject(o, "power_w", d->power_w);
        cJSON_AddNumberToObject(o, "energy_total_wh", d->energy_total_wh);
        cJSON_AddNumberToObject(o, "energy_day_wh", d->energy_day_wh);
        cJSON_AddNumberToObject(o, "energy_month_wh", d->energy_month_wh);
        cJSON_AddStringToObject(o, "player_status", d->player_status[0] ? d->player_status : "stop");
        cJSON_AddBoolToObject(o, "player_mute", d->player_mute);
        cJSON_AddStringToObject(o, "player_source", d->player_source[0] ? d->player_source : "library");
        cJSON_AddStringToObject(o, "player_track", d->player_track);
        cJSON_AddStringToObject(o, "player_artist", d->player_artist);
        cJSON_AddStringToObject(o, "player_album", d->player_album);
        cJSON_AddStringToObject(o, "player_radio", d->player_radio);
        cJSON_AddItemToArray(devs, o);
    }

    cJSON *al = cJSON_AddObjectToObject(root, "alarm");
    cJSON_AddBoolToObject(al, "enabled", g_cfg->ht.alarm.enabled);
    cJSON_AddStringToObject(al, "name", g_cfg->ht.alarm.name);
    cJSON_AddBoolToObject(al, "armed", g_cfg->ht.alarm.armed);
    cJSON_AddBoolToObject(al, "alarmed", g_cfg->ht.alarm.alarmed);
    cJSON_AddBoolToObject(al, "fault_power", g_cfg->ht.alarm.fault_power);
    cJSON_AddBoolToObject(al, "fault_battery", g_cfg->ht.alarm.fault_battery);
    cJSON_AddBoolToObject(al, "fault_gsm", g_cfg->ht.alarm.fault_gsm);

    cJSON *parts = cJSON_AddArrayToObject(al, "partitions");
    for (size_t i = 0; i < g_cfg->ht.alarm.partition_count; ++i) {
        const ht_alarm_partition_t *pt = &g_cfg->ht.alarm.partitions[i];
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "id", pt->id);
        cJSON_AddStringToObject(p, "name", pt->name);
        cJSON_AddStringToObject(p, "ha_entity", pt->ha_entity);
        cJSON_AddStringToObject(p, "status", pt->status);
        cJSON_AddBoolToObject(p, "alarmed", pt->alarmed);
        cJSON_AddItemToArray(parts, p);
    }

    cJSON *sens = cJSON_AddArrayToObject(al, "sensors");
    for (size_t i = 0; i < g_cfg->ht.alarm.sensor_count; ++i) {
        const ht_alarm_sensor_t *sn = &g_cfg->ht.alarm.sensors[i];
        cJSON *s = cJSON_CreateObject();
        cJSON_AddStringToObject(s, "id", sn->id);
        cJSON_AddStringToObject(s, "name", sn->name);
        cJSON_AddStringToObject(s, "ha_entity", sn->ha_entity);
        cJSON_AddStringToObject(s, "status", sn->status);
        cJSON_AddBoolToObject(s, "bypassed", sn->bypassed);
        cJSON_AddItemToArray(sens, s);
    }
    ht_mutex_unlock(&g_mutex);

    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

bool hometouch_web_control_device(const char *id, const char *action, double value, const char *str_val) {
    if (!g_cfg || !id || !action) return false;
    char dev_type[24] = {0};
    char addr[24] = {0};
    char own_cmd[64] = {0};
    char ha_eid[96] = {0};
    bool found = false;

    ht_mutex_lock(&g_mutex);
    for (size_t i = 0; i < g_cfg->ht.device_count; ++i) {
        ht_device_t *d = &g_cfg->ht.devices[i];
        if (strcmp(d->id, id) == 0) {
            snprintf(dev_type, sizeof(dev_type), "%s", d->device);
            snprintf(addr, sizeof(addr), "%s", d->address);
            snprintf(own_cmd, sizeof(own_cmd), "%s", d->own_cmd);
            snprintf(ha_eid, sizeof(ha_eid), "%s", d->ha_entity);
            found = true;
            if (strcmp(dev_type, "light") == 0) {
                if (strcmp(action, "on") == 0) { d->is_on = true; d->level = 100; }
                else if (strcmp(action, "off") == 0) { d->is_on = false; d->level = 0; }
                else if (strcmp(action, "level") == 0) {
                    int lv = (int)value;
                    if (lv < 0) lv = 0;
                    if (lv > 100) lv = 100;
                    d->level = lv;
                    d->is_on = (lv > 0);
                }
                broadcast_device_event_locked(d, "light.onSync");
            } else if (strcmp(dev_type, "automation") == 0) {
                if (strcmp(action, "up") == 0 || strcmp(action, "down") == 0 || strcmp(action, "stop") == 0) {
                    snprintf(d->action, sizeof(d->action), "%s", action);
                } else if (strcmp(action, "level") == 0) {
                    int lv = (int)value;
                    if (lv < 0) lv = 0;
                    if (lv > 100) lv = 100;
                    d->level = lv;
                }
                broadcast_device_event_locked(d, "automation.onAction");
            } else if (strcmp(dev_type, "thermostat") == 0) {
                if (strcmp(action, "setpoint") == 0) {
                    d->setpoint_c = value;
                    broadcast_device_event_locked(d, "thermostat.onSetPoint");
                } else if (strcmp(action, "mode") == 0 && str_val) {
                    snprintf(d->mode, sizeof(d->mode), "%s", str_val);
                    broadcast_device_event_locked(d, "thermostat.onMode");
                }
            } else if (strcmp(dev_type, "player") == 0) {
                if (strcmp(action, "play") == 0 || strcmp(action, "pause") == 0 || strcmp(action, "stop") == 0) {
                    safe_copy(d->player_status, sizeof(d->player_status), action);
                    broadcast_device_event_locked(d, "player.onStatus");
                } else if (strcmp(action, "volume") == 0) {
                    int lv = (int)value;
                    if (lv < 0) lv = 0;
                    if (lv > 100) lv = 100;
                    d->level = lv;
                    broadcast_device_event_locked(d, "player.onVolume");
                } else if (strcmp(action, "mute") == 0 || strcmp(action, "unmute") == 0) {
                    d->player_mute = (strcmp(action, "mute") == 0);
                    broadcast_device_event_locked(d, "player.onMute");
                }
            }
            break;
        }
    }
    ht_mutex_unlock(&g_mutex);
    if (!found) return false;

    char own[OWN_MAX_FRAME_LEN] = {0};
    if (strcmp(dev_type, "light") == 0) {
        if (strcmp(action, "on") == 0) snprintf(own, sizeof(own), "*1*1*%s##", addr);
        else if (strcmp(action, "off") == 0) snprintf(own, sizeof(own), "*1*0*%s##", addr);
        else if (strcmp(action, "level") == 0) {
            int lv = (int)value;
            int what = (lv <= 0) ? 0 : (lv >= 100 ? 10 : (lv + 9) / 10);
            if (what == 1) what = 2;
            snprintf(own, sizeof(own), "*1*%d*%s##", what, addr);
        }
        if (own[0]) push_own_cmd(own);
        return true;
    }
    if (strcmp(dev_type, "automation") == 0) {
        if (strcmp(action, "up") == 0) snprintf(own, sizeof(own), "*2*1*%s##", addr);
        else if (strcmp(action, "down") == 0) snprintf(own, sizeof(own), "*2*2*%s##", addr);
        else if (strcmp(action, "stop") == 0) snprintf(own, sizeof(own), "*2*0*%s##", addr);
        if (own[0]) push_own_cmd(own);
        return true;
    }
    if (strcmp(dev_type, "scene") == 0) {
        if (ha_eid[0]) ha_trigger_scene_entity(ha_eid);
        else if (own_cmd[0]) push_own_cmd(own_cmd);
        else if (addr[0]) {
            snprintf(own, sizeof(own), "*15*01*%s##", addr);
            push_own_cmd(own);
        }
        return true;
    }
    if (strcmp(dev_type, "thermostat") == 0 && ha_eid[0]) {
        if (strcmp(action, "setpoint") == 0) {
            ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "heat");
            ha_call_climate_service(ha_eid, "set_temperature", "temperature", value, NULL);
        } else if (strcmp(action, "mode") == 0 && str_val) {
            if (strcmp(str_val, "off") == 0) {
                ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "off");
            } else if (strcmp(str_val, "frost") == 0 || strcmp(str_val, "eco") == 0 ||
                       strcmp(str_val, "comfort") == 0 || strcmp(str_val, "boost") == 0) {
                ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "heat");
                ha_call_climate_service(ha_eid, "set_preset_mode", "preset_mode", 0.0, str_val);
            } else {
                ha_call_climate_service(ha_eid, "set_hvac_mode", "hvac_mode", 0.0, "heat");
            }
        }
        return true;
    }
    if (strcmp(dev_type, "player") == 0) {
        if (ha_eid[0]) {
            if (strcmp(action, "play") == 0) ha_call_media_player_service(ha_eid, "media_play", NULL, 0.0, false, false);
            else if (strcmp(action, "pause") == 0) ha_call_media_player_service(ha_eid, "media_pause", NULL, 0.0, false, false);
            else if (strcmp(action, "stop") == 0) ha_call_media_player_service(ha_eid, "media_stop", NULL, 0.0, false, false);
            else if (strcmp(action, "next") == 0) ha_call_media_player_service(ha_eid, "media_next_track", NULL, 0.0, false, false);
            else if (strcmp(action, "prev") == 0) ha_call_media_player_service(ha_eid, "media_previous_track", NULL, 0.0, false, false);
            else if (strcmp(action, "volume") == 0) {
                int lv = (int)value;
                if (lv < 0) lv = 0;
                if (lv > 100) lv = 100;
                ha_call_media_player_service(ha_eid, "volume_set", "volume_level", (double)lv / 100.0, false, false);
            } else if (strcmp(action, "mute") == 0 || strcmp(action, "unmute") == 0) {
                ha_call_media_player_service(ha_eid, "volume_mute", "is_volume_muted", 0.0, true, strcmp(action, "mute") == 0);
            }
        }
        return true;
    }
    return false;
}

bool hometouch_web_control_alarm(const char *kind, const char *id, const char *action) {
    if (!g_cfg || !kind || !id || !action) return false;
    char target_eid[96] = {0};
    ht_mutex_lock(&g_mutex);
    if (strcmp(kind, "partition") == 0) {
        for (size_t i = 0; i < g_cfg->ht.alarm.partition_count; ++i) {
            if (strcmp(g_cfg->ht.alarm.partitions[i].id, id) == 0) {
                snprintf(target_eid, sizeof(target_eid), "%s", g_cfg->ht.alarm.partitions[i].ha_entity);
                break;
            }
        }
    } else if (strcmp(kind, "sensor") == 0) {
        for (size_t i = 0; i < g_cfg->ht.alarm.sensor_count; ++i) {
            if (strcmp(g_cfg->ht.alarm.sensors[i].id, id) == 0) {
                snprintf(target_eid, sizeof(target_eid), "%s", g_cfg->ht.alarm.sensors[i].bypass_entity);
                break;
            }
        }
    }
    ht_mutex_unlock(&g_mutex);
    if (!target_eid[0]) return false;

    if (strcmp(kind, "partition") == 0) {
        if (strcmp(action, "arm") == 0) ha_call_alarm_service(target_eid, "alarm_arm_away", NULL);
        else if (strcmp(action, "disarm") == 0) ha_call_alarm_service(target_eid, "alarm_disarm", NULL);
        else return false;
        return true;
    }
    if (strcmp(kind, "sensor") == 0) {
        if (strcmp(action, "bypass_on") == 0 || strcmp(action, "bypass_off") == 0) {
            cJSON *b = cJSON_CreateObject();
            cJSON_AddStringToObject(b, "entity_id", target_eid);
            char *txt = cJSON_PrintUnformatted(b);
            cJSON_Delete(b);
            if (txt) {
                const char *svc = (strcmp(action, "bypass_on") == 0) ? "/api/services/switch/turn_on" : "/api/services/switch/turn_off";
                char *rsp = ha_http_request("POST", svc, txt);
                free(rsp);
                free(txt);
                return true;
            }
        }
    }
    return false;
}

char *hometouch_ha_fetch_states_json(void) {
    if (!g_cfg || !g_cfg->ha.url[0]) return NULL;
    char *raw = ha_http_request("GET", "/api/states", NULL);
    if (!raw) return NULL;
    cJSON *arr = cJSON_Parse(raw);
    free(raw);
    if (!arr || !cJSON_IsArray(arr)) {
        cJSON_Delete(arr);
        return NULL;
    }
    cJSON *out = cJSON_CreateArray();
    cJSON *it = NULL;
    cJSON_ArrayForEach(it, arr) {
        const cJSON *eid = cJSON_GetObjectItemCaseSensitive(it, "entity_id");
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(it, "state");
        const cJSON *attrs = cJSON_GetObjectItemCaseSensitive(it, "attributes");
        const cJSON *fn = attrs ? cJSON_GetObjectItemCaseSensitive(attrs, "friendly_name") : NULL;
        if (cJSON_IsString(eid) && eid->valuestring) {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "entity_id", eid->valuestring);
            cJSON_AddStringToObject(o, "state", (cJSON_IsString(st) && st->valuestring) ? st->valuestring : "");
            cJSON_AddStringToObject(o, "friendly_name", (cJSON_IsString(fn) && fn->valuestring) ? fn->valuestring : "");
            cJSON_AddItemToArray(out, o);
        }
    }
    cJSON_Delete(arr);
    char *res = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    return res;
}

/* =========================================================================
 * Home Assistant REST state push helper (used by vct_service fallback)
 * ========================================================================= */
void hometouch_ha_push_state(const char *entity_id, const char *state,
                             const char *friendly_name, const char *detail,
                             int src_addr, int dst_addr, int64_t ts_ms) {
    if (!g_cfg || !g_cfg->ha.url[0] || !entity_id || !entity_id[0]) return;
    char path[160];
    snprintf(path, sizeof(path), "/api/states/%s", entity_id);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "state", state ? state : "unknown");
    cJSON *attrs = cJSON_AddObjectToObject(root, "attributes");
    if (friendly_name && friendly_name[0]) cJSON_AddStringToObject(attrs, "friendly_name", friendly_name);
    if (detail && detail[0]) cJSON_AddStringToObject(attrs, "detail", detail);
    if (src_addr >= 0) cJSON_AddNumberToObject(attrs, "src_address", src_addr);
    if (dst_addr >= 0) cJSON_AddNumberToObject(attrs, "dst_address", dst_addr);
    cJSON_AddNumberToObject(attrs, "timestamp_ms", (double)ts_ms);
    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (body) {
        ha_post_async(path, body);
        free(body);
    }
}
