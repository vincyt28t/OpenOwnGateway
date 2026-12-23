#include "mqtt_client.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET mqtt_sock_t;
#define MQTT_INVALID_SOCK INVALID_SOCKET
#define mqtt_close_sock(s) closesocket(s)
typedef CRITICAL_SECTION mqtt_mutex_t;
#define mq_lock(m)   EnterCriticalSection(m)
#define mq_unlock(m) LeaveCriticalSection(m)
static void mq_mutex_init(mqtt_mutex_t *m) { InitializeCriticalSection(m); }
typedef HANDLE mqtt_thread_t;
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int mqtt_sock_t;
#define MQTT_INVALID_SOCK (-1)
#define mqtt_close_sock(s) close(s)
typedef pthread_mutex_t mqtt_mutex_t;
#define mq_lock(m)   pthread_mutex_lock(m)
#define mq_unlock(m) pthread_mutex_unlock(m)
static void mq_mutex_init(mqtt_mutex_t *m) { pthread_mutex_init(m, NULL); }
typedef pthread_t mqtt_thread_t;
#endif

static mqtt_mutex_t g_mq_mutex;
static bool g_mq_mutex_inited = false;
static const gateway_config_t *g_mq_cfg = NULL;
static mqtt_connect_cb_t g_mq_on_connect = NULL;
static mqtt_msg_cb_t g_mq_on_msg = NULL;

static volatile bool g_mq_running = false;
static volatile bool g_mq_connected = false;
static mqtt_sock_t g_mq_sock = MQTT_INVALID_SOCK;
static mqtt_thread_t g_mq_thread;
static uint16_t g_mq_pkt_id = 1;
static char g_mq_avail_topic[160] = {0};

static void ensure_mq_mutex(void) {
    if (!g_mq_mutex_inited) {
        mq_mutex_init(&g_mq_mutex);
        g_mq_mutex_inited = true;
    }
}

static void mq_sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
#endif
}

static uint64_t mq_now_sec(void) {
    return (uint64_t)time(NULL);
}

static bool send_all(mqtt_sock_t s, const uint8_t *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        int n = (int)send(s, (const char *)(buf + off), (size_t)(len - off),
#ifdef MSG_NOSIGNAL
                          MSG_NOSIGNAL
#else
                          0
#endif
        );
        if (n <= 0) return false;
        off += (size_t)n;
    }
    return true;
}

static bool recv_exact(mqtt_sock_t s, uint8_t *buf, size_t len, int timeout_ms) {
    size_t off = 0;
    while (off < len) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(s, &rfds);
        struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
        int rc = select((int)s + 1, &rfds, NULL, NULL, &tv);
        if (rc <= 0) return false;
        int n = (int)recv(s, (char *)(buf + off), (size_t)(len - off), 0);
        if (n <= 0) return false;
        off += (size_t)n;
    }
    return true;
}

static size_t encode_rem_len(uint8_t *out, size_t len) {
    size_t n = 0;
    do {
        uint8_t byte = (uint8_t)(len & 0x7Fu);
        len >>= 7;
        if (len > 0) byte |= 0x80u;
        out[n++] = byte;
    } while (len > 0 && n < 4);
    return n;
}

static size_t put_mqtt_str(uint8_t *out, size_t cap, const char *s) {
    size_t slen = s ? strlen(s) : 0;
    if (slen > 65535) slen = 65535;
    if (cap < 2 + slen) return 0;
    out[0] = (uint8_t)((slen >> 8) & 0xFFu);
    out[1] = (uint8_t)(slen & 0xFFu);
    if (slen > 0) memcpy(out + 2, s, slen);
    return 2 + slen;
}

