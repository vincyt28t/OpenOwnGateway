#include "own_server.h"
#include "hometouch_server.h"
#include "own_hmac.h"
#include "own_protocol.h"
#include "scs_translator.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define INVALID_SOCK INVALID_SOCKET
#define close_sock(s) closesocket(s)
typedef CRITICAL_SECTION own_mutex_t;
#define own_mutex_init(m) InitializeCriticalSection(m)
#define own_mutex_lock(m) EnterCriticalSection(m)
#define own_mutex_unlock(m) LeaveCriticalSection(m)
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int sock_t;
#define INVALID_SOCK (-1)
#define close_sock(s) close(s)
typedef pthread_mutex_t own_mutex_t;
static inline void own_mutex_init(own_mutex_t *m) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(m, &a);
    pthread_mutexattr_destroy(&a);
}
#define own_mutex_lock(m) pthread_mutex_lock(m)
#define own_mutex_unlock(m) pthread_mutex_unlock(m)
#endif

static bool g_verbose = false;

#define FRAME_RING_CAP 512
#define INJECT_Q_CAP   32

static own_mutex_t g_obs_mutex;
static bool g_obs_mutex_ready = false;
static own_frame_log_entry_t g_frame_ring[FRAME_RING_CAP];
static size_t g_frame_ring_head = 0;
static size_t g_frame_ring_count = 0;
static own_frame_log_entry_t g_btgw_ring[FRAME_RING_CAP];
static size_t g_btgw_ring_head = 0;
static size_t g_btgw_ring_count = 0;
static own_frame_log_entry_t g_local_ring[FRAME_RING_CAP];
static size_t g_local_ring_head = 0;
static size_t g_local_ring_count = 0;
static uint64_t g_frame_seq = 0;
static own_frame_log_cb_t g_frame_cb = NULL;
static void *g_frame_cb_ctx = NULL;

static char g_inject_own_q[INJECT_Q_CAP][OWN_MAX_FRAME_LEN];
static size_t g_inject_own_head = 0, g_inject_own_tail = 0, g_inject_own_count = 0;
static scs_frame_t g_inject_scs_q[INJECT_Q_CAP];
static size_t g_inject_scs_head = 0, g_inject_scs_tail = 0, g_inject_scs_count = 0;

static own_server_stats_t g_stats;
static int g_max_own_clients = 32;
static bool g_unknown_log_enabled = false;
static char g_unknown_log_path[260] = "unknown_frames.log";
static int g_unknown_local_after_left = 0;
static int g_unknown_btgw_after_left = 0;

static own_mutex_t g_deep_log_mutex;
static bool g_deep_log_mutex_ready = false;
static bool g_deep_log_enabled = false;
static char g_deep_log_path[260] = "deep_frames.log";
static char g_deep_log_ht_path[260] = "deep_hometouch.log";
static char g_deep_log_whos[128] = "";
static char g_deep_log_exclude_whos[128] = "";
static bool g_deep_log_include_btgw = false;
static bool g_deep_log_include_ht = false;

static bool g_ref_gw_enabled = false;
static char g_ref_gw_host[64] = "";
static uint16_t g_ref_gw_port = 20000;
static char g_ref_gw_password[64] = "";
static unsigned int g_ref_gw_gen = 0;
static bool g_ref_gw_thread_started = false;
static volatile bool g_ref_gw_stop = false;

static void ensure_obs_mutex(void) {
    if (!g_obs_mutex_ready) {
        own_mutex_init(&g_obs_mutex);
        g_obs_mutex_ready = true;
    }
    if (!g_deep_log_mutex_ready) {
        own_mutex_init(&g_deep_log_mutex);
        g_deep_log_mutex_ready = true;
    }
}

static long long now_epoch_ms(void) {
#ifdef _WIN32
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli;
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return (long long)((uli.QuadPart - 116444736000000000ULL) / 10000ULL);
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000LL + (long long)(tv.tv_usec / 1000);
#endif
}

static void safe_str_copy(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void own_server_set_verbose(bool verbose) {
    g_verbose = verbose;
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    g_stats.verbose = verbose;
    own_mutex_unlock(&g_obs_mutex);
}

bool own_server_get_verbose(void) {
    return g_verbose;
}

void own_server_set_max_clients(int max_clients) {
    if (max_clients < 1) max_clients = 1;
    if (max_clients > 32) max_clients = 32;
    g_max_own_clients = max_clients;
}

void own_server_set_unknown_log(bool enabled, const char *log_path) {
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    g_unknown_log_enabled = enabled;
    if (log_path && log_path[0]) {
        size_t n = strlen(log_path);
        if (n >= sizeof(g_unknown_log_path)) n = sizeof(g_unknown_log_path) - 1;
        memcpy(g_unknown_log_path, log_path, n);
        g_unknown_log_path[n] = '\0';
    }
    if (!enabled) {
        g_unknown_local_after_left = 0;
        g_unknown_btgw_after_left = 0;
    }
    own_mutex_unlock(&g_obs_mutex);
}

bool own_server_get_unknown_log(void) {
    return g_unknown_log_enabled;
}

static void ref_sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}

static bool ref_send_all(sock_t fd, const char *s) {
    size_t len = strlen(s);
    size_t off = 0;
    while (off < len) {
        int w = (int)send(fd, s + off, (int)(len - off), 0);
        if (w <= 0) return false;
        off += (size_t)w;
    }
    return true;
}

static bool ref_read_frame(sock_t fd, char *buf, size_t *rx_len, size_t buf_cap,
                           char *out_frame, size_t out_cap, unsigned int gen, int timeout_sec) {
    long long deadline = now_epoch_ms() + (long long)timeout_sec * 1000LL;
    while (!g_ref_gw_stop) {
        own_mutex_lock(&g_obs_mutex);
        bool changed = (!g_ref_gw_enabled || g_ref_gw_gen != gen);
        own_mutex_unlock(&g_obs_mutex);
        if (changed) return false;

        char *end = NULL;
        if (*rx_len >= 2) {
            for (size_t i = 0; i + 1 < *rx_len; ++i) {
                if (buf[i] == '#' && buf[i + 1] == '#') {
                    end = buf + i + 2;
                    break;
                }
            }
        }
        if (end) {
            size_t flen = (size_t)(end - buf);
            char *star = (char *)memchr(buf, '*', flen);
            if (star) {
                size_t real_len = (size_t)(end - star);
                if (real_len < out_cap) {
                    memcpy(out_frame, star, real_len);
                    out_frame[real_len] = '\0';
                } else {
                    out_frame[0] = '\0';
                }
            } else {
                out_frame[0] = '\0';
            }
            size_t rem = *rx_len - flen;
            if (rem > 0) memmove(buf, end, rem);
            *rx_len = rem;
            buf[*rx_len] = '\0';
            if (out_frame[0]) return true;
            continue;
        }

        if (timeout_sec > 0 && now_epoch_ms() >= deadline) return false;
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 500000;
        int sr = select((int)fd + 1, &rfds, NULL, NULL, &tv);
        if (sr < 0) {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            return false;
        }
        if (sr == 0) continue;
        if (*rx_len + 1 >= buf_cap) return false;
        int r = (int)recv(fd, buf + *rx_len, (int)(buf_cap - 1 - *rx_len), 0);
        if (r <= 0) return false;
        *rx_len += (size_t)r;
        buf[*rx_len] = '\0';
    }
    return false;
}

static sock_t ref_tcp_connect(const char *host, uint16_t port) {
    struct addrinfo hints, *res = NULL, *p = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char port_s[16];
    snprintf(port_s, sizeof(port_s), "%u", (unsigned)(port > 0 ? port : 20000));
    if (getaddrinfo(host, port_s, &hints, &res) != 0 || !res) return INVALID_SOCK;
    sock_t fd = INVALID_SOCK;
    for (p = res; p; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd == INVALID_SOCK) continue;
        if (connect(fd, p->ai_addr, (int)p->ai_addrlen) == 0) break;
        close_sock(fd);
        fd = INVALID_SOCK;
    }
    freeaddrinfo(res);
    return fd;
}

