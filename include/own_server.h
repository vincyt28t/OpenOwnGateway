#ifndef OWN_SERVER_H
#define OWN_SERVER_H

#include "scsgate.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Enables/disables verbose protocol logging (OWN RX/TX/EVT and SCS TX/RX). */
void own_server_set_verbose(bool verbose);
bool own_server_get_verbose(void);

/* Sets max concurrent OWN TCP clients (clamped to 1..32). */
void own_server_set_max_clients(int max_clients);

/* Enables/disables logging of unknown SCS/OWN frames with 5-before + 5-after context. */
void own_server_set_unknown_log(bool enabled, const char *log_path);
bool own_server_get_unknown_log(void);
void own_server_set_ref_gateway(bool enabled, const char *host, uint16_t port, const char *password);

/* Enables/disables independent deep logging (OWN/SCS/optional BT_GW) with WHO filter,
 * plus optional separate HomeTouch log file. Does not affect unknown_frames.log. */
void own_server_set_deep_log(bool enabled, const char *log_path, const char *ht_log_path,
                             const char *include_whos, const char *exclude_whos,
                             bool include_btgw, bool include_ht);

typedef struct {
    uint64_t seq;
    long long ts_ms;
    char proto[8];  /* "SCS", "OWN", "HT" */
    char dir[8];    /* "RX", "TX", "EVT", "ERR" */
    char raw[128];
    char note[128];
} own_frame_log_entry_t;

typedef struct {
    long long start_ts_ms;
    uint64_t scs_tx_count;
    uint64_t scs_rx_count;
    uint64_t own_rx_count;
    uint64_t own_evt_count;
    uint64_t scs_dropped_rx;
    int own_cmd_clients;
    int own_mon_clients;
    bool dry_run;
    bool verbose;
} own_server_stats_t;

typedef void (*own_frame_log_cb_t)(const own_frame_log_entry_t *entry, void *ctx);

/* Registers an optional real-time callback for every logged frame (called from server/worker threads). */
void own_server_set_frame_cb(own_frame_log_cb_t cb, void *ctx);

/* Logs an arbitrary frame (e.g. from HomeTouch WSS) into the shared ring buffer & callback. */
void own_server_log_event(const char *proto, const char *dir, const char *raw, const char *note);

/* Copies up to `max_entries` recent frame log entries with seq > after_seq. Returns count copied. */
size_t own_server_get_recent_frames(uint64_t after_seq, own_frame_log_entry_t *out, size_t max_entries);

/* Queues an OpenWebNet command frame (e.g. "*1*1*11##") to be executed by the gateway loop. */
bool own_server_inject_own(const char *own_frame);

/* Queues a raw SCS frame (7 or 11 bytes) to be transmitted directly on the SCS bus. */
bool own_server_inject_scs(const scs_frame_t *frame);

/* Returns live gateway statistics. */
void own_server_get_stats(own_server_stats_t *out);

/* Runs the OpenWebNet TCP server on `bind_ip`:`port` (e.g. "0.0.0.0" or "127.0.0.1", port 20000).
 * If `password` is non-NULL and non-empty, enforces BTicino F461 *98*2## SHA-256 mutual auth.
 * If `dev` is NULL, runs in dry-run/simulation mode logging SCS frames to stdout.
 */
int own_server_run(const char *bind_ip, uint16_t port, const char *password, scsgate_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* OWN_SERVER_H */