static mqtt_sock_t dial_tcp(const char *host, uint16_t port) {
    struct addrinfo hints, *res = NULL, *rp = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    char port_s[16];
    snprintf(port_s, sizeof(port_s), "%u", (unsigned)(port ? port : 1883));
    if (getaddrinfo(host, port_s, &hints, &res) != 0) return MQTT_INVALID_SOCK;

    mqtt_sock_t fd = MQTT_INVALID_SOCK;
    for (rp = res; rp; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd == MQTT_INVALID_SOCK) continue;
        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) break;
        mqtt_close_sock(fd);
        fd = MQTT_INVALID_SOCK;
    }
    freeaddrinfo(res);
    return fd;
}

static bool send_connect(mqtt_sock_t s, const mqtt_config_t *mc) {
    uint8_t body[1024];
    size_t blen = 0;

    /* Protocol Name "MQTT", Level 4 (3.1.1) */
    blen += put_mqtt_str(body + blen, sizeof(body) - blen, "MQTT");
    body[blen++] = 0x04;

    uint8_t flags = 0x02; /* Clean Session */
    /* Last Will and Testament: <topic_prefix>/status = "offline" (retained) */
    if (g_mq_avail_topic[0]) {
        flags |= 0x04; /* Will Flag */
        flags |= 0x20; /* Will Retain */
    }
    bool has_user = (mc->username[0] != '\0');
    bool has_pass = (mc->password[0] != '\0');
    if (has_user) flags |= 0x80;
    if (has_pass) flags |= 0x40;
    body[blen++] = flags;

    /* Keep Alive: 60 seconds */
    body[blen++] = 0x00;
    body[blen++] = 60;

    const char *cid = mc->client_id[0] ? mc->client_id : "openowngateway";
    blen += put_mqtt_str(body + blen, sizeof(body) - blen, cid);
    if (g_mq_avail_topic[0]) {
        blen += put_mqtt_str(body + blen, sizeof(body) - blen, g_mq_avail_topic);
        blen += put_mqtt_str(body + blen, sizeof(body) - blen, "offline");
    }
    if (has_user) blen += put_mqtt_str(body + blen, sizeof(body) - blen, mc->username);
    if (has_pass) blen += put_mqtt_str(body + blen, sizeof(body) - blen, mc->password);

    uint8_t hdr[5];
    hdr[0] = 0x10; /* CONNECT */
    size_t hlen = 1 + encode_rem_len(hdr + 1, blen);
    if (!send_all(s, hdr, hlen) || !send_all(s, body, blen)) return false;

    uint8_t ack[4];
    if (!recv_exact(s, ack, 4, 5000)) return false;
    if (ack[0] != 0x20 || ack[1] != 0x02 || ack[3] != 0x00) {
        fprintf(stderr, "[mqtt] CONNACK rejected (rc=%u)\n", (unsigned)ack[3]);
        return false;
    }
    return true;
}

bool mqtt_client_publish(const char *topic, const char *payload, bool retain) {
    if (!topic || !topic[0]) return false;
    const char *pay = payload ? payload : "";
    size_t tlen = strlen(topic);
    size_t plen = strlen(pay);
    size_t rem = 2 + tlen + plen;

    uint8_t *pkt = (uint8_t *)malloc(5 + rem);
    if (!pkt) return false;
    pkt[0] = (uint8_t)(0x30 | (retain ? 0x01 : 0x00)); /* PUBLISH QoS 0 */
    size_t pos = 1 + encode_rem_len(pkt + 1, rem);
    pos += put_mqtt_str(pkt + pos, rem, topic);
    if (plen > 0) {
        memcpy(pkt + pos, pay, plen);
        pos += plen;
    }

    bool ok = false;
    ensure_mq_mutex();
    mq_lock(&g_mq_mutex);
    if (g_mq_connected && g_mq_sock != MQTT_INVALID_SOCK) {
        ok = send_all(g_mq_sock, pkt, pos);
    }
    mq_unlock(&g_mq_mutex);
    free(pkt);
    return ok;
}