#ifdef _WIN32
static DWORD WINAPI ref_gw_worker(LPVOID arg)
#else
static void *ref_gw_worker(void *arg)
#endif
{
    (void)arg;
    while (!g_ref_gw_stop) {
        bool enabled = false;
        char host[64] = "";
        uint16_t port = 20000;
        char pwd[64] = "";
        unsigned int gen = 0;

        own_mutex_lock(&g_obs_mutex);
        enabled = g_ref_gw_enabled;
        safe_str_copy(host, sizeof(host), g_ref_gw_host);
        port = g_ref_gw_port > 0 ? g_ref_gw_port : 20000;
        safe_str_copy(pwd, sizeof(pwd), g_ref_gw_password);
        gen = g_ref_gw_gen;
        own_mutex_unlock(&g_obs_mutex);

        if (!enabled || !host[0]) {
            ref_sleep_ms(1000);
            continue;
        }

        sock_t fd = ref_tcp_connect(host, port);
        if (fd == INVALID_SOCK) {
            own_server_log_event("BT_GW", "SYS", "connect_failed", host);
            for (int w = 0; w < 10 && !g_ref_gw_stop; ++w) {
                own_mutex_lock(&g_obs_mutex);
                bool chg = (g_ref_gw_gen != gen || !g_ref_gw_enabled);
                own_mutex_unlock(&g_obs_mutex);
                if (chg) break;
                ref_sleep_ms(500);
            }
            continue;
        }

        char rx_buf[1024];
        size_t rx_len = 0;
        rx_buf[0] = '\0';
        char frame[OWN_MAX_FRAME_LEN];
        const char *fail_stage = "init_ack";
        bool ok = ref_read_frame(fd, rx_buf, &rx_len, sizeof(rx_buf), frame, sizeof(frame), gen, 5);
        if (ok && strcmp(frame, OWN_ACK) == 0) {
            fail_stage = "send_mon";
            ok = ref_send_all(fd, "*99*1##");
        } else {
            ok = false;
        }
        if (ok) {
            fail_stage = "wait_auth";
            ok = ref_read_frame(fd, rx_buf, &rx_len, sizeof(rx_buf), frame, sizeof(frame), gen, 5);
        }
        bool already_in_mon = false;
        if (ok && strcmp(frame, "*98*2##") == 0) {
            /* F461/MHS1/C300X HMAC SHA-256 handshake:
             * S->C: *98*2##  C->S: *#*1##  S->C: *#<Ra>##
             * C->S: *#<Rb>*<digest>##  S->C: *#<srv_proof>##  C->S: *#*1##  S->C: *#*1## */
            fail_stage = "hmac_ack_ra";
            ok = ref_send_all(fd, OWN_ACK);
            if (ok) {
                fail_stage = "hmac_wait_ra";
                ok = ref_read_frame(fd, rx_buf, &rx_len, sizeof(rx_buf), frame, sizeof(frame), gen, 5);
            }
            char resp[300];
            if (ok && pwd[0] && own_hmac_client_respond(pwd, frame, resp, sizeof(resp))) {
                fail_stage = "hmac_send_resp";
                ok = ref_send_all(fd, resp);
                if (ok) {
                    fail_stage = "hmac_wait_srv_proof";
                    ok = ref_read_frame(fd, rx_buf, &rx_len, sizeof(rx_buf), frame, sizeof(frame), gen, 5);
                }
                if (ok && strncmp(frame, "*#", 2) == 0 && strcmp(frame, OWN_ACK) != 0 && strcmp(frame, OWN_NACK) != 0) {
                    fail_stage = "hmac_send_final_ack";
                    ok = ref_send_all(fd, OWN_ACK);
                    if (ok) {
                        fail_stage = "hmac_wait_final_ack";
                        ok = ref_read_frame(fd, rx_buf, &rx_len, sizeof(rx_buf), frame, sizeof(frame), gen, 5);
                        if (ok && strcmp(frame, OWN_ACK) != 0 && strcmp(frame, OWN_NACK) != 0) {
                            /* Some gateways start streaming monitor events right after client final ACK */
                            already_in_mon = true;
                        }
                    }
                }
            } else {
                fail_stage = pwd[0] ? "hmac_bad_ra" : "hmac_no_pwd";
                ok = false;
            }
        } else if (ok && strncmp(frame, "*#", 2) == 0 && strcmp(frame, OWN_ACK) != 0 && strcmp(frame, OWN_NACK) != 0) {
            char resp[64];
            if (pwd[0] && own_open_calc_pass(pwd, frame, resp, sizeof(resp))) {
                fail_stage = "calcpass_send";
                ok = ref_send_all(fd, resp);
                if (ok) {
                    fail_stage = "calcpass_wait_ack";
                    ok = ref_read_frame(fd, rx_buf, &rx_len, sizeof(rx_buf), frame, sizeof(frame), gen, 5);
                }
            } else {
                fail_stage = pwd[0] ? "calcpass_bad_pwd" : "calcpass_no_pwd";
                ok = false;
            }
        }
        if (ok && (already_in_mon || strcmp(frame, OWN_ACK) == 0)) {
            own_server_log_event("BT_GW", "SYS", "monitor_connected", host);
            if (already_in_mon) {
                own_server_log_event("BT_GW", "MON", frame, host);
            }
            while (ref_read_frame(fd, rx_buf, &rx_len, sizeof(rx_buf), frame, sizeof(frame), gen, 0)) {
                if (strcmp(frame, OWN_ACK) == 0 || strcmp(frame, OWN_NACK) == 0) continue;
                own_server_log_event("BT_GW", "MON", frame, host);
            }
        } else {
            char note_buf[128];
            snprintf(note_buf, sizeof(note_buf), "%s (%s)", host, fail_stage);
            own_server_log_event("BT_GW", "SYS", "auth_failed", note_buf);
        }
        close_sock(fd);
        for (int w = 0; w < 10 && !g_ref_gw_stop; ++w) {
            own_mutex_lock(&g_obs_mutex);
            bool chg = (g_ref_gw_gen != gen || !g_ref_gw_enabled);
            own_mutex_unlock(&g_obs_mutex);
            if (chg) break;
            ref_sleep_ms(500);
        }
    }
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

static void ensure_ref_gw_thread(void) {
    if (g_ref_gw_thread_started) return;
    g_ref_gw_thread_started = true;
    g_ref_gw_stop = false;
#ifdef _WIN32
    HANDLE th = CreateThread(NULL, 0, ref_gw_worker, NULL, 0, NULL);
    if (th) CloseHandle(th);
#else
    pthread_t th;
    if (pthread_create(&th, NULL, ref_gw_worker, NULL) == 0) {
        pthread_detach(th);
    }
#endif
}

void own_server_set_ref_gateway(bool enabled, const char *host, uint16_t port, const char *password) {
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    g_ref_gw_enabled = enabled;
    safe_str_copy(g_ref_gw_host, sizeof(g_ref_gw_host), host ? host : "");
    g_ref_gw_port = (port > 0) ? port : 20000;
    safe_str_copy(g_ref_gw_password, sizeof(g_ref_gw_password), password ? password : "");
    g_ref_gw_gen++;
    if (enabled && g_ref_gw_host[0]) {
        ensure_ref_gw_thread();
    }
    own_mutex_unlock(&g_obs_mutex);
}

void own_server_set_deep_log(bool enabled, const char *log_path, const char *ht_log_path,
                             const char *include_whos, const char *exclude_whos,
                             bool include_btgw, bool include_ht) {
    ensure_obs_mutex();
    own_mutex_lock(&g_deep_log_mutex);
    g_deep_log_enabled = enabled;
    safe_str_copy(g_deep_log_path, sizeof(g_deep_log_path),
                  (log_path && log_path[0]) ? log_path : "deep_frames.log");
    safe_str_copy(g_deep_log_ht_path, sizeof(g_deep_log_ht_path),
                  (ht_log_path && ht_log_path[0]) ? ht_log_path : "deep_hometouch.log");
    safe_str_copy(g_deep_log_whos, sizeof(g_deep_log_whos), include_whos ? include_whos : "");
    safe_str_copy(g_deep_log_exclude_whos, sizeof(g_deep_log_exclude_whos), exclude_whos ? exclude_whos : "");
    g_deep_log_include_btgw = include_btgw;
    g_deep_log_include_ht = include_ht;
    own_mutex_unlock(&g_deep_log_mutex);
}

static bool deep_list_has_who(const char *list, int who) {
    if (!list || !*list || who < 0) return false;
    const char *p = list;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == ';') p++;
        if (!*p) break;
        char *endp = NULL;
        long v = strtol(p, &endp, 10);
        if (endp == p) {
            while (*p && *p != ',' && *p != ';' && *p != ' ' && *p != '\t') p++;
            continue;
        }
        if ((int)v == who) return true;
        p = endp;
    }
    return false;
}

