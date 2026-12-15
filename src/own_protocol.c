#include "own_protocol.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parse_int_strict(const char *s, int *out) {
    if (!s || !*s) {
        return false;
    }
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (*end != '\0' || v < -1 || v > 999999) {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool copy_field_checked(char *dst, size_t dst_cap, const char *src) {
    if (!dst || !src || dst_cap == 0) {
        return false;
    }
    size_t slen = strlen(src);
    if (slen >= dst_cap) {
        return false; /* Reject instead of silent truncation */
    }
    memcpy(dst, src, slen + 1);
    return true;
}

bool own_is_config_who(int who) {
    if (who < 1000 || who > 1027) {
        return false;
    }
    /* Bitmask from F461 bt_device (0x8442133): 1000,1001,1004,1005,1008,1013,1018,1022,1027 */
    uint32_t shift = (uint32_t)(who - 1000);
    return ((0x08442133u >> shift) & 1u) != 0;
}

int own_who_to_scs_sys(int who) {
    switch (who) {
        case 0:  case 1:  case 2:
        case 15: case 25: case 1000: case 1001: return 0x01;
        case 3:  case 18: case 1018:            return 0x02;
        case 4:  case 1004:                     return 0x03;
        case 5:  case 1005:                     return 0x04;
        case 27: case 1027:                     return 0x05;
        case 8:  case 1008:                     return 0x06;
        case 22: case 1022:                     return 0x08;
        case 9:                                 return 0x09;
        case 13: case 1013:                     return 0x0F;
        default:                                return -1;
    }
}

bool own_parse_frame(const char *raw, own_frame_t *out) {
    if (!raw || !out) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    char buf[OWN_MAX_FRAME_LEN];
    size_t len = strnlen(raw, sizeof(buf));
    if (len == 0 || len >= sizeof(buf)) {
        return false;
    }
    memcpy(buf, raw, len);
    buf[len] = '\0';

    while (len > 0 && (buf[len - 1] == '\r' || buf[len - 1] == '\n')) {
        buf[--len] = '\0';
    }
    if (len < 4 || buf[0] != '*' || buf[len - 2] != '#' || buf[len - 1] != '#') {
        return false;
    }
    if (strcmp(buf, OWN_ACK) == 0) {
        out->type = OWN_TYPE_ACK;
        return true;
    }
    if (strcmp(buf, OWN_NACK) == 0) {
        out->type = OWN_TYPE_NACK;
        return true;
    }

    /* Validate allowed characters inside *...## */
    for (size_t i = 1; i + 2 < len; ++i) {
        unsigned char c = (unsigned char)buf[i];
        if (c != '*' && c != '#' && !isalnum(c)) {
            return false;
        }
    }

    /* Strip leading '*' and trailing '##' */
    buf[len - 2] = '\0';
    char *p = buf + 1;

    bool is_status = false;
    if (*p == '#') {
        is_status = true;
        p++;
    }

    char *tokens[24];
    size_t ntok = 0;
    char *cur = p;
    while (true) {
        if (ntok >= 24) {
            return false; /* Too many tokens: reject instead of silently dropping */
        }
        tokens[ntok++] = cur;
        char *star = strchr(cur, '*');
        if (!star) {
            break;
        }
        *star = '\0';
        cur = star + 1;
    }

    if (ntok < 1 || !parse_int_strict(tokens[0], &out->who)) {
        return false;
    }

    if (!is_status) {
        /* *WHO*WHAT##, *WHO*WHAT*WHERE##, or *WHO*WHAT*WHERE*WHEN## */
        if (ntok < 2 || ntok > 4) {
            return false;
        }
        out->type = OWN_TYPE_CMD;
        if (!copy_field_checked(out->what, sizeof(out->what), tokens[1])) {
            return false;
        }
        if (ntok >= 3 && !copy_field_checked(out->where, sizeof(out->where), tokens[2])) {
            return false;
        }
        if (ntok == 4 && !copy_field_checked(out->when, sizeof(out->when), tokens[3])) {
            return false;
        }
        return true;
    }

    /* Status / Dimension: *#WHO##, *#WHO*WHERE##, *#WHO*WHERE*DIM##, or *#WHO*WHERE*#DIM*V1...## */
    if (ntok == 1) {
        out->type = OWN_TYPE_STATUS_REQ;
        return true;
    }
    if (!copy_field_checked(out->where, sizeof(out->where), tokens[1])) {
        return false;
    }
    if (ntok == 2) {
        out->type = OWN_TYPE_STATUS_REQ;
        return true;
    }

    const char *dim_tok = tokens[2];
    const char *dim_num = dim_tok;
    if (dim_tok[0] == '#') {
        out->type = OWN_TYPE_DIM_WRITE;
        dim_num = dim_tok + 1;
    } else {
        out->type = OWN_TYPE_DIM_REQ;
    }
    const char *hash = strchr(dim_num, '#');
    if (hash) {
        char base_buf[32];
        size_t blen = (size_t)(hash - dim_num);
        if (blen == 0 || blen >= sizeof(base_buf)) {
            return false;
        }
        memcpy(base_buf, dim_num, blen);
        base_buf[blen] = '\0';
        if (!parse_int_strict(base_buf, &out->dim) || out->dim < 0) {
            return false;
        }
        const char *sub1 = hash + 1;
        const char *hash2 = strchr(sub1, '#');
        if (hash2) {
            char sub1_buf[32];
            size_t s1len = (size_t)(hash2 - sub1);
            if (s1len == 0 || s1len >= sizeof(sub1_buf)) {
                return false;
            }
            memcpy(sub1_buf, sub1, s1len);
            sub1_buf[s1len] = '\0';
            if (!parse_int_strict(sub1_buf, &out->dim_sub) ||
                !parse_int_strict(hash2 + 1, &out->dim_sub2) ||
                out->dim_sub < 0 || out->dim_sub2 < 0) {
                return false;
            }
            out->has_dim_sub = true;
            out->has_dim_sub2 = true;
        } else {
            if (!parse_int_strict(sub1, &out->dim_sub) || out->dim_sub < 0) {
                return false;
            }
            out->has_dim_sub = true;
        }
    } else {
        if (!parse_int_strict(dim_num, &out->dim)) {
            return false;
        }
    }

    if (ntok - 3 > OWN_MAX_VALS) {
        return false; /* Reject excess dimension values instead of dropping */
    }
    for (size_t i = 3; i < ntok; ++i) {
        if (!copy_field_checked(out->values[out->val_count++], sizeof(out->values[0]), tokens[i])) {
            return false;
        }
    }
    return true;
}