bool mqtt_client_subscribe(const char *topic) {
    if (!topic || !topic[0]) return false;
    size_t tlen = strlen(topic);
    size_t rem = 2 + 2 + tlen + 1; /* Packet ID + topic len/str + QoS */
    uint8_t *pkt = (uint8_t *)malloc(5 + rem);
    if (!pkt) return false;

    bool ok = false;
    ensure_mq_mutex();
    mq_lock(&g_mq_mutex);
    if (g_mq_connected && g_mq_sock != MQTT_INVALID_SOCK) {
        uint16_t pid = g_mq_pkt_id++;
        if (g_mq_pkt_id == 0) g_mq_pkt_id = 1;
        pkt[0] = 0x82; /* SUBSCRIBE QoS 1 required by spec */
        size_t pos = 1 + encode_rem_len(pkt + 1, rem);
        pkt[pos++] = (uint8_t)((pid >> 8) & 0xFFu);
        pkt[pos++] = (uint8_t)(pid & 0xFFu);
        pos += put_mqtt_str(pkt + pos, 2 + tlen, topic);
        pkt[pos++] = 0x00; /* requested QoS 0 */
        ok = send_all(g_mq_sock, pkt, pos);
    }
    mq_unlock(&g_mq_mutex);
    free(pkt);
    return ok;
}

bool mqtt_client_is_connected(void) {
    ensure_mq_mutex();
    mq_lock(&g_mq_mutex);
    bool c = g_mq_connected;
    mq_unlock(&g_mq_mutex);
    return c;
}

static bool read_rem_len(mqtt_sock_t s, size_t *out) {
    size_t mult = 1, val = 0;
    for (int i = 0; i < 4; ++i) {
        uint8_t b = 0;
        if (!recv_exact(s, &b, 1, 2000)) return false;
        val += (size_t)(b & 0x7Fu) * mult;
        if ((b & 0x80u) == 0) {
            *out = val;
            return true;
        }
        mult *= 128;
    }
    return false;
}