static bool deep_who_allowed_locked(int who) {
    if (g_deep_log_exclude_whos[0] && who >= 0 && deep_list_has_who(g_deep_log_exclude_whos, who)) {
        return false;
    }
    if (g_deep_log_whos[0]) {
        return (who >= 0) && deep_list_has_who(g_deep_log_whos, who);
    }
    return true;
}

static int deep_extract_own_who(const char *raw) {
    if (!raw || raw[0] != '*') return -1;
    const char *p = raw + 1;
    if (*p == '#') {
        p++;
        /* Ignore ACK/NACK (*#*1## / *#*0##) */
        if (*p == '*') return -1;
    }
    if (*p < '0' || *p > '9') return -1;
    char *endp = NULL;
    long v = strtol(p, &endp, 10);
    if (endp == p || (*endp != '*' && *endp != '#')) return -1;
    if (v < 0 || v > 9999) return -1;
    if (v == 98 || v == 99) return -1;
    return (int)v;
}

static int deep_extract_scs_who(const scs_frame_t *f) {
    if (!f) return -1;
    if (f->len == SCS_EXT_LEN) {
        uint8_t sys = (uint8_t)(f->bytes[3] & 0x0F);
        switch (sys) {
            case 0x01: return 1;
            case 0x02: return 18;
            case 0x03: return 4;
            case 0x04: return 5;
            case 0x05: return 27;
            case 0x06: return 8;
            case 0x08: return 22;
            case 0x0F: return 13;
            default:   return -1;
        }
    }
    if (f->len == SCS_STD_LEN) {
        uint8_t des = f->bytes[1];
        if (des == 0xB3 || des == 0xB5 || des == 0x00 || (des >= 0x10 && des <= 0xAF)) {
            if (f->bytes[3] == 0x12 || f->bytes[3] == 0x15 || f->bytes[3] == 0x00 || f->bytes[3] == 0x01) {
                return 1;
            }
        }
        if (des == 0xB4 || des == 0x96 || des == 0xA6 || des == 0xB6) return 4;
        if (des == 0xB8) return 0;
        if (des == 0xB7 || des == 0xAA) return 3;
        if (des == 0xCD) return 15;
    }
    return -1;
}

static void deep_format_ts(long long ts_ms, char *out, size_t cap) {
    time_t sec = (time_t)(ts_ms / 1000LL);
    int ms = (int)(ts_ms % 1000LL);
    if (ms < 0) ms = 0;
    struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &sec);
#else
    localtime_r(&sec, &tmv);
#endif
    snprintf(out, cap, "%04d-%02d-%02d %02d:%02d:%02d.%03d",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec, ms);
}

static void deep_log_write(const char *proto, const char *dir, int who, const char *raw, const char *note) {
    ensure_obs_mutex();
    if (!proto || !dir || !raw) return;
    bool is_ht = (strcmp(proto, "HT") == 0);
    bool is_btgw = (strcmp(proto, "BT_GW") == 0);

    own_mutex_lock(&g_deep_log_mutex);
    if (!g_deep_log_enabled) {
        own_mutex_unlock(&g_deep_log_mutex);
        return;
    }
    if (is_ht) {
        if (!g_deep_log_include_ht) {
            own_mutex_unlock(&g_deep_log_mutex);
            return;
        }
        char ts[80];
        deep_format_ts(now_epoch_ms(), ts, sizeof(ts));
        FILE *fp = fopen(g_deep_log_ht_path, "a");
        if (fp) {
            fprintf(fp, "%s | HT %-3s | %s | %s\n", ts, dir, raw, note ? note : "");
            fclose(fp);
        }
        own_mutex_unlock(&g_deep_log_mutex);
        return;
    }
    if (is_btgw && !g_deep_log_include_btgw) {
        own_mutex_unlock(&g_deep_log_mutex);
        return;
    }
    if (!deep_who_allowed_locked(who)) {
        own_mutex_unlock(&g_deep_log_mutex);
        return;
    }
    char ts[80];
    deep_format_ts(now_epoch_ms(), ts, sizeof(ts));
    FILE *fp = fopen(g_deep_log_path, "a");
    if (fp) {
        if (who >= 0) {
            fprintf(fp, "%s | %-5s %-3s | WHO=%-4d | %s | %s\n",
                    ts, proto, dir, who, raw, note ? note : "");
        } else {
            fprintf(fp, "%s | %-5s %-3s | WHO=-    | %s | %s\n",
                    ts, proto, dir, raw, note ? note : "");
        }
        fclose(fp);
    }
    own_mutex_unlock(&g_deep_log_mutex);
}

void own_server_set_frame_cb(own_frame_log_cb_t cb, void *ctx) {
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    g_frame_cb = cb;
    g_frame_cb_ctx = ctx;
    own_mutex_unlock(&g_obs_mutex);
}

