#ifndef OWN_PROTOCOL_H
#define OWN_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OWN_MAX_FRAME_LEN 1024
#define OWN_MAX_VALS      16
#define OWN_ACK           "*#*1##"
#define OWN_NACK          "*#*0##"

typedef enum {
    OWN_TYPE_INVALID = 0,
    OWN_TYPE_ACK,
    OWN_TYPE_NACK,
    OWN_TYPE_CMD,         /* *WHO*WHAT*WHERE## or *WHO*WHAT*WHERE*WHEN## */
    OWN_TYPE_STATUS_REQ,  /* *#WHO*WHERE## */
    OWN_TYPE_DIM_REQ,     /* *#WHO*WHERE*DIM## */
    OWN_TYPE_DIM_WRITE    /* *#WHO*WHERE*#DIM*V1*V2...## */
} own_msg_type_t;

typedef struct {
    own_msg_type_t type;
    int who;
    char what[32];
    char where[64];
    char when[32];
    int dim;
    int dim_sub;
    bool has_dim_sub;
    int dim_sub2;
    bool has_dim_sub2;
    char values[OWN_MAX_VALS][32];
    size_t val_count;
} own_frame_t;

/* Parses a single OpenWebNet frame (with or without trailing \r\n).
 * Strictly rejects frames whose fields would truncate or exceed token limits.
 */
bool own_parse_frame(const char *raw, own_frame_t *out);

/* Returns true if WHO is one of the 10xx config/diagnostic WHOs. */
bool own_is_config_who(int who);

/* Maps OpenWebNet WHO (standard or 10xx) to BTicino SCS_SYS byte, or -1 if unmapped. */
int own_who_to_scs_sys(int who);

#ifdef __cplusplus
}
#endif

#endif /* OWN_PROTOCOL_H */