static void mqtt_worker_loop(void) {
    while (g_mq_running) {
        const mqtt_config_t *mc = g_mq_cfg ? &g_mq_cfg->mqtt : NULL;
        if (!mc || !mc->enabled || !mc->host[0]) {
            mq_sleep_ms(2000);
            continue;
        }

        const char *tp = mc->topic_prefix[0] ? mc->topic_prefix : "openowngateway";
        snprintf(g_mq_avail_topic, sizeof(g_mq_avail_topic), "%s/status", tp);

        mqtt_sock_t s = dial_tcp(mc->host, mc->port ? mc->port : 1883);
        if (s == MQTT_INVALID_SOCK) {
            mq_sleep_ms(5000);
            continue;
        }

        if (!send_connect(s, mc)) {
            mqtt_close_sock(s);
            mq_sleep_ms(5000);
            continue;
        }

        mq_lock(&g_mq_mutex);
        g_mq_sock = s;
        g_mq_connected = true;
        mq_unlock(&g_mq_mutex);

        fprintf(stdout, "[mqtt] Connected to %s:%u\n", mc->host, (unsigned)(mc->port ? mc->port : 1883));
        mqtt_client_publish(g_mq_avail_topic, "online", true);
        if (g_mq_on_connect) g_mq_on_connect();

        uint64_t last_ping = mq_now_sec();
        while (g_mq_running) {
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(s, &rfds);
            struct timeval tv = { 1, 0 };
            int rc = select((int)s + 1, &rfds, NULL, NULL, &tv);
            if (rc < 0) break;

            if (rc > 0 && FD_ISSET(s, &rfds)) {
                uint8_t hdr = 0;
                int n = (int)recv(s, (char *)&hdr, 1, 0);
                if (n <= 0) break;
                size_t rlen = 0;
                if (!read_rem_len(s, &rlen)) break;
                if (rlen > 65536) break;
                uint8_t *buf = rlen > 0 ? (uint8_t *)malloc(rlen + 1) : NULL;
                if (rlen > 0 && (!buf || !recv_exact(s, buf, rlen, 3000))) {
                    free(buf);
                    break;
                }
                if (buf) buf[rlen] = '\0';

                uint8_t pkt_type = (uint8_t)(hdr >> 4);
                if (pkt_type == 3 && buf && rlen >= 2) { /* PUBLISH */
                    size_t tlen = ((size_t)buf[0] << 8) | (size_t)buf[1];
                    uint8_t qos = (uint8_t)((hdr >> 1) & 0x03u);
                    size_t pos = 2 + tlen;
                    if (pos <= rlen) {
                        char *topic = (char *)malloc(tlen + 1);
                        if (topic) {
                            memcpy(topic, buf + 2, tlen);
                            topic[tlen] = '\0';
                            if (qos > 0 && pos + 2 <= rlen) pos += 2; /* skip packet id */
                            const char *pay = (const char *)(buf + pos);
                            if (g_mq_on_msg) g_mq_on_msg(topic, pay);
                            free(topic);
                        }
                    }
                }
                free(buf);
            }

            uint64_t now = mq_now_sec();
            if (now - last_ping >= 30) {
                uint8_t ping[2] = { 0xC0, 0x00 }; /* PINGREQ */
                mq_lock(&g_mq_mutex);
                bool pok = (g_mq_sock != MQTT_INVALID_SOCK) && send_all(g_mq_sock, ping, 2);
                mq_unlock(&g_mq_mutex);
                if (!pok) break;
                last_ping = now;
            }
        }

        mq_lock(&g_mq_mutex);
        if (g_mq_connected && g_mq_sock != MQTT_INVALID_SOCK && g_mq_avail_topic[0]) {
            /* Best-effort offline before disconnect */
            uint8_t disc[2] = { 0xE0, 0x00 };
            send_all(g_mq_sock, disc, 2);
        }
        g_mq_connected = false;
        g_mq_sock = MQTT_INVALID_SOCK;
        mq_unlock(&g_mq_mutex);
        mqtt_close_sock(s);

        if (g_mq_running) mq_sleep_ms(3000);
    }
}

#ifdef _WIN32
static DWORD WINAPI mq_thread_entry(LPVOID arg) {
    (void)arg;
    mqtt_worker_loop();
    return 0;
}
#else
static void *mq_thread_entry(void *arg) {
    (void)arg;
    mqtt_worker_loop();
    return NULL;
}
#endif

int mqtt_client_start(const gateway_config_t *cfg, mqtt_connect_cb_t on_connect, mqtt_msg_cb_t on_msg) {
    ensure_mq_mutex();
    if (!cfg || !cfg->mqtt.enabled || !cfg->mqtt.host[0]) return 0;
    if (g_mq_running) return 0;
    g_mq_cfg = cfg;
    g_mq_on_connect = on_connect;
    g_mq_on_msg = on_msg;
    g_mq_running = true;
#ifdef _WIN32
    g_mq_thread = CreateThread(NULL, 0, mq_thread_entry, NULL, 0, NULL);
    if (!g_mq_thread) { g_mq_running = false; return -1; }
#else
    if (pthread_create(&g_mq_thread, NULL, mq_thread_entry, NULL) != 0) {
        g_mq_running = false;
        return -1;
    }
#endif
    return 0;
}

void mqtt_client_stop(void) {
    if (!g_mq_running) return;
    g_mq_running = false;
    ensure_mq_mutex();
    mq_lock(&g_mq_mutex);
    if (g_mq_sock != MQTT_INVALID_SOCK) {
        mqtt_close_sock(g_mq_sock);
        g_mq_sock = MQTT_INVALID_SOCK;
    }
    g_mq_connected = false;
    mq_unlock(&g_mq_mutex);
#ifdef _WIN32
    WaitForSingleObject(g_mq_thread, 3000);
    CloseHandle(g_mq_thread);
#else
    pthread_join(g_mq_thread, NULL);
#endif
}