void own_server_log_event(const char *proto, const char *dir, const char *raw, const char *note) {
    ensure_obs_mutex();
    own_frame_log_entry_t entry;
    memset(&entry, 0, sizeof(entry));
    entry.ts_ms = now_epoch_ms();
    safe_str_copy(entry.proto, sizeof(entry.proto), proto ? proto : "");
    safe_str_copy(entry.dir, sizeof(entry.dir), dir ? dir : "");
    safe_str_copy(entry.raw, sizeof(entry.raw), raw ? raw : "");
    safe_str_copy(entry.note, sizeof(entry.note), note ? note : "");

    own_frame_log_cb_t cb = NULL;
    void *cb_ctx = NULL;
    own_mutex_lock(&g_obs_mutex);
    entry.seq = ++g_frame_seq;
    if (g_unknown_log_enabled) {
        bool is_err = (strcmp(entry.dir, "ERR") == 0);
        bool is_btgw_mon = (strcmp(entry.proto, "BT_GW") == 0 && strcmp(entry.dir, "MON") == 0);
        if (is_err) {
            FILE *uf = fopen(g_unknown_log_path, "a");
            if (uf) {
                fprintf(uf, "\n=== UNKNOWN FRAME seq=%llu ts_ms=%lld ===\n",
                        (unsigned long long)entry.seq, entry.ts_ms);
                size_t l_prev = g_local_ring_count < 5 ? g_local_ring_count : 5;
                size_t l_start = (g_local_ring_head + FRAME_RING_CAP - l_prev) % FRAME_RING_CAP;
                for (size_t k = 0; k < l_prev; ++k) {
                    const own_frame_log_entry_t *pe = &g_local_ring[(l_start + k) % FRAME_RING_CAP];
                    fprintf(uf, "  [LOCAL BEFORE-%zu] seq=%llu %-5s %-3s %s | %s\n",
                            l_prev - k, (unsigned long long)pe->seq, pe->proto, pe->dir, pe->raw, pe->note);
                }
                size_t b_prev = g_btgw_ring_count < 5 ? g_btgw_ring_count : 5;
                size_t b_start = (g_btgw_ring_head + FRAME_RING_CAP - b_prev) % FRAME_RING_CAP;
                for (size_t k = 0; k < b_prev; ++k) {
                    const own_frame_log_entry_t *pe = &g_btgw_ring[(b_start + k) % FRAME_RING_CAP];
                    fprintf(uf, "  [BT_GW BEFORE-%zu] seq=%llu %-5s %-3s %s | %s\n",
                            b_prev - k, (unsigned long long)pe->seq, pe->proto, pe->dir, pe->raw, pe->note);
                }
                fprintf(uf, "  [UNKNOWN       ] seq=%llu %-5s %-3s %s | %s\n",
                        (unsigned long long)entry.seq, entry.proto, entry.dir, entry.raw, entry.note);
                fclose(uf);
            }
            g_unknown_local_after_left = 5;
            g_unknown_btgw_after_left = (g_ref_gw_enabled && g_ref_gw_host[0]) ? 5 : 0;
        } else if (is_btgw_mon && g_unknown_btgw_after_left > 0) {
            FILE *uf = fopen(g_unknown_log_path, "a");
            if (uf) {
                int after_num = 6 - g_unknown_btgw_after_left;
                fprintf(uf, "  [BT_GW AFTER +%d] seq=%llu %-5s %-3s %s | %s\n",
                        after_num, (unsigned long long)entry.seq, entry.proto, entry.dir, entry.raw, entry.note);
                if (g_unknown_btgw_after_left == 1 && g_unknown_local_after_left == 0) {
                    fprintf(uf, "=== END UNKNOWN CONTEXT ===\n");
                }
                fclose(uf);
            }
            g_unknown_btgw_after_left--;
        } else if (!is_btgw_mon && strcmp(entry.proto, "BT_GW") != 0 && g_unknown_local_after_left > 0) {
            FILE *uf = fopen(g_unknown_log_path, "a");
            if (uf) {
                int after_num = 6 - g_unknown_local_after_left;
                fprintf(uf, "  [LOCAL AFTER +%d] seq=%llu %-5s %-3s %s | %s\n",
                        after_num, (unsigned long long)entry.seq, entry.proto, entry.dir, entry.raw, entry.note);
                if (g_unknown_local_after_left == 1 && g_unknown_btgw_after_left == 0) {
                    fprintf(uf, "=== END UNKNOWN CONTEXT ===\n");
                }
                fclose(uf);
            }
            g_unknown_local_after_left--;
        }
    }
    if (strcmp(entry.proto, "BT_GW") == 0 && strcmp(entry.dir, "MON") == 0) {
        g_btgw_ring[g_btgw_ring_head] = entry;
        g_btgw_ring_head = (g_btgw_ring_head + 1) % FRAME_RING_CAP;
        if (g_btgw_ring_count < FRAME_RING_CAP) g_btgw_ring_count++;
    } else if (strcmp(entry.proto, "BT_GW") != 0) {
        g_local_ring[g_local_ring_head] = entry;
        g_local_ring_head = (g_local_ring_head + 1) % FRAME_RING_CAP;
        if (g_local_ring_count < FRAME_RING_CAP) g_local_ring_count++;
    }
    g_frame_ring[g_frame_ring_head] = entry;
    g_frame_ring_head = (g_frame_ring_head + 1) % FRAME_RING_CAP;
    if (g_frame_ring_count < FRAME_RING_CAP) g_frame_ring_count++;
    cb = g_frame_cb;
    cb_ctx = g_frame_cb_ctx;
    own_mutex_unlock(&g_obs_mutex);

    if (cb) cb(&entry, cb_ctx);
    if (strcmp(entry.proto, "OWN") == 0 || strcmp(entry.proto, "BT_GW") == 0) {
        int who = deep_extract_own_who(entry.raw);
        deep_log_write(entry.proto, entry.dir, who, entry.raw, entry.note);
    } else if (strcmp(entry.proto, "HT") == 0) {
        deep_log_write("HT", entry.dir, -1, entry.raw, entry.note);
    }
}

size_t own_server_get_recent_frames(uint64_t after_seq, own_frame_log_entry_t *out, size_t max_entries) {
    if (!out || max_entries == 0) return 0;
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    size_t copied = 0;
    size_t start = (g_frame_ring_count == FRAME_RING_CAP) ? g_frame_ring_head : 0;
    for (size_t i = 0; i < g_frame_ring_count && copied < max_entries; ++i) {
        size_t idx = (start + i) % FRAME_RING_CAP;
        if (g_frame_ring[idx].seq > after_seq) {
            out[copied++] = g_frame_ring[idx];
        }
    }
    own_mutex_unlock(&g_obs_mutex);
    return copied;
}

bool own_server_inject_own(const char *own_frame) {
    if (!own_frame || !own_frame[0]) return false;
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    if (g_inject_own_count >= INJECT_Q_CAP) {
        own_mutex_unlock(&g_obs_mutex);
        return false;
    }
    safe_str_copy(g_inject_own_q[g_inject_own_tail], OWN_MAX_FRAME_LEN, own_frame);
    g_inject_own_tail = (g_inject_own_tail + 1) % INJECT_Q_CAP;
    g_inject_own_count++;
    own_mutex_unlock(&g_obs_mutex);
    return true;
}

bool own_server_inject_scs(const scs_frame_t *frame) {
    if (!frame || (frame->len != SCS_STD_LEN && frame->len != SCS_EXT_LEN)) return false;
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    if (g_inject_scs_count >= INJECT_Q_CAP) {
        own_mutex_unlock(&g_obs_mutex);
        return false;
    }
    g_inject_scs_q[g_inject_scs_tail] = *frame;
    g_inject_scs_tail = (g_inject_scs_tail + 1) % INJECT_Q_CAP;
    g_inject_scs_count++;
    own_mutex_unlock(&g_obs_mutex);
    return true;
}

void own_server_get_stats(own_server_stats_t *out) {
    if (!out) return;
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    *out = g_stats;
    own_mutex_unlock(&g_obs_mutex);
}

static void format_scs_hex(const scs_frame_t *f, char *out, size_t cap) {
    size_t pos = 0;
    for (size_t b = 0; b < f->len && pos + 4 < cap; ++b) {
        pos += (size_t)snprintf(out + pos, cap - pos, "%s%02X", (b > 0) ? " " : "", f->bytes[b]);
    }
    if (cap > 0) out[pos < cap ? pos : cap - 1] = '\0';
}

static void log_scs_frame(const char *tag, const scs_frame_t *f, const char *note) {
    if (!f) return;
    char hex[64];
    format_scs_hex(f, hex, sizeof(hex));
    const char *dir = (tag && strstr(tag, "RX")) ? "RX" : "TX";
    own_server_log_event("SCS", dir, hex, note ? note : tag);
    if (strcmp(dir, "TX") == 0) {
        int tx_who = deep_extract_own_who(note);
        if (tx_who < 0) tx_who = deep_extract_scs_who(f);
        deep_log_write("SCS", "TX", tx_who, hex, note ? note : tag);
    }
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    if (strcmp(dir, "RX") == 0) g_stats.scs_rx_count++;
    else g_stats.scs_tx_count++;
    own_mutex_unlock(&g_obs_mutex);
    if (!g_verbose) return;
    printf("[%s] %s", tag, hex);
    if (note && note[0] != '\0') {
        printf(" (%s)", note);
    }
    printf("\n");
    fflush(stdout);
}

#define MAX_CLIENTS                32
#define MAX_MONITOR_CLIENTS        16
#define MAX_UNAUTH_PER_IP          4
#define AUTH_HANDSHAKE_TIMEOUT_SEC 10
#define IDLE_TIMEOUT_SEC           300
#define MONITOR_IDLE_TIMEOUT_SEC   1800
#define AUTH_MAX_FAILS             3
#define AUTH_WINDOW_SEC            60
#define AUTH_LOCKOUT_SEC           60
#define RATELIMIT_SLOTS            256
#define CLIENT_TX_CAP              4096

typedef enum {
    SESS_NONE = 0,
    SESS_CMD,
    SESS_MONITOR
} session_mode_t;

typedef enum {
    AUTH_DONE = 0,
    AUTH_WAIT_ACK_FOR_RA,
    AUTH_WAIT_CLIENT_PROOF,
    AUTH_WAIT_CLIENT_FINAL_ACK
} auth_state_t;

typedef struct {
    sock_t fd;
    uint32_t peer_ip_be;
    session_mode_t mode;
    session_mode_t pending_mode;
    auth_state_t auth;
    char ra_hex[65];
    char rx_buf[1024];
    size_t rx_len;
    char tx_buf[CLIENT_TX_CAP];
    size_t tx_len;
    bool close_after_tx;
    time_t connected_at;
    time_t last_active;
} client_t;

