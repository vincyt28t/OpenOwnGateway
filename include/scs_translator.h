#ifndef SCS_TRANSLATOR_H
#define SCS_TRANSLATOR_H

#include "own_protocol.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCS_STX         0xA8
#define SCS_ETX         0xA3
#define SCS_ACK_BYTE    0xA5
#define SCS_STD_LEN     7
#define SCS_EXT_LEN     11
#define SCS_MAX_BYTES   11
#define SCS_MAX_FRAMES  8

typedef struct {
    uint8_t bytes[SCS_MAX_BYTES]; /* Full wire frame: A8 ... CKS A3 */
    size_t len;                   /* 7 (standard) or 11 (extended) */
} scs_frame_t;

typedef struct {
    bool handled_locally;         /* True if answered locally (e.g. WHO=13/17/99) */
    char local_reply[1024];       /* Local OWN reply string(s) if handled_locally */
    char local_event[1024];       /* Optional Monitor event frame(s) on local action */
    scs_frame_t frames[SCS_MAX_FRAMES];
    size_t frame_count;
} own_to_scs_result_t;

/* Computes XOR checksum over payload bytes [1 .. len-3]. */
uint8_t scs_checksum(const uint8_t *wire, size_t len);

/* Builds a 7-byte standard SCS wire frame (A8 DES LOC CMD ARG CKS A3). */
void scs_build_std(scs_frame_t *out, uint8_t des, uint8_t loc, uint8_t cmd, uint8_t arg);

/* Builds an 11-byte extended SCS wire frame. */
void scs_build_ext(scs_frame_t *out, uint8_t des1, uint8_t des2, uint8_t des3,
                   uint8_t loc1, uint8_t loc2, uint8_t loc3, uint8_t cmd, uint8_t arg);

/* Translates an OpenWebNet frame into local reply and/or SCS bus frames. */
bool own_to_scs(const own_frame_t *in, own_to_scs_result_t *out);

/* Translates a raw SCS wire frame (7 or 11 bytes) into an OpenWebNet event/reply string. */
bool scs_to_own(const scs_frame_t *in, char *out_own, size_t out_cap);

#define SCS_CTX_CAP 32

typedef struct {
    int who;
    int type;       /* own_msg_type_t */
    int dim;
    int dim_sub;
    bool has_dim_sub;
    uint8_t addr;
    uint8_t sys;
    uint8_t bus;
    char what[32];
    int64_t ts_ms;
    bool valid;
} scs_pending_req_t;

typedef struct {
    bool active;
    int req_dim;        /* -1 for *#3## / *#3*#N## status, 0..4 for *#3*10*dim## */
    uint8_t zone;       /* 0 for general *#3##, 1..8 for *#3*#N## */
    uint8_t pending_reg;/* 0x06..0x09, 0x10..0x14 set by AA 00 19 <reg> */
    uint8_t regs[0x15];
    uint32_t reg_mask;
    int64_t ts_ms;
} who3_f521_ctx_t;

#define WHO18_SEEN32_CAP 16

typedef struct {
    uint8_t addr;
    uint8_t sys;
    uint8_t code;
    uint32_t last_val32;
    bool valid;
} who18_seen32_t;

#define WHO18_STREAM_CAP 96

typedef struct {
    bool pending;
    uint8_t addr;
    uint8_t sys;
    uint8_t fd;
    uint8_t td;
    uint8_t expected_rem;   /* Next expected (loc2 - 0xA0), counting down to 0 */
    uint8_t buf[WHO18_STREAM_CAP];
    size_t buf_len;
    int64_t ts_ms;
    bool has_last_a0;
    uint8_t last_a0_addr;
    uint8_t last_a0_sys;
    uint8_t last_a0_td;
    uint8_t last_a0_hdr_arg;
    uint8_t last_a0_bytes[3];
    int64_t last_a0_ts_ms;
    who18_seen32_t seen32[WHO18_SEEN32_CAP];
    size_t seen32_next;
} who18_f521_ctx_t;

typedef struct {
    bool active;
    uint8_t d1;
    uint8_t mp;
    uint8_t lr;
    uint8_t data[64];
    size_t len;
    int64_t ts_ms;
} who22_rds_ctx_t;

typedef struct {
    bool active;
    uint8_t src;
    char buf[256];
    size_t len;
    int64_t ts_ms;
} who16_rds_ctx_t;

typedef struct {
    bool has_last_frame;
    uint8_t last_des;
    uint8_t last_loc;
    uint8_t last_cmd;
    uint8_t last_arg;
    int64_t last_ts_ms;
    bool has_b0;
    uint16_t b0_addr12;
    uint8_t b0_arg;
    int64_t b0_ts_ms;
    bool has_98;
    uint16_t last_98_addr12;
    int64_t last_98_ts_ms;
} who6_8_ctx_t;

typedef struct {
    scs_pending_req_t entries[SCS_CTX_CAP];
    size_t head;
    who3_f521_ctx_t who3;
    who18_f521_ctx_t who18;
    who22_rds_ctx_t who22_rds;
    who16_rds_ctx_t who16_rds;
    who6_8_ctx_t who6_8;
} scs_tx_ctx_t;

void scs_tx_ctx_init(scs_tx_ctx_t *ctx);
void scs_tx_ctx_record(scs_tx_ctx_t *ctx, const own_frame_t *own, const own_to_scs_result_t *scs);
bool scs_to_own_ctx(scs_tx_ctx_t *ctx, const scs_frame_t *in, char *out_own, size_t out_cap);

/* WHO=18 DIM=1200 periodic auto-update state and tick scheduler */
size_t who18_autoupdate_tick(long long now_sec, scs_frame_t *out_frames, size_t max_frames);
int who18_autoupdate_get(const char *where, int type);

/* WHO=13 Time-Master Date+Time SCS bus frames (returns 2, or 0 in 23:50..00:10 window) */
size_t who13_build_datetime_frames(scs_frame_t out_frames[2]);

#ifdef __cplusplus
}
#endif

#endif /* SCS_TRANSLATOR_H */