typedef struct {
    uint32_t ip_be;
    time_t fail_times[AUTH_MAX_FAILS];
    int fail_count;
    time_t locked_until;
    time_t last_seen;
} ip_ratelimit_t;

typedef struct {
    ip_ratelimit_t entries[RATELIMIT_SLOTS];
} ratelimit_state_t;

static bool set_nonblocking(sock_t fd) {
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(fd, FIONBIO, &mode) == 0;
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

static void drop_client(client_t *cli) {
    if (cli->fd != INVALID_SOCK) {
        close_sock(cli->fd);
        cli->fd = INVALID_SOCK;
    }
    cli->peer_ip_be = 0;
    cli->mode = SESS_NONE;
    cli->pending_mode = SESS_NONE;
    cli->auth = AUTH_DONE;
    cli->rx_len = 0;
    cli->tx_len = 0;
    cli->close_after_tx = false;
    cli->connected_at = 0;
    cli->last_active = 0;
    memset(cli->ra_hex, 0, sizeof(cli->ra_hex));
}

/* Non-blocking per-client TX queue flush: never sleeps or blocks the event loop */
static void flush_client_tx(client_t *cli) {
    if (cli->fd == INVALID_SOCK || cli->tx_len == 0) return;
#ifdef _WIN32
    int w = send(cli->fd, cli->tx_buf, (int)cli->tx_len, 0);
    if (w == SOCKET_ERROR) {
        if (WSAGetLastError() == WSAEWOULDBLOCK) return;
        drop_client(cli);
        return;
    }
#else
    ssize_t w = send(cli->fd, cli->tx_buf, cli->tx_len, 0);
    if (w < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return;
        drop_client(cli);
        return;
    }
#endif
    if (w == 0) {
        drop_client(cli);
        return;
    }
    size_t sent = (size_t)w;
    if (sent < cli->tx_len) {
        memmove(cli->tx_buf, cli->tx_buf + sent, cli->tx_len - sent);
        cli->tx_len -= sent;
    } else {
        cli->tx_len = 0;
        if (cli->close_after_tx) {
            drop_client(cli);
        }
    }
}

static void queue_client_tx(client_t *cli, const char *s, bool close_after) {
    if (cli->fd == INVALID_SOCK || !s) return;
    size_t len = strlen(s);
    if (cli->tx_len + len > sizeof(cli->tx_buf)) {
        /* Congested/slow client: drop immediately instead of blocking others */
        drop_client(cli);
        return;
    }
    memcpy(cli->tx_buf + cli->tx_len, s, len);
    cli->tx_len += len;
    if (close_after) {
        cli->close_after_tx = true;
    }
    flush_client_tx(cli);
}

static int count_monitors(const client_t *clients) {
    int cnt = 0;
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        if (clients[i].fd != INVALID_SOCK && clients[i].mode == SESS_MONITOR) {
            cnt++;
        }
    }
    return cnt;
}

static int count_unauth_for_ip(const client_t *clients, uint32_t ip_be) {
    int cnt = 0;
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        if (clients[i].fd != INVALID_SOCK && clients[i].mode == SESS_NONE &&
            clients[i].peer_ip_be == ip_be) {
            cnt++;
        }
    }
    return cnt;
}

static void broadcast_monitor(client_t *clients, const char *own_msg) {
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        if (clients[i].fd != INVALID_SOCK && clients[i].auth == AUTH_DONE &&
            clients[i].mode == SESS_MONITOR) {
            queue_client_tx(&clients[i], own_msg, false);
        }
    }
}

static bool parse_strict_int(const char *s, int *out) {
    if (!s || !*s) return false;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (*end != '\0' || v < 0 || v > 999999) return false;
    *out = (int)v;
    return true;
}

static ip_ratelimit_t *rl_find_or_alloc(ratelimit_state_t *rl, uint32_t ip_be, time_t now) {
    int empty_idx = -1;
    int evict_idx = -1;
    for (int i = 0; i < RATELIMIT_SLOTS; ++i) {
        if (rl->entries[i].ip_be == ip_be) {
            rl->entries[i].last_seen = now;
            return &rl->entries[i];
        }
        if (rl->entries[i].ip_be == 0 && empty_idx < 0) {
            empty_idx = i;
        }
        /* Never evict actively locked entries! */
        if (rl->entries[i].ip_be != 0 && rl->entries[i].locked_until <= now) {
            if (evict_idx < 0 || rl->entries[i].last_seen < rl->entries[evict_idx].last_seen) {
                evict_idx = i;
            }
        }
    }
    int idx = (empty_idx >= 0) ? empty_idx : evict_idx;
    if (idx < 0) {
        return NULL; /* All 256 slots are actively locked */
    }
    memset(&rl->entries[idx], 0, sizeof(rl->entries[idx]));
    rl->entries[idx].ip_be = ip_be;
    rl->entries[idx].last_seen = now;
    return &rl->entries[idx];
}

static bool auth_is_locked(ratelimit_state_t *rl, uint32_t ip_be, time_t now) {
    for (int i = 0; i < RATELIMIT_SLOTS; ++i) {
        if (rl->entries[i].ip_be == ip_be) {
            rl->entries[i].last_seen = now;
            return rl->entries[i].locked_until > now;
        }
    }
    return false;
}

static void auth_record_failure(ratelimit_state_t *rl, uint32_t ip_be, time_t now) {
    ip_ratelimit_t *entry = rl_find_or_alloc(rl, ip_be, now);
    if (!entry) {
        return; /* All 256 slots actively locked */
    }
    int kept = 0;
    for (int i = 0; i < entry->fail_count; ++i) {
        if ((now - entry->fail_times[i]) <= AUTH_WINDOW_SEC) {
            entry->fail_times[kept++] = entry->fail_times[i];
        }
    }
    entry->fail_count = kept;
    if (entry->fail_count < AUTH_MAX_FAILS) {
        entry->fail_times[entry->fail_count++] = now;
    }
    if (entry->fail_count >= AUTH_MAX_FAILS) {
        entry->locked_until = now + AUTH_LOCKOUT_SEC;
        entry->fail_count = 0;
    }
}

static void handle_client_frame(client_t *clients, client_t *cli, scsgate_t *dev,
                                const char *password, ratelimit_state_t *rl,
                                scs_tx_ctx_t *tx_ctx, const char *raw) {
    bool use_auth = (password != NULL && password[0] != '\0');
    time_t now = time(NULL);

    /* Handle active F461 SHA-256 handshake states before normal command processing */
    if (use_auth && cli->auth != AUTH_DONE) {
        if (cli->auth == AUTH_WAIT_ACK_FOR_RA) {
            if (strcmp(raw, OWN_ACK) != 0) {
                auth_record_failure(rl, cli->peer_ip_be, now);
                queue_client_tx(cli, OWN_NACK, true);
                return;
            }
            uint8_t rnd[32];
            if (!own_random_bytes(rnd, sizeof(rnd))) {
                queue_client_tx(cli, OWN_NACK, true);
                return;
            }
            static const char hx[] = "0123456789abcdef";
            for (size_t i = 0; i < 32; ++i) {
                cli->ra_hex[i * 2] = hx[(rnd[i] >> 4) & 0x0F];
                cli->ra_hex[i * 2 + 1] = hx[rnd[i] & 0x0F];
            }
            cli->ra_hex[64] = '\0';
            char ra_digits[129];
            char ra_frame[140];
            if (!own_hex_to_digits(cli->ra_hex, ra_digits, sizeof(ra_digits))) {
                drop_client(cli);
                return;
            }
            snprintf(ra_frame, sizeof(ra_frame), "*#%s##", ra_digits);
            cli->auth = AUTH_WAIT_CLIENT_PROOF;
            queue_client_tx(cli, ra_frame, false);
            return;
        }
        if (cli->auth == AUTH_WAIT_CLIENT_PROOF) {
            char srv_frame[140];
            if (!own_hmac_verify_and_prove(password, cli->ra_hex, raw, srv_frame, sizeof(srv_frame))) {
                auth_record_failure(rl, cli->peer_ip_be, now);
                queue_client_tx(cli, OWN_NACK, true);
                return;
            }
            cli->auth = AUTH_WAIT_CLIENT_FINAL_ACK;
            queue_client_tx(cli, srv_frame, false);
            return;
        }
        if (cli->auth == AUTH_WAIT_CLIENT_FINAL_ACK) {
            if (strcmp(raw, OWN_ACK) != 0) {
                auth_record_failure(rl, cli->peer_ip_be, now);
                queue_client_tx(cli, OWN_NACK, true);
                return;
            }
            if (cli->pending_mode == SESS_MONITOR && count_monitors(clients) >= MAX_MONITOR_CLIENTS) {
                queue_client_tx(cli, OWN_NACK, true);
                return;
            }
            cli->auth = AUTH_DONE;
            cli->mode = cli->pending_mode;
            queue_client_tx(cli, OWN_ACK, false);
            return;
        }
    }

    own_server_log_event("OWN", "RX", raw, NULL);
    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    g_stats.own_rx_count++;
    own_mutex_unlock(&g_obs_mutex);
    if (g_verbose) {
        printf("[OWN RX] %s\n", raw);
        fflush(stdout);
    }

    own_frame_t frame;
    if (!own_parse_frame(raw, &frame)) {
        own_server_log_event("OWN", "ERR", raw, "unparseable OWN frame");
        queue_client_tx(cli, OWN_NACK, false);
        return;
    }
    if (frame.type == OWN_TYPE_ACK || frame.type == OWN_TYPE_NACK) {
        return;
    }

    if (frame.who == 99) {
        /* Session role is immutable once established: forbid Monitor -> Command elevation */
        if (cli->mode != SESS_NONE) {
            queue_client_tx(cli, OWN_NACK, false);
            return;
        }
        int what = 0;
        if (!parse_strict_int(frame.what, &what) ||
            (what != 0 && what != 1 && what != 4 && what != 9 && what != 10 && what != 11)) {
            queue_client_tx(cli, OWN_NACK, false);
            return;
        }
        session_mode_t target_mode = (what == 1 || what == 10 || what == 11) ? SESS_MONITOR : SESS_CMD;
        if (target_mode == SESS_MONITOR && count_monitors(clients) >= MAX_MONITOR_CLIENTS) {
            queue_client_tx(cli, OWN_NACK, false);
            return;
        }
        if (use_auth) {
            if (auth_is_locked(rl, cli->peer_ip_be, now)) {
                queue_client_tx(cli, OWN_NACK, true);
                return;
            }
            cli->pending_mode = target_mode;
            cli->auth = AUTH_WAIT_ACK_FOR_RA;
            queue_client_tx(cli, "*98*2##", false);
            return;
        }
        cli->mode = target_mode;
        queue_client_tx(cli, OWN_ACK, false);
        return;
    }

    /* Require established Command session (reject SESS_NONE and read-only SESS_MONITOR) */
    if (cli->mode != SESS_CMD) {
        queue_client_tx(cli, OWN_NACK, false);
        return;
    }

    own_to_scs_result_t res;
    if (!own_to_scs(&frame, &res)) {
        own_server_log_event("OWN", "ERR", raw, "unmatched OWN frame");
        if (g_verbose) {
            printf("[OWN TX] %s (rejected %s)\n", OWN_NACK, raw);
            fflush(stdout);
        }
        queue_client_tx(cli, OWN_NACK, false);
        return;
    }

    if (res.handled_locally) {
        if (res.frame_count > 0) {
            for (size_t i = 0; i < res.frame_count; ++i) {
                if (dev) {
                    log_scs_frame("SCS TX", &res.frames[i], raw);
                    if (!scsgate_send_frame(dev, &res.frames[i])) {
                        fprintf(stderr, "[scsgate] warning: serial write failed for local action frame\n");
                        queue_client_tx(cli, OWN_NACK, false);
                        return;
                    }
                } else {
                    printf("[DRY-RUN TX SCS] ");
                    for (size_t b = 0; b < res.frames[i].len; ++b) {
                        printf("%02X ", res.frames[i].bytes[b]);
                    }
                    printf("(from local action %s)\n", raw);
                    fflush(stdout);
                }
            }
        }
        own_server_log_event("OWN", "TX", res.local_reply, "local reply");
        if (g_verbose) {
            printf("[OWN TX] %s\n", res.local_reply);
            fflush(stdout);
        }
        queue_client_tx(cli, res.local_reply, false);
        if (res.local_event[0] != '\0') {
            own_server_log_event("OWN", "EVT", res.local_event, "local");
            if (g_verbose) {
                printf("[OWN EVT] %s\n", res.local_event);
                fflush(stdout);
            }
            broadcast_monitor(clients, res.local_event);
        }
        return;
    }

    scs_tx_ctx_record(tx_ctx, &frame, &res);

    bool ok = true;
    for (size_t i = 0; i < res.frame_count; ++i) {
        if (dev) {
            log_scs_frame("SCS TX", &res.frames[i], raw);
            if (!scsgate_send_frame(dev, &res.frames[i])) {
                fprintf(stderr, "[scsgate] warning: serial write failed for frame\n");
                ok = false;
                break;
            }
        } else {
            printf("[DRY-RUN TX SCS] ");
            for (size_t b = 0; b < res.frames[i].len; ++b) {
                printf("%02X ", res.frames[i].bytes[b]);
            }
            printf("(from %s)\n", raw);
            fflush(stdout);
        }
    }
    if (dev && ok && frame.who >= 1000 && frame.who <= 1027 &&
        frame.type == OWN_TYPE_DIM_WRITE && frame.dim == 30) {
#ifdef _WIN32
        Sleep(2000);
#else
        struct timespec ts = {2, 0L};
        nanosleep(&ts, NULL);
#endif
    }
    if (g_verbose) {
        printf("[OWN TX] %s\n", ok ? OWN_ACK : OWN_NACK);
        fflush(stdout);
    }
    queue_client_tx(cli, ok ? OWN_ACK : OWN_NACK, false);
    if (ok) {
        hometouch_on_own_event(raw);
    }
    if (ok && frame.who >= 1000 && frame.who <= 1027) {
        own_server_log_event("OWN", "EVT", raw, NULL);
        if (g_verbose) {
            printf("[OWN EVT] %s\n", raw);
            fflush(stdout);
        }
        broadcast_monitor(clients, raw);
    }
}

static bool scs_is_bus_request(const scs_frame_t *f) {
    if (!f) return false;
    if (f->len == SCS_STD_LEN) {
        return f->bytes[3] == 0x15;
    }
    if (f->len == SCS_EXT_LEN) {
        uint8_t des1 = f->bytes[1];
        uint8_t sys_lo = (uint8_t)(f->bytes[3] & 0x0F);
        uint8_t loc1 = f->bytes[4];
        if ((des1 == 0xEC || des1 == 0xE4) && f->bytes[7] == 0x15 && f->bytes[8] == 0x00) return true;
        if (loc1 == 0x33 || loc1 == 0x43) return true;
        if ((des1 == 0xD1 || des1 == 0xD2) && (loc1 == 0x42 || (des1 == 0xD1 && loc1 == 0x32)) &&
            f->bytes[5] >= 0x80 && f->bytes[5] <= 0x8F) return true;
        if (des1 == 0xD0 && (loc1 & 0x0F) == 0x03) return true;
        if (des1 == 0xD2 && f->bytes[2] == 0x00 && f->bytes[3] == 0x09 &&
            (loc1 == 0x06 || loc1 == 0x07) &&
            f->bytes[5] == 0xFF && f->bytes[6] == 0xFF &&
            f->bytes[7] == 0xFF && f->bytes[8] == 0xFF) return true;
        if (des1 == 0xD1 && sys_lo == 0x03 && loc1 == 0x02) return true;
    }
    return false;
}

int own_server_run(const char *bind_ip, uint16_t port, const char *password, scsgate_t *dev) {
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    sock_t srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv == INVALID_SOCK) {
        return 1;
    }
#ifndef _WIN32
    if (srv >= FD_SETSIZE) {
        close_sock(srv);
        return 1;
    }
#endif

    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    const char *effective_ip = bind_ip ? bind_ip : "127.0.0.1";
    if (strcmp(effective_ip, "0.0.0.0") == 0) {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (inet_pton(AF_INET, effective_ip, &addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid bind IP address: %s\n", effective_ip);
        close_sock(srv);
        return 1;
    }

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(srv, 16) != 0) {
        close_sock(srv);
        return 1;
    }

    client_t clients[MAX_CLIENTS];
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        clients[i].fd = INVALID_SOCK;
        drop_client(&clients[i]);
    }
    ratelimit_state_t rl;
    memset(&rl, 0, sizeof(rl));
    scs_tx_ctx_t tx_ctx;
    scs_tx_ctx_init(&tx_ctx);

    ensure_obs_mutex();
    own_mutex_lock(&g_obs_mutex);
    memset(&g_stats, 0, sizeof(g_stats));
    g_stats.start_ts_ms = now_epoch_ms();
    g_stats.dry_run = (dev == NULL);
    g_stats.verbose = g_verbose;
    own_mutex_unlock(&g_obs_mutex);

    printf("OpenWebNet clean-room gateway listening on %s:%u (%s, auth=%s)\n",
           effective_ip, (unsigned)port,
           dev ? "SCSGate active" : "DRY-RUN mode",
           (password && password[0]) ? "F461-SHA256" : "OPEN-LOOPBACK");

    int exit_code = 0;
    int serial_err_streak = 0;
    while (1) {
        fd_set rfds, wfds;
        FD_ZERO(&rfds);
        FD_ZERO(&wfds);
        FD_SET(srv, &rfds);
        sock_t max_fd = srv;

        for (int i = 0; i < MAX_CLIENTS; ++i) {
            if (clients[i].fd != INVALID_SOCK) {
                if (!clients[i].close_after_tx) {
                    FD_SET(clients[i].fd, &rfds);
                }
                if (clients[i].tx_len > 0) {
                    FD_SET(clients[i].fd, &wfds);
                }
                if (clients[i].fd > max_fd) max_fd = clients[i].fd;
            }
        }

        struct timeval tv = {0, dev ? 10000 : 50000}; /* 10 ms tick with SCSGate, 50 ms dry-run */
        int n = select((int)(max_fd + 1), &rfds, &wfds, NULL, &tv);
        if (n < 0) {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            exit_code = 1;
            break;
        }

        time_t now = time(NULL);
        if (n > 0 && FD_ISSET(srv, &rfds)) {
            struct sockaddr_in cli_addr;
#ifdef _WIN32
            int cli_len = (int)sizeof(cli_addr);
#else
            socklen_t cli_len = sizeof(cli_addr);
#endif
            sock_t c = accept(srv, (struct sockaddr *)&cli_addr, &cli_len);
            if (c != INVALID_SOCK) {
                uint32_t peer_ip = (uint32_t)cli_addr.sin_addr.s_addr;
#ifndef _WIN32
                if (c >= FD_SETSIZE) {
                    close_sock(c);
                    c = INVALID_SOCK;
                }
#endif
                if (c != INVALID_SOCK && count_unauth_for_ip(clients, peer_ip) >= MAX_UNAUTH_PER_IP) {
                    close_sock(c);
                    c = INVALID_SOCK;
                }
                if (c != INVALID_SOCK && !set_nonblocking(c)) {
                    close_sock(c);
                    c = INVALID_SOCK;
                }
                if (c != INVALID_SOCK) {
                    int placed = 0;
                    int limit = (g_max_own_clients > 0 && g_max_own_clients <= MAX_CLIENTS) ? g_max_own_clients : MAX_CLIENTS;
                    for (int i = 0; i < limit; ++i) {
                        if (clients[i].fd == INVALID_SOCK) {
                            clients[i].fd = c;
                            clients[i].peer_ip_be = peer_ip;
                            clients[i].mode = SESS_NONE;
                            clients[i].pending_mode = SESS_NONE;
                            clients[i].auth = AUTH_DONE;
                            clients[i].rx_len = 0;
                            clients[i].tx_len = 0;
                            clients[i].close_after_tx = false;
                            clients[i].connected_at = now;
                            clients[i].last_active = now;
                            queue_client_tx(&clients[i], OWN_ACK, false);
                            placed = 1;
                            break;
                        }
                    }
                    if (!placed) close_sock(c);
                }
            }
        }

        if (n > 0) {
            for (int i = 0; i < MAX_CLIENTS; ++i) {
                if (clients[i].fd != INVALID_SOCK && FD_ISSET(clients[i].fd, &wfds)) {
                    flush_client_tx(&clients[i]);
                }
                if (clients[i].fd == INVALID_SOCK || !FD_ISSET(clients[i].fd, &rfds)) continue;
                int avail = (int)(sizeof(clients[i].rx_buf) - 1 - clients[i].rx_len);
                if (avail <= 0) {
                    drop_client(&clients[i]);
                    continue;
                }
                int r = (int)recv(clients[i].fd, clients[i].rx_buf + clients[i].rx_len, avail, 0);
                if (r <= 0) {
#ifdef _WIN32
                    if (r < 0 && WSAGetLastError() == WSAEWOULDBLOCK) continue;
#else
                    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) continue;
#endif
                    drop_client(&clients[i]);
                    continue;
                }
                clients[i].last_active = now;
                clients[i].rx_len += (size_t)r;
                clients[i].rx_buf[clients[i].rx_len] = '\0';

                char *start = clients[i].rx_buf;
                char *end = NULL;
                while (clients[i].fd != INVALID_SOCK && !clients[i].close_after_tx &&
                       (end = strstr(start, "##")) != NULL) {
                    size_t flen = (size_t)(end - start) + 2;
                    char frame_str[OWN_MAX_FRAME_LEN];
                    if (flen >= sizeof(frame_str)) {
                        queue_client_tx(&clients[i], OWN_NACK, true);
                        break;
                    }
                    memcpy(frame_str, start, flen);
                    frame_str[flen] = '\0';
                    handle_client_frame(clients, &clients[i], dev, password, &rl, &tx_ctx, frame_str);
                    start = end + 2;
                    while (*start == '\r' || *start == '\n') start++;
                }
                if (clients[i].fd != INVALID_SOCK) {
                    size_t rem = strlen(start);
                    memmove(clients[i].rx_buf, start, rem);
                    clients[i].rx_len = rem;
                }
            }
        }

        /* Enforce strict 10s handshake timeout for unauthenticated/incomplete sessions,
         * and idle timeouts for established Command/Monitor sessions. */
        for (int i = 0; i < MAX_CLIENTS; ++i) {
            if (clients[i].fd == INVALID_SOCK) continue;
            if (clients[i].mode == SESS_NONE &&
                (now - clients[i].connected_at) > AUTH_HANDSHAKE_TIMEOUT_SEC) {
                drop_client(&clients[i]);
                continue;
            }
            time_t limit = (clients[i].mode == SESS_MONITOR) ? MONITOR_IDLE_TIMEOUT_SEC : IDLE_TIMEOUT_SEC;
            if ((now - clients[i].last_active) > limit) {
                drop_client(&clients[i]);
            }
        }

        {
            char ht_cmd[OWN_MAX_FRAME_LEN];
            while (hometouch_pop_own_cmd(ht_cmd, sizeof(ht_cmd))) {
                own_server_log_event("OWN", "TX", ht_cmd, "from HomeTouch");
                if (g_verbose) {
                    printf("[HomeTouch -> OWN] %s\n", ht_cmd);
                    fflush(stdout);
                }
                own_frame_t ht_frame;
                own_to_scs_result_t ht_res;
                if (own_parse_frame(ht_cmd, &ht_frame) && own_to_scs(&ht_frame, &ht_res)) {
                    scs_tx_ctx_record(&tx_ctx, &ht_frame, &ht_res);
                    for (size_t f = 0; f < ht_res.frame_count; ++f) {
                        if (dev) {
                            log_scs_frame("SCS TX (HT)", &ht_res.frames[f], ht_cmd);
                            scsgate_send_frame(dev, &ht_res.frames[f]);
                        } else {
                            log_scs_frame("DRY-RUN SCS TX (HT)", &ht_res.frames[f], ht_cmd);
                        }
                    }
                    broadcast_monitor(clients, ht_cmd);
                }
            }
        }

        /* Drain Web GUI injected OWN commands */
        {
            char inj_own[OWN_MAX_FRAME_LEN];
            while (true) {
                bool got = false;
                own_mutex_lock(&g_obs_mutex);
                if (g_inject_own_count > 0) {
                    safe_str_copy(inj_own, sizeof(inj_own), g_inject_own_q[g_inject_own_head]);
                    g_inject_own_head = (g_inject_own_head + 1) % INJECT_Q_CAP;
                    g_inject_own_count--;
                    got = true;
                }
                own_mutex_unlock(&g_obs_mutex);
                if (!got) break;
                own_server_log_event("OWN", "TX", inj_own, "WebGUI inject");
                own_frame_t inj_frame;
                own_to_scs_result_t inj_res;
                if (own_parse_frame(inj_own, &inj_frame) && own_to_scs(&inj_frame, &inj_res)) {
                    if (!inj_res.handled_locally) {
                        scs_tx_ctx_record(&tx_ctx, &inj_frame, &inj_res);
                    }
                    for (size_t f = 0; f < inj_res.frame_count; ++f) {
                        if (dev) {
                            log_scs_frame("SCS TX (GUI)", &inj_res.frames[f], inj_own);
                            scsgate_send_frame(dev, &inj_res.frames[f]);
                        } else {
                            log_scs_frame("DRY-RUN SCS TX (GUI)", &inj_res.frames[f], inj_own);
                        }
                    }
                    if (inj_res.handled_locally) {
                        if (inj_res.local_reply[0] != '\0') {
                            own_server_log_event("OWN", "RX", inj_res.local_reply, "local reply");
                            if (g_verbose) {
                                printf("[OWN RX (GUI local)] %s\n", inj_res.local_reply);
                                fflush(stdout);
                            }
                        }
                        if (inj_res.local_event[0] != '\0') {
                            own_server_log_event("OWN", "EVT", inj_res.local_event, "local");
                            broadcast_monitor(clients, inj_res.local_event);
                        }
                    } else {
                        broadcast_monitor(clients, inj_own);
                        hometouch_on_own_event(inj_own);
                    }
                } else {
                    own_server_log_event("OWN", "ERR", inj_own, "invalid or unsupported OWN frame");
                }
            }
        }

        /* Drain Web GUI injected raw SCS frames */
        {
            scs_frame_t inj_scs;
            while (true) {
                bool got = false;
                own_mutex_lock(&g_obs_mutex);
                if (g_inject_scs_count > 0) {
                    inj_scs = g_inject_scs_q[g_inject_scs_head];
                    g_inject_scs_head = (g_inject_scs_head + 1) % INJECT_Q_CAP;
                    g_inject_scs_count--;
                    got = true;
                }
                own_mutex_unlock(&g_obs_mutex);
                if (!got) break;
                if (dev) {
                    log_scs_frame("SCS TX (RAW GUI)", &inj_scs, "raw inject");
                    scsgate_send_frame(dev, &inj_scs);
                } else {
                    log_scs_frame("DRY-RUN SCS TX (RAW GUI)", &inj_scs, "raw inject");
                }
            }
        }

        /* Update live client & dropped counters */
        {
            int cmd_c = 0, mon_c = 0;
            for (int i = 0; i < MAX_CLIENTS; ++i) {
                if (clients[i].fd != INVALID_SOCK) {
                    if (clients[i].mode == SESS_CMD) cmd_c++;
                    else if (clients[i].mode == SESS_MONITOR) mon_c++;
                }
            }
            own_mutex_lock(&g_obs_mutex);
            g_stats.own_cmd_clients = cmd_c;
            g_stats.own_mon_clients = mon_c;
            if (dev) g_stats.scs_dropped_rx = scsgate_dropped_rx(dev);
            own_mutex_unlock(&g_obs_mutex);
        }

        if (dev) {
            scs_frame_t poll_frames[8];
            size_t npoll = who18_autoupdate_tick((long long)now, poll_frames, 8);
            for (size_t p = 0; p < npoll; ++p) {
                scsgate_send_frame(dev, &poll_frames[p]);
            }
            scs_frame_t scs_rx;
            int pr;
            while ((pr = scsgate_poll_frame(dev, &scs_rx)) == 1) {
                serial_err_streak = 0;
                log_scs_frame("SCS RX", &scs_rx, NULL);
                if (scs_rx.len == SCS_EXT_LEN && scs_rx.bytes[1] == 0xD2 && scs_rx.bytes[2] == 0x00 &&
                    scs_rx.bytes[3] == 0x09 && scs_rx.bytes[4] == 0x07 &&
                    scs_rx.bytes[5] == 0xFF && scs_rx.bytes[6] == 0xFF &&
                    scs_rx.bytes[7] == 0xFF && scs_rx.bytes[8] == 0xFF) {
                    scs_frame_t dt_frames[2];
                    size_t n_dt = who13_build_datetime_frames(dt_frames);
                    for (size_t k = 0; k < n_dt; ++k) {
                        log_scs_frame("SCS TX", &dt_frames[k], "WHO13 Time-Master");
                        scsgate_send_frame(dev, &dt_frames[k]);
                    }
                }
                char own_evt[OWN_MAX_FRAME_LEN];
                bool decoded_ok = scs_to_own_ctx(&tx_ctx, &scs_rx, own_evt, sizeof(own_evt));
                {
                    char rx_hex[64];
                    format_scs_hex(&scs_rx, rx_hex, sizeof(rx_hex));
                    int rx_who = (decoded_ok && own_evt[0] != '\0') ? deep_extract_own_who(own_evt) : -1;
                    if (rx_who < 0) rx_who = deep_extract_scs_who(&scs_rx);
                    deep_log_write("SCS", "RX", rx_who, rx_hex, (decoded_ok && own_evt[0] != '\0') ? own_evt : "SCS RX");
                }
                if (decoded_ok) {
                    if (own_evt[0] != '\0' && !scs_is_bus_request(&scs_rx)) {
                        const char *p = own_evt;
                        while (*p) {
                            const char *end = strstr(p, "##");
                            if (!end) break;
                            size_t flen = (size_t)(end + 2 - p);
                            if (flen >= OWN_MAX_FRAME_LEN) flen = OWN_MAX_FRAME_LEN - 1;
                            char single[OWN_MAX_FRAME_LEN];
                            memcpy(single, p, flen);
                            single[flen] = '\0';
                            p = end + 2;

                            own_server_log_event("OWN", "EVT", single, "from SCS");
                            own_mutex_lock(&g_obs_mutex);
                            g_stats.own_evt_count++;
                            own_mutex_unlock(&g_obs_mutex);
                            if (g_verbose) {
                                printf("[OWN EVT] %s\n", single);
                                fflush(stdout);
                            }
                            broadcast_monitor(clients, single);
                            hometouch_on_own_event(single);
                        }
                    }
                } else if (!scs_is_bus_request(&scs_rx)) {
                    char hex[64];
                    format_scs_hex(&scs_rx, hex, sizeof(hex));
                    own_server_log_event("SCS", "ERR", hex, "unmatched SCS frame");
                    fprintf(stderr, "[unmatched SCS] len=%zu hex=", scs_rx.len);
                    for (size_t i = 0; i < scs_rx.len; ++i) {
                        fprintf(stderr, "%02X", scs_rx.bytes[i]);
                    }
                    fprintf(stderr, "\n");
                    fflush(stderr);
                }
            }
            if (pr < 0) {
                if (++serial_err_streak == 1 || (serial_err_streak % 50) == 0) {
                    fprintf(stderr, "[scsgate] warning: serial poll error (streak=%d)\n", serial_err_streak);
                }
                if (serial_err_streak >= 10 && (serial_err_streak % 20) == 10) {
                    if (scsgate_reconnect(dev)) {
                        fprintf(stderr, "[scsgate] serial reconnected and re-initialized\n");
                        serial_err_streak = 0;
                    }
                }
            } else {
                serial_err_streak = 0;
            }
        }
    }

    for (int i = 0; i < MAX_CLIENTS; ++i) {
        drop_client(&clients[i]);
    }
    close_sock(srv);
#ifdef _WIN32
    WSACleanup();
#endif
    return exit_code;
}
