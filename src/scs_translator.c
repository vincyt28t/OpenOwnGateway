#include "translators/tr_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int64_t ctx_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000L);
}

bool tr_parse_int_range(const char *s, int min_v, int max_v, int *out) {
    if (!s || !*s) {
        return false;
    }
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (*end != '\0' || v < min_v || v > max_v) {
        return false;
    }
    *out = (int)v;
    return true;
}

bool tr_parse_two_ints(const char *s, char sep, int min_a, int max_a,
                       int min_b, int max_b, int *out_a, int *out_b) {
    if (!s || !*s) {
        return false;
    }
    const char *p = strchr(s, sep);
    if (!p) {
        return false;
    }
    char buf_a[32];
    size_t len_a = (size_t)(p - s);
    if (len_a == 0 || len_a >= sizeof(buf_a)) {
        return false;
    }
    memcpy(buf_a, s, len_a);
    buf_a[len_a] = '\0';
    return tr_parse_int_range(buf_a, min_a, max_a, out_a) &&
           tr_parse_int_range(p + 1, min_b, max_b, out_b);
}

bool tr_parse_three_ints(const char *s, char sep, int min_a, int max_a,
                         int min_b, int max_b, int min_c, int max_c,
                         int *out_a, int *out_b, int *out_c) {
    if (!s || !*s) {
        return false;
    }
    const char *p1 = strchr(s, sep);
    if (!p1) {
        return false;
    }
    const char *p2 = strchr(p1 + 1, sep);
    if (!p2) {
        return false;
    }
    char buf_a[32], buf_b[32];
    size_t len_a = (size_t)(p1 - s);
    size_t len_b = (size_t)(p2 - (p1 + 1));
    if (len_a == 0 || len_a >= sizeof(buf_a) || len_b == 0 || len_b >= sizeof(buf_b)) {
        return false;
    }
    memcpy(buf_a, s, len_a);
    buf_a[len_a] = '\0';
    memcpy(buf_b, p1 + 1, len_b);
    buf_b[len_b] = '\0';
    return tr_parse_int_range(buf_a, min_a, max_a, out_a) &&
           tr_parse_int_range(buf_b, min_b, max_b, out_b) &&
           tr_parse_int_range(p2 + 1, min_c, max_c, out_c);
}

uint8_t scs_checksum(const uint8_t *wire, size_t len) {
    uint8_t cks = 0;
    if (!wire || len < 5) {
        return 0;
    }
    for (size_t i = 1; i < len - 2; ++i) {
        cks ^= wire[i];
    }
    return cks;
}

void scs_build_std(scs_frame_t *out, uint8_t des, uint8_t loc, uint8_t cmd, uint8_t arg) {
    out->len = SCS_STD_LEN;
    out->bytes[0] = SCS_STX;
    out->bytes[1] = des;
    out->bytes[2] = loc;
    out->bytes[3] = cmd;
    out->bytes[4] = arg;
    out->bytes[5] = (uint8_t)(des ^ loc ^ cmd ^ arg);
    out->bytes[6] = SCS_ETX;
}

void scs_build_ext(scs_frame_t *out, uint8_t des1, uint8_t des2, uint8_t des3,
                   uint8_t loc1, uint8_t loc2, uint8_t loc3, uint8_t cmd, uint8_t arg) {
    out->len = SCS_EXT_LEN;
    out->bytes[0] = SCS_STX;
    out->bytes[1] = des1;
    out->bytes[2] = des2;
    out->bytes[3] = des3;
    out->bytes[4] = loc1;
    out->bytes[5] = loc2;
    out->bytes[6] = loc3;
    out->bytes[7] = cmd;
    out->bytes[8] = arg;
    out->bytes[9] = scs_checksum(out->bytes, SCS_EXT_LEN);
    out->bytes[10] = SCS_ETX;
}

bool tr_parse_scs_addr(const char *where, uint8_t *addr_out, bool *is_group,
                       bool *is_area, bool *is_gen) {
    *is_group = false;
    *is_area = false;
    *is_gen = false;
    *addr_out = 0;
    if (!where || !*where) {
        return false;
    }
    if (strcmp(where, "0") == 0) {
        *is_gen = true;
        return true;
    }
    if (strcmp(where, "00") == 0) {
        *is_area = true;
        *addr_out = 0x00;
        return true;
    }
    if (strcmp(where, "100") == 0) {
        *is_area = true;
        *addr_out = 0x0A;
        return true;
    }
    if (where[0] == '#') {
        int grp = 0;
        if (!tr_parse_int_range(where + 1, 1, 255, &grp)) {
            return false;
        }
        *is_group = true;
        *addr_out = (uint8_t)grp;
        return true;
    }
    size_t len = strlen(where);
    if (len == 1) {
        if (where[0] < '1' || where[0] > '9') {
            return false;
        }
        *is_area = true;
        *addr_out = (uint8_t)(where[0] - '0');
        return true;
    }
    if (len == 2) {
        if (where[0] < '0' || where[0] > '9' || where[1] < '0' || where[1] > '9') {
            return false;
        }
        *addr_out = (uint8_t)(((where[0] - '0') << 4) | (where[1] - '0'));
        return true;
    }
    if (len == 4) {
        for (size_t i = 0; i < 4; ++i) {
            if (where[i] < '0' || where[i] > '9') {
                return false;
            }
        }
        int a = (where[0] - '0') * 10 + (where[1] - '0');
        int pl = (where[2] - '0') * 10 + (where[3] - '0');
        if (a > 15 || pl > 15) {
            return false;
        }
        *addr_out = (uint8_t)((a << 4) | pl);
        return true;
    }
    return false;
}

bool tr_parse_where_with_bus(const char *where, uint8_t *addr_out, bool *is_group,
                             bool *is_area, bool *is_gen, uint8_t *bus_out, bool *has_bus) {
    *has_bus = false;
    *bus_out = 0;
    if (!where || !*where) {
        return false;
    }
    char base[64];
    const char *tag = strstr(where, "#4#");
    if (tag) {
        size_t blen = (size_t)(tag - where);
        if (blen == 0 || blen >= sizeof(base)) {
            return false;
        }
        memcpy(base, where, blen);
        base[blen] = '\0';
        int bus = 0;
        if (!tr_parse_int_range(tag + 3, 1, 15, &bus)) {
            return false;
        }
        *has_bus = true;
        *bus_out = (uint8_t)bus;
        if (!tr_parse_scs_addr(base, addr_out, is_group, is_area, is_gen)) {
            return false;
        }
        if (*is_group && (*addr_out < 1 || *addr_out > 15)) {
            return false;
        }
        return true;
    }
    size_t wlen = strlen(where);
    if (wlen > 2 && wlen < sizeof(base) && strcmp(where + wlen - 2, "#3") == 0) {
        memcpy(base, where, wlen - 2);
        base[wlen - 2] = '\0';
        return tr_parse_scs_addr(base, addr_out, is_group, is_area, is_gen);
    }
    return tr_parse_scs_addr(where, addr_out, is_group, is_area, is_gen);
}

void tr_format_scs_addr(uint8_t b, char *out, size_t cap) {
    uint8_t hi = (uint8_t)((b >> 4) & 0x0F);
    uint8_t lo = (uint8_t)(b & 0x0F);
    if (hi < 10 && lo < 10) {
        snprintf(out, cap, "%u%u", (unsigned)hi, (unsigned)lo);
    } else {
        snprintf(out, cap, "%02u%02u", (unsigned)hi, (unsigned)lo);
    }
}

bool own_to_scs(const own_frame_t *in, own_to_scs_result_t *out) {
    if (!in || !out) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    if (in->who == 99 || in->who == 98) {
        out->handled_locally = true;
        snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_ACK);
        return true;
    }
    if (in->when[0] != '\0') {
        return false;
    }
    switch (in->who) {
        case 0:
        case 15: return translate_who0_who15(in, out);
        case 1:
        case 2:  return translate_who1_who2(in, out);
        case 3:  return translate_who3(in, out);
        case 4:  return translate_who4(in, out);
        case 5:  return translate_who5(in, out);
        case 6:  return translate_who6(in, out);
        case 8:  return translate_who8(in, out);
        case 9:  return translate_who9(in, out);
        case 13: return translate_who13_local(in, out);
        case 14: return translate_who14(in, out);
        case 16: return translate_who16(in, out);
        case 18: return translate_who18(in, out);
        case 22: return translate_who22(in, out);
        case 25: return translate_who25(in, out);
        default:
            if (own_is_config_who(in->who)) {
                return translate_who_10xx(in, out);
            }
            return false;
    }
}

bool scs_to_own(const scs_frame_t *in, char *out_own, size_t out_cap) {
    if (!in || !out_own || out_cap == 0) {
        return false;
    }
    if (in->len == SCS_STD_LEN) {
        return scs_std_to_own(in, out_own, out_cap);
    }
    if (in->len == SCS_EXT_LEN) {
        return scs_ext_to_own(in, out_own, out_cap);
    }
    return false;
}

void scs_tx_ctx_init(scs_tx_ctx_t *ctx) {
    if (ctx) {
        memset(ctx, 0, sizeof(*ctx));
    }
}

void scs_tx_ctx_record(scs_tx_ctx_t *ctx, const own_frame_t *own, const own_to_scs_result_t *scs) {
    if (!ctx || !own || !scs || scs->frame_count == 0) {
        return;
    }
    const scs_frame_t *f = &scs->frames[0];
    if (own->who == 3 && f->len == SCS_STD_LEN && f->bytes[1] == 0xAA && f->bytes[3] == 0x16) {
        ctx->who3.active = true;
        ctx->who3.req_dim = (own->type == OWN_TYPE_DIM_REQ) ? own->dim : -1;
        ctx->who3.zone = (own->type == OWN_TYPE_STATUS_REQ && own->where[0] == '#')
                             ? (uint8_t)atoi(own->where + 1)
                             : 0;
        ctx->who3.pending_reg = 0;
        ctx->who3.reg_mask = 0;
        memset(ctx->who3.regs, 0, sizeof(ctx->who3.regs));
        ctx->who3.ts_ms = ctx_now_ms();
    }
    scs_pending_req_t *e = &ctx->entries[ctx->head];
    e->who = own->who;
    e->type = (int)own->type;
    e->dim = own->dim;
    e->dim_sub = own->dim_sub;
    e->has_dim_sub = own->has_dim_sub;
    if (f->len == SCS_EXT_LEN && (f->bytes[1] == 0xEC || f->bytes[1] == 0xE4)) {
        e->bus = f->bytes[2];
        e->addr = (f->bytes[5] == 0xB8 || f->bytes[5] == 0xB1 ||
                   f->bytes[5] == 0xB3 || f->bytes[5] == 0xB5)
                      ? f->bytes[6]
                      : f->bytes[5];
        e->sys = 0;
    } else if (f->len == SCS_STD_LEN) {
        uint8_t d = f->bytes[1];
        e->bus = 0;
        e->addr = (own->who == 16 || d == 0xB1 || d == 0xB3 || d == 0xB5 || d == 0xB8 || d == 0xC1)
                      ? f->bytes[2]
                      : d;
        e->sys = 0;
    } else {
        e->bus = (f->len == SCS_EXT_LEN) ? (uint8_t)(f->bytes[3] >> 4) : 0;
        e->addr = (f->len >= 3) ? f->bytes[2] : 0;
        e->sys = (f->len == SCS_EXT_LEN) ? f->bytes[3] : 0;
    }
    snprintf(e->what, sizeof(e->what), "%s", own->what);
    e->ts_ms = ctx_now_ms();
    e->valid = true;
    ctx->head = (ctx->head + 1U) % SCS_CTX_CAP;
}

static scs_pending_req_t *ctx_find_match(scs_tx_ctx_t *ctx, const scs_frame_t *in) {
    if (!ctx || !in) {
        return NULL;
    }
    int64_t now = ctx_now_ms();

    if (in->len == SCS_STD_LEN) {
        uint8_t des = in->bytes[1];
        uint8_t loc = in->bytes[2];
        uint8_t cmd = in->bytes[3];
        uint8_t arg = in->bytes[4];
        if (cmd == 0x15 && arg == 0x00) {
            for (size_t step = 1; step <= SCS_CTX_CAP; ++step) {
                size_t idx = (ctx->head + SCS_CTX_CAP - step) % SCS_CTX_CAP;
                scs_pending_req_t *e = &ctx->entries[idx];
                if (!e->valid) continue;
                if ((now - e->ts_ms) > 5000LL) {
                    e->valid = false;
                    continue;
                }
                bool is_bcast = (des == 0xB1 || des == 0xB3 || des == 0xB5 || des == 0xB8);
                uint8_t match_addr = is_bcast ? loc : des;
                if (is_bcast && e->who == 0 && e->type == OWN_TYPE_STATUS_REQ && e->addr == loc) {
                    return e;
                }
                if (e->who == 2 && e->type == OWN_TYPE_STATUS_REQ && e->bus == 0 &&
                    e->addr == match_addr) {
                    return e;
                }
            }
        }
        uint8_t tp = (uint8_t)(des >> 4);
        if (des == 0xB4 && loc == 0xC1 && cmd == 0x4C) {
            for (size_t step = 1; step <= SCS_CTX_CAP; ++step) {
                size_t idx = (ctx->head + SCS_CTX_CAP - step) % SCS_CTX_CAP;
                scs_pending_req_t *e = &ctx->entries[idx];
                if (!e->valid) continue;
                if ((now - e->ts_ms) > 5000LL) {
                    e->valid = false;
                    continue;
                }
                if (e->who == 5 && (strncmp(e->what, "36#", 3) == 0 || strncmp(e->what, "50#", 3) == 0)) {
                    return e;
                }
            }
        }
        if ((tp == 0x09 || tp == 0x0A || tp == 0x0B) && (cmd & 0xF0) == 0x80) {
            for (size_t step = 1; step <= SCS_CTX_CAP; ++step) {
                size_t idx = (ctx->head + SCS_CTX_CAP - step) % SCS_CTX_CAP;
                scs_pending_req_t *e = &ctx->entries[idx];
                if (!e->valid) continue;
                if ((now - e->ts_ms) > 5000LL) {
                    e->valid = false;
                    continue;
                }
                if (e->who == 16 && e->addr == loc) {
                    return e;
                }
            }
        }
        return NULL;
    }

    if (in->len != SCS_EXT_LEN) {
        return NULL;
    }
    uint8_t des1 = in->bytes[1];
    uint8_t des2 = in->bytes[2];
    uint8_t des3 = in->bytes[3];
    uint8_t loc1 = in->bytes[4];
    uint8_t loc2 = in->bytes[5];

    for (size_t step = 1; step <= SCS_CTX_CAP; ++step) {
        size_t idx = (ctx->head + SCS_CTX_CAP - step) % SCS_CTX_CAP;
        scs_pending_req_t *e = &ctx->entries[idx];
        if (!e->valid) {
            continue;
        }
        if ((now - e->ts_ms) > 5000LL) {
            e->valid = false;
            continue;
        }
        /* WHO 0 / WHO 2 multi-bus EC/E4 <des> <loc> 15 00 -> *#0*... / *#2*... */
        if ((des1 == 0xEC || des1 == 0xE4) &&
            in->bytes[7] == 0x15 && in->bytes[8] == 0x00 &&
            (e->who == 0 || e->who == 2) && e->type == OWN_TYPE_STATUS_REQ && e->bus == des2) {
            uint8_t d = in->bytes[5];
            bool is_bcast = (d == 0xB1 || d == 0xB3 || d == 0xB5 || d == 0xB8);
            uint8_t match_addr = is_bcast ? in->bytes[6] : d;
            if (e->addr == match_addr && (e->who == 2 || is_bcast)) {
                return e;
            }
        }
        /* WHO 1 1#<spd> vs DIM 1 (both use 42 0D 00 00 <spd>) */
        if ((des1 == 0xD1 || des1 == 0xD2 || des1 == 0xD5) && (des3 & 0x0F) == 0x01 &&
            loc1 == 0x42 && loc2 == 0x0D && in->bytes[6] == 0x00 && in->bytes[7] == 0x00 &&
            e->who == 1 && e->type == OWN_TYPE_CMD && e->addr == des2 && e->sys == des3) {
            return e;
        }
        /* WHO 1 DIM 8 vs DIM 9 (both can use 44 07 00 <hi> <lo>) */
        if ((des1 == 0xD1 || des1 == 0xD2 || des1 == 0xD5) && (des3 & 0x0F) == 0x01 &&
            (loc1 == 0x42 || loc1 == 0x44) && loc2 == 0x07 &&
            e->who == 1 && (e->dim == 8 || e->dim == 9) && e->addr == des2 && e->sys == des3) {
            return e;
        }
        /* WHO 2 WHAT 10/11/12 or DIM 11#pri / DIM 21 (shares 42 09 with legacy DIM 11) */
        if ((des1 == 0xD1 || des1 == 0xD2 || des1 == 0xD5) &&
            ((des3 & 0x0F) == 0x01 || (des1 == 0xD5 && (des3 & 0x0F) == 0x00)) &&
            loc1 == 0x42 && loc2 == 0x09 && e->who == 2 && e->addr == des2 && e->sys == des3 &&
            (e->type == OWN_TYPE_CMD ||
             (e->type == OWN_TYPE_DIM_WRITE && ((e->dim == 11 && e->has_dim_sub) || e->dim == 21)))) {
            return e;
        }
        /* WHO 14 vs WHO 1 DIM 14 disambiguation */
        if (des1 == 0xD1 && des3 == 0x01 && loc1 == 0x42 && loc2 == 0x0B &&
            e->addr == des2 && e->who == 1 && e->dim == 14) {
            return e;
        }
        /* WHO 18 DIM 511..513 vs DIM 56..58 disambiguation (shared 0x50 0x1A..0x1C) */
        if ((des1 == 0xD1 || des1 == 0xD2) && (des3 & 0x0F) == 0x02 &&
            loc1 == 0x34 && loc2 == 0x50 &&
            in->bytes[6] >= 0x1A && in->bytes[6] <= 0x1C &&
            e->who == 18 && e->addr == des2 && e->sys == des3 &&
            e->dim >= 511 && e->dim <= 513) {
            return e;
        }
        /* WHO 1000..1027 WHAT=5 vs DIM=0 (both use 0x8C 00 01 00) & WHO 1000 vs 1001 */
        if ((des1 == 0xD1 || des1 == 0xD2) && des3 <= 0x0F && (loc1 == 0x42 || loc1 == 0x4C) &&
            loc2 >= 0x80 && loc2 <= 0x8F && e->addr == des2 &&
            (own_is_config_who(e->who) && (e->sys == des3 || (e->who == 1000 && des3 == 0x01)))) {
            if (loc2 == 0x8C && in->bytes[7] == 0x01 && in->bytes[8] == 0x00 &&
                e->type == OWN_TYPE_CMD) {
                return e;
            }
            if (e->who == 1000 && des3 == 0x01) {
                return e;
            }
        }
    }
    return NULL;
}

static bool who3_f521_try_handle(scs_tx_ctx_t *ctx, const scs_frame_t *in,
                                 char *out_own, size_t out_cap) {
    if (!ctx || !in || in->len != SCS_STD_LEN || in->bytes[1] != 0xAA || !ctx->who3.active) {
        return false;
    }
    if ((ctx_now_ms() - ctx->who3.ts_ms) > 8000LL) {
        ctx->who3.active = false;
        return false;
    }
    uint8_t loc = in->bytes[2];
    uint8_t cmd = in->bytes[3];
    uint8_t arg = in->bytes[4];
    if (cmd == 0x19 && loc == 0x00 &&
        ((arg >= 0x06 && arg <= 0x09) || (arg >= 0x10 && arg <= 0x14))) {
        ctx->who3.pending_reg = arg;
        out_own[0] = '\0';
        return true;
    }
    if (cmd == 0x1A && loc == 0x00 && ctx->who3.pending_reg != 0) {
        uint8_t reg = ctx->who3.pending_reg;
        ctx->who3.pending_reg = 0;
        ctx->who3.regs[reg] = arg;
        ctx->who3.reg_mask |= (1u << reg);
        if (reg == 0x14) {
            if (ctx->who3.zone >= 1 && ctx->who3.zone <= 8) {
                int st = (arg >> (ctx->who3.zone - 1)) & 1;
                snprintf(out_own, out_cap, "*3*%d*#%u##", st, (unsigned)ctx->who3.zone);
            } else {
                size_t pos = 0;
                out_own[0] = '\0';
                for (int z = 1; z <= 8 && pos < out_cap; ++z) {
                    int st = (arg >> (z - 1)) & 1;
                    int w = snprintf(out_own + pos, out_cap - pos, "*3*%d*#%d##", st, z);
                    if (w < 0 || (size_t)w >= out_cap - pos) break;
                    pos += (size_t)w;
                }
            }
            ctx->who3.active = false;
            return true;
        }
        if (ctx->who3.req_dim == 1 && reg == 0x13) {
            snprintf(out_own, out_cap, "*#3*10*1*%u##", (unsigned)arg);
            ctx->who3.active = false;
            return true;
        }
        if (ctx->who3.req_dim == 2 && reg == 0x12) {
            snprintf(out_own, out_cap, "*#3*10*2*%u##", (unsigned)arg);
            ctx->who3.active = false;
            return true;
        }
        if (ctx->who3.req_dim == 3 && (reg == 0x10 || reg == 0x11)) {
            if ((ctx->who3.reg_mask & 0x00030000u) == 0x00030000u) {
                uint32_t v = ((uint32_t)ctx->who3.regs[0x11] << 8) | ctx->who3.regs[0x10];
                snprintf(out_own, out_cap, "*#3*10*3*%u##", v);
                ctx->who3.active = false;
                return true;
            }
            out_own[0] = '\0';
            return true;
        }
        if (ctx->who3.req_dim == 4 && reg >= 0x06 && reg <= 0x09) {
            if ((ctx->who3.reg_mask & 0x000003C0u) == 0x000003C0u) {
                uint32_t v = (uint32_t)ctx->who3.regs[0x06] |
                             ((uint32_t)ctx->who3.regs[0x07] << 8) |
                             ((uint32_t)ctx->who3.regs[0x08] << 16) |
                             ((uint32_t)ctx->who3.regs[0x09] << 24);
                snprintf(out_own, out_cap, "*#3*10*4*%u##", v);
                ctx->who3.active = false;
                return true;
            }
            out_own[0] = '\0';
            return true;
        }
        if (ctx->who3.req_dim == 0) {
            if ((ctx->who3.reg_mask & 0x000F03C0u) == 0x000F03C0u) {
                uint32_t d1 = ctx->who3.regs[0x13];
                uint32_t d2 = ctx->who3.regs[0x12];
                uint32_t d3 = ((uint32_t)ctx->who3.regs[0x11] << 8) | ctx->who3.regs[0x10];
                uint32_t d4 = (uint32_t)ctx->who3.regs[0x06] |
                              ((uint32_t)ctx->who3.regs[0x07] << 8) |
                              ((uint32_t)ctx->who3.regs[0x08] << 16) |
                              ((uint32_t)ctx->who3.regs[0x09] << 24);
                snprintf(out_own, out_cap, "*#3*10*0*%u*%u*%u*%u##", d1, d2, d3, d4);
                ctx->who3.active = false;
                return true;
            }
            out_own[0] = '\0';
            return true;
        }
        /* Standalone fallback if register doesn't match active request */
        ctx->who3.active = false;
    }
    return false;
}

static void who18_record_seen32(scs_tx_ctx_t *ctx, uint8_t addr, uint8_t sys, uint8_t code, uint32_t val32) {
    if (!ctx) return;
    for (size_t i = 0; i < WHO18_SEEN32_CAP; ++i) {
        if (ctx->who18.seen32[i].valid &&
            ctx->who18.seen32[i].addr == addr &&
            ctx->who18.seen32[i].sys == sys &&
            ctx->who18.seen32[i].code == code) {
            ctx->who18.seen32[i].last_val32 = val32;
            return;
        }
    }
    who18_seen32_t *slot = &ctx->who18.seen32[ctx->who18.seen32_next % WHO18_SEEN32_CAP];
    ctx->who18.seen32_next = (ctx->who18.seen32_next + 1) % WHO18_SEEN32_CAP;
    slot->addr = addr;
    slot->sys = sys;
    slot->code = code;
    slot->last_val32 = val32;
    slot->valid = true;
}

static bool who18_has_seen32_gt16(const scs_tx_ctx_t *ctx, uint8_t addr, uint8_t sys, uint8_t code) {
    if (!ctx) return false;
    for (size_t i = 0; i < WHO18_SEEN32_CAP; ++i) {
        if (ctx->who18.seen32[i].valid &&
            ctx->who18.seen32[i].addr == addr &&
            ctx->who18.seen32[i].sys == sys &&
            ctx->who18.seen32[i].code == code) {
            return ctx->who18.seen32[i].last_val32 > 0xFFFFu;
        }
    }
    return false;
}

static int who18_code_to_dim(uint8_t code) {
    if (code >= 0x15 && code <= 0x1C) return 51 + (int)(code - 0x15);
    if (code == 0x1D) return 514;
    if (code == 0x10) return 52;
    if (code == 0x11) return 53;
    if (code == 0x12) return 54;
    if (code == 0x13) return 55;
    if (code == 0x14) return 56;
    if (code == 0x19) return 510;
    return -1;
}

static bool who18_emit_stream(scs_tx_ctx_t *ctx, char *out_own, size_t out_cap) {
    const uint8_t *b = ctx->who18.buf;
    size_t n = ctx->who18.buf_len;
    uint8_t td = ctx->who18.td;
    char where[16];
    format_energy_where(ctx->who18.addr, ctx->who18.sys, where, sizeof(where));
    out_own[0] = '\0';

    /* 1. Single 32-bit counter: DIM 51 (0x15), 53 (0x17), 54 (0x18), 55..58 */
    if ((td == 0x15 || td == 0x17 || td == 0x18) && n >= 4) {
        uint32_t val32 = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
                         ((uint32_t)b[2] << 8) | (uint32_t)b[3];
        who18_record_seen32(ctx, ctx->who18.addr, ctx->who18.sys, td, val32);
        int dim = who18_code_to_dim(td);
        snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val32);
        return true;
    }
    /* 2. Monthly totalizer with 2-digit year: DIM=52#YY#M (td=0x16) */
    if (td == 0x16 && n >= 6) {
        unsigned yy = (unsigned)b[0];
        unsigned mm = (unsigned)b[1];
        uint32_t val32 = ((uint32_t)b[2] << 24) | ((uint32_t)b[3] << 16) |
                         ((uint32_t)b[4] << 8) | (uint32_t)b[5];
        snprintf(out_own, out_cap, "*#18*%s*52#%u#%u*%u##", where, yy, mm, (unsigned)val32);
        return true;
    }
    /* 3. Daily 32-bit chunks: DIM=513#M (0x1C, current year) & DIM=514#M (0x1D, prev year)
     *    buf[0]=month (1..12), buf[1]=chunk (1->days 1..15, 2->days 16..31), then uint32_be[] */
    if ((td == 0x1C || td == 0x1D) && n >= 6) {
        int dim = (td == 0x1C) ? 513 : 514;
        unsigned mm = (unsigned)b[0];
        unsigned chunk = (unsigned)b[1];
        unsigned base_day = (chunk == 2) ? 16U : 1U;
        size_t pos = 0;
        for (size_t off = 2, i = 0; off + 4 <= n && pos < out_cap; off += 4, ++i) {
            unsigned day = base_day + (unsigned)i;
            if (day > 31) break;
            uint32_t val32 = ((uint32_t)b[off] << 24) | ((uint32_t)b[off + 1] << 16) |
                             ((uint32_t)b[off + 2] << 8) | (uint32_t)b[off + 3];
            int w = snprintf(out_own + pos, out_cap - pos, "*#18*%s*%d#%u*%u*%u##",
                             where, dim, mm, day, (unsigned)val32);
            if (w < 0 || (size_t)w >= out_cap - pos) break;
            pos += (size_t)w;
        }
        return pos > 0;
    }
    /* 4. Hourly 16-bit series: DIM=511#M#D (0x1A) & DIM=512#M (0x1B)
     *    511: buf[0]=month, buf[1]=day, then uint16_be[hour 1..24, 25=total]
     *    512: buf[0]=month, then uint16_be[hour 1..24, 25=avg] */
    if (td == 0x1A && n >= 4) {
        unsigned mm = (unsigned)b[0];
        unsigned dd = (unsigned)b[1];
        size_t pos = 0;
        for (size_t off = 2, i = 0; off + 2 <= n && pos < out_cap; off += 2, ++i) {
            unsigned tag = 1U + (unsigned)i;
            if (tag > 25) break;
            uint16_t val16 = (uint16_t)(((uint16_t)b[off] << 8) | (uint16_t)b[off + 1]);
            int w = snprintf(out_own + pos, out_cap - pos, "*#18*%s*511#%u#%u*%u*%u##",
                             where, mm, dd, tag, (unsigned)val16);
            if (w < 0 || (size_t)w >= out_cap - pos) break;
            pos += (size_t)w;
        }
        return pos > 0;
    }
    if (td == 0x1B && n >= 3) {
        unsigned mm = (unsigned)b[0];
        size_t pos = 0;
        for (size_t off = 1, i = 0; off + 2 <= n && pos < out_cap; off += 2, ++i) {
            unsigned tag = 1U + (unsigned)i;
            if (tag > 25) break;
            uint16_t val16 = (uint16_t)(((uint16_t)b[off] << 8) | (uint16_t)b[off + 1]);
            int w = snprintf(out_own + pos, out_cap - pos, "*#18*%s*512#%u*%u*%u##",
                             where, mm, tag, (unsigned)val16);
            if (w < 0 || (size_t)w >= out_cap - pos) break;
            pos += (size_t)w;
        }
        return pos > 0;
    }
    /* 5. FD=0x50, TD=0x19 -> DIM=510#<idx>*<vals>## */
    if (td == 0x19 && n >= 3) {
        size_t pos = 0;
        uint16_t v0 = (uint16_t)(((uint16_t)b[1] << 8) | b[2]);
        int w = snprintf(out_own + pos, out_cap - pos, "*#18*%s*510#%u*%u",
                         where, (unsigned)b[0], (unsigned)v0);
        if (w > 0 && (size_t)w < out_cap - pos) pos += (size_t)w;
        for (size_t i = 3; i < n && pos < out_cap; ++i) {
            w = snprintf(out_own + pos, out_cap - pos, "*%u", (unsigned)b[i]);
            if (w < 0 || (size_t)w >= out_cap - pos) break;
            pos += (size_t)w;
        }
        if (pos + 2 < out_cap) {
            out_own[pos++] = '#';
            out_own[pos++] = '#';
            out_own[pos] = '\0';
            return true;
        }
    }
    /* Generic fallback for 0x10..0x14 32-bit single values */
    if (td >= 0x10 && td <= 0x14 && n >= 4) {
        uint32_t val32 = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
                         ((uint32_t)b[2] << 8) | (uint32_t)b[3];
        who18_record_seen32(ctx, ctx->who18.addr, ctx->who18.sys, td, val32);
        int dim = who18_code_to_dim(td);
        if (dim > 0) {
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val32);
            return true;
        }
    }
    return false;
}

static bool who18_f521_try_handle(scs_tx_ctx_t *ctx, const scs_frame_t *in,
                                  char *out_own, size_t out_cap) {
    if (!ctx || !in || in->len != SCS_EXT_LEN ||
        (in->bytes[1] != 0xD1 && in->bytes[1] != 0xD2) ||
        (in->bytes[3] & 0x0F) != 0x02 || in->bytes[4] != 0x35) {
        return false;
    }
    uint8_t loc2 = in->bytes[5];
    uint8_t loc3 = in->bytes[6];
    uint8_t cmd = in->bytes[7];
    uint8_t arg = in->bytes[8];
    int64_t now = ctx_now_ms();

    /* Generic multi-frame header: 0x81..0x9F (count = loc2 - 0x80 continuation frames follow) */
    if (loc2 >= 0x81 && loc2 <= 0x9F && loc3 == 0x50 && cmd >= 0x10 && cmd <= 0x1D) {
        ctx->who18.pending = true;
        ctx->who18.addr = in->bytes[2];
        ctx->who18.sys = in->bytes[3];
        ctx->who18.fd = loc3;
        ctx->who18.td = cmd;
        ctx->who18.expected_rem = (uint8_t)(loc2 - 0x80 - 1);
        ctx->who18.buf[0] = arg;
        ctx->who18.buf_len = 1;
        ctx->who18.ts_ms = now;
        out_own[0] = '\0';
        return true;
    }

    /* Continuation frames: 0xA0..0xBF (rem = loc2 - 0xA0 counting down to 0) */
    if (loc2 >= 0xA0 && loc2 <= 0xBF) {
        uint8_t rem = (uint8_t)(loc2 - 0xA0);
        if (ctx->who18.pending &&
            (now - ctx->who18.ts_ms) <= 8000LL &&
            ctx->who18.addr == in->bytes[2] &&
            ctx->who18.sys == in->bytes[3]) {
            /* Silently skip duplicate continuation frame with same rem already consumed */
            if (rem == (uint8_t)(ctx->who18.expected_rem + 1) && ctx->who18.buf_len >= 4) {
                out_own[0] = '\0';
                return true;
            }
            if (ctx->who18.buf_len + 3 <= WHO18_STREAM_CAP) {
                ctx->who18.buf[ctx->who18.buf_len++] = loc3;
                ctx->who18.buf[ctx->who18.buf_len++] = cmd;
                ctx->who18.buf[ctx->who18.buf_len++] = arg;
            }
            ctx->who18.ts_ms = now;
            if (rem == 0) {
                bool ok = who18_emit_stream(ctx, out_own, out_cap);
                ctx->who18.has_last_a0 = true;
                ctx->who18.last_a0_addr = in->bytes[2];
                ctx->who18.last_a0_sys = in->bytes[3];
                ctx->who18.last_a0_td = ctx->who18.td;
                ctx->who18.last_a0_hdr_arg = ctx->who18.buf[0];
                ctx->who18.last_a0_bytes[0] = loc3;
                ctx->who18.last_a0_bytes[1] = cmd;
                ctx->who18.last_a0_bytes[2] = arg;
                ctx->who18.last_a0_ts_ms = now;
                ctx->who18.pending = false;
                return ok;
            }
            ctx->who18.expected_rem = (uint8_t)(rem - 1);
            out_own[0] = '\0';
            return true;
        }
        /* Silently absorb duplicate 0x35 0xA0 bus retransmissions within 500ms */
        if (rem == 0 && ctx->who18.has_last_a0 &&
            (now - ctx->who18.last_a0_ts_ms) <= 500LL &&
            ctx->who18.last_a0_addr == in->bytes[2] &&
            ctx->who18.last_a0_sys == in->bytes[3] &&
            ctx->who18.last_a0_bytes[0] == loc3 &&
            ctx->who18.last_a0_bytes[1] == cmd &&
            ctx->who18.last_a0_bytes[2] == arg) {
            out_own[0] = '\0';
            return true;
        }
        /* F521 back-to-back broadcast: 0x15 (DIM=51) A0 immediately followed by 0xA0 for 0x17 (DIM=53) */
        if (rem == 0 && ctx->who18.has_last_a0 &&
            ctx->who18.last_a0_td == 0x15 &&
            (now - ctx->who18.last_a0_ts_ms) <= 2000LL &&
            ctx->who18.last_a0_addr == in->bytes[2] &&
            ctx->who18.last_a0_sys == in->bytes[3]) {
            ctx->who18.addr = in->bytes[2];
            ctx->who18.sys = in->bytes[3];
            ctx->who18.td = 0x17;
            ctx->who18.buf[0] = ctx->who18.last_a0_hdr_arg;
            ctx->who18.buf[1] = loc3;
            ctx->who18.buf[2] = cmd;
            ctx->who18.buf[3] = arg;
            ctx->who18.buf_len = 4;
            bool ok = who18_emit_stream(ctx, out_own, out_cap);
            ctx->who18.last_a0_td = 0x17;
            ctx->who18.last_a0_bytes[0] = loc3;
            ctx->who18.last_a0_bytes[1] = cmd;
            ctx->who18.last_a0_bytes[2] = arg;
            ctx->who18.last_a0_ts_ms = now;
            ctx->who18.pending = false;
            return ok;
        }
        ctx->who18.pending = false;
    }
    return false;
}

static bool who22_rds_try_handle(scs_tx_ctx_t *ctx, const scs_frame_t *in,
                                 char *out_own, size_t out_cap) {
    if (!ctx || !in || in->len != SCS_EXT_LEN) return false;
    uint8_t d1 = in->bytes[1], mp = in->bytes[2], lr = in->bytes[3];
    if ((d1 != 0xD1 && d1 != 0xD2 && d1 != 0xD5) || (lr & 0xF0) != 0x80 || in->bytes[4] != 0x35) {
        return false;
    }
    int64_t now = ctx_now_ms();
    if (ctx->who22_rds.active && (now - ctx->who22_rds.ts_ms) > 8000LL) {
        ctx->who22_rds.active = false;
    }
    uint8_t loc2 = in->bytes[5], loc3 = in->bytes[6], cmd = in->bytes[7], arg = in->bytes[8];
    if (loc2 == 0x01 && loc3 == 0xC0 && cmd == 0x02) {
        ctx->who22_rds.active = true;
        ctx->who22_rds.d1 = d1;
        ctx->who22_rds.mp = mp;
        ctx->who22_rds.lr = lr;
        ctx->who22_rds.len = 0;
        ctx->who22_rds.data[ctx->who22_rds.len++] = arg;
        ctx->who22_rds.ts_ms = now;
        out_own[0] = '\0';
        return true;
    }
    if (!ctx->who22_rds.active || ctx->who22_rds.d1 != d1 ||
        ctx->who22_rds.mp != mp || ctx->who22_rds.lr != lr) {
        return false;
    }
    ctx->who22_rds.ts_ms = now;
    if (arg == 0x04) {
        for (int i = 0; i < 3 && ctx->who22_rds.len < sizeof(ctx->who22_rds.data); ++i) {
            ctx->who22_rds.data[ctx->who22_rds.len++] = in->bytes[5 + i];
        }
        uint8_t r = (uint8_t)(lr & 0x0F);
        uint8_t tp = (d1 == 0xD2) ? 0x0B : ((d1 == 0xD1) ? 0x09 : ((r == 0x01) ? 0x0A : 0x09));
        char where[24];
        if (tp == 0x0B && mp == 0x00 && r == 0x00) snprintf(where, sizeof(where), "0");
        else if (tp == 0x0A && r == 0x01) snprintf(where, sizeof(where), "4#%u", (unsigned)mp);
        else if (tp == 0x0A && r == 0x02) snprintf(where, sizeof(where), "%u", (unsigned)mp);
        else if (tp == 0x09 && mp == 0xF0 && r == 0x00) snprintf(where, sizeof(where), "1#1");
        else snprintf(where, sizeof(where), "3#%u#%u", (unsigned)mp, (unsigned)r);

        size_t pos = 0;
        int w = snprintf(out_own + pos, out_cap - pos, "*#22*%s*10", where);
        if (w > 0 && (size_t)w < out_cap - pos) pos += (size_t)w;
        for (size_t i = 0; i < ctx->who22_rds.len && pos < out_cap; ++i) {
            w = snprintf(out_own + pos, out_cap - pos, "*%u", (unsigned)ctx->who22_rds.data[i]);
            if (w < 0 || (size_t)w >= out_cap - pos) break;
            pos += (size_t)w;
        }
        if (pos + 2 < out_cap) {
            out_own[pos++] = '#';
            out_own[pos++] = '#';
            out_own[pos] = '\0';
        }
        ctx->who22_rds.active = false;
        return true;
    }
    for (int i = 0; i < 4 && ctx->who22_rds.len < sizeof(ctx->who22_rds.data); ++i) {
        ctx->who22_rds.data[ctx->who22_rds.len++] = in->bytes[5 + i];
    }
    out_own[0] = '\0';
    return true;
}

static bool who16_rds_try_handle(scs_tx_ctx_t *ctx, const scs_frame_t *in,
                                 char *out_own, size_t out_cap) {
    if (!ctx || !in || in->len != SCS_EXT_LEN ||
        in->bytes[1] != 0xD1 || in->bytes[3] != 0xF8 || in->bytes[4] != 0x35) {
        return false;
    }
    uint8_t src = in->bytes[2];
    uint8_t loc2 = in->bytes[5];
    uint8_t loc3 = in->bytes[6];
    uint8_t cmd = in->bytes[7];
    uint8_t arg = in->bytes[8];
    if (loc2 == 0x01 && loc3 == 0xC0 && cmd == 0x02) {
        ctx->who16_rds.active = true;
        ctx->who16_rds.src = src;
        ctx->who16_rds.ts_ms = ctx_now_ms();
        int w = snprintf(ctx->who16_rds.buf, sizeof(ctx->who16_rds.buf), "%u", (unsigned)arg);
        ctx->who16_rds.len = (w > 0 && (size_t)w < sizeof(ctx->who16_rds.buf)) ? (size_t)w : 0;
        out_own[0] = '\0';
        return true;
    }
    if (!ctx->who16_rds.active || src != ctx->who16_rds.src) {
        return false;
    }
    if ((ctx_now_ms() - ctx->who16_rds.ts_ms) > 8000LL) {
        ctx->who16_rds.active = false;
        return false;
    }
    if (arg == 0x04) {
        int w = snprintf(ctx->who16_rds.buf + ctx->who16_rds.len,
                         sizeof(ctx->who16_rds.buf) - ctx->who16_rds.len,
                         "*%u*%u*%u", (unsigned)loc2, (unsigned)loc3, (unsigned)cmd);
        if (w > 0 && (size_t)w < sizeof(ctx->who16_rds.buf) - ctx->who16_rds.len) {
            ctx->who16_rds.len += (size_t)w;
        }
        snprintf(out_own, out_cap, "*#16*10%u*8*%s##",
                 (unsigned)ctx->who16_rds.src, ctx->who16_rds.buf);
        ctx->who16_rds.active = false;
        return true;
    }
    int w = snprintf(ctx->who16_rds.buf + ctx->who16_rds.len,
                     sizeof(ctx->who16_rds.buf) - ctx->who16_rds.len,
                     "*%u*%u*%u*%u", (unsigned)loc2, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
    if (w > 0 && (size_t)w < sizeof(ctx->who16_rds.buf) - ctx->who16_rds.len) {
        ctx->who16_rds.len += (size_t)w;
    }
    out_own[0] = '\0';
    return true;
}

static bool who6_8_try_handle(scs_tx_ctx_t *ctx, const scs_frame_t *in,
                              char *out_own, size_t out_cap) {
    if (!ctx || !in || in->len != SCS_STD_LEN || (in->bytes[3] & 0xF0) != 0x60) {
        return false;
    }
    uint8_t des = in->bytes[1];
    uint8_t loc = in->bytes[2];
    uint8_t cmd = in->bytes[3];
    uint8_t arg = in->bytes[4];
    uint16_t addr12 = (uint16_t)((((uint16_t)(cmd & 0x0Fu)) << 8) | loc);
    int64_t now = ctx_now_ms();

    /* Ignore rapid duplicate bus retransmissions within 100 ms (e.g. 96 A4 x3, B4 x2) */
    if (ctx->who6_8.has_last_frame &&
        (now - ctx->who6_8.last_ts_ms) <= 100LL &&
        ctx->who6_8.last_des == des &&
        ctx->who6_8.last_loc == loc &&
        ctx->who6_8.last_cmd == cmd &&
        ctx->who6_8.last_arg == arg) {
        out_own[0] = '\0';
        return true;
    }
    ctx->who6_8.has_last_frame = true;
    ctx->who6_8.last_des = des;
    ctx->who6_8.last_loc = loc;
    ctx->who6_8.last_cmd = cmd;
    ctx->who6_8.last_arg = arg;
    ctx->who6_8.last_ts_ms = now;

    /* Pair 0x98 (autoswitching / camera sliding) with immediately following 0xA0 selector frame */
    if (des == 0x98 && (arg == 0xA4 || arg == 0xA0 || arg == 0xA7 || arg == 0xA3)) {
        ctx->who6_8.has_98 = true;
        ctx->who6_8.last_98_addr12 = addr12;
        ctx->who6_8.last_98_ts_ms = now;
        return false; /* Let scs_to_own emit *6*1|0|31|32*<addr12>## */
    }
    if (des == 0xA0 && ctx->who6_8.has_98 &&
        ctx->who6_8.last_98_addr12 == addr12 &&
        (now - ctx->who6_8.last_98_ts_ms) <= 500LL) {
        ctx->who6_8.has_98 = false;
        out_own[0] = '\0';
        return true;
    }

    /* Pair 0xB0 (session announce / caller) with following 0x91 (channel seize / callee) */
    if (des == 0xB0) {
        ctx->who6_8.has_b0 = true;
        ctx->who6_8.b0_addr12 = addr12;
        ctx->who6_8.b0_arg = arg;
        ctx->who6_8.b0_ts_ms = now;
        out_own[0] = '\0';
        return true;
    }
    if (des == 0x91 && ctx->who6_8.has_b0 && (now - ctx->who6_8.b0_ts_ms) <= 2000LL) {
        snprintf(out_own, out_cap, "*8*1#%u*%u##",
                 (unsigned)ctx->who6_8.b0_addr12, (unsigned)addr12);
        ctx->who6_8.has_b0 = false;
        return true;
    }
    return false;
}

bool scs_to_own_ctx(scs_tx_ctx_t *ctx, const scs_frame_t *in, char *out_own, size_t out_cap) {
    if (who3_f521_try_handle(ctx, in, out_own, out_cap)) {
        return true;
    }
    if (who18_f521_try_handle(ctx, in, out_own, out_cap)) {
        return true;
    }
    if (who22_rds_try_handle(ctx, in, out_own, out_cap)) {
        return true;
    }
    if (who16_rds_try_handle(ctx, in, out_own, out_cap)) {
        return true;
    }
    if (who6_8_try_handle(ctx, in, out_own, out_cap)) {
        return true;
    }
    if (ctx && in && in->len == SCS_EXT_LEN &&
        (in->bytes[1] == 0xD1 || in->bytes[1] == 0xD2) &&
        (in->bytes[3] & 0x0F) == 0x02 &&
        (in->bytes[4] == 0x34 || in->bytes[4] == 0x32) &&
        in->bytes[5] == 0x50 && in->bytes[6] >= 0x15 && in->bytes[6] <= 0x1C &&
        who18_has_seen32_gt16(ctx, in->bytes[2], in->bytes[3], in->bytes[6])) {
        /* Suppress truncated 16-bit counter fallback once 32-bit > 65535 has been observed */
        out_own[0] = '\0';
        return true;
    }
    if (!scs_to_own(in, out_own, out_cap)) {
        return false;
    }
    scs_pending_req_t *m = ctx_find_match(ctx, in);
    if (!m) {
        return true;
    }
    if (m->who == 0 && strncmp(out_own, "*#1*", 4) == 0) {
        char w0[16];
        if (in->len == SCS_EXT_LEN && (in->bytes[1] == 0xEC || in->bytes[1] == 0xE4)) {
            tr_format_scs_addr(in->bytes[6], w0, sizeof(w0));
            snprintf(out_own, out_cap, "*#0*%s#4#%02u##", w0, (unsigned)in->bytes[2]);
        } else {
            tr_format_scs_addr(in->bytes[2], w0, sizeof(w0));
            snprintf(out_own, out_cap, "*#0*%s##", w0);
        }
    } else if (m->who == 2 && strncmp(out_own, "*#1*", 4) == 0) {
        char tail[256];
        snprintf(tail, sizeof(tail), "%s", out_own + 4);
        snprintf(out_own, out_cap, "*#2*%s", tail);
    } else if (m->who == 1 && m->type == OWN_TYPE_CMD &&
               in->bytes[4] == 0x42 && in->bytes[5] == 0x0D &&
               strncmp(out_own, "*#1*", 4) == 0) {
        const char *star = strchr(out_own + 4, '*');
        if (star) {
            size_t wlen = (size_t)(star - (out_own + 4));
            char wbuf[24];
            if (wlen < sizeof(wbuf)) {
                memcpy(wbuf, out_own + 4, wlen);
                wbuf[wlen] = '\0';
                snprintf(out_own, out_cap, "*1*%s*%s##", m->what, wbuf);
            }
        }
    } else if (m->who == 1 && in->bytes[5] == 0x07 && (m->dim == 8 || m->dim == 9)) {
        uint16_t hrs = (uint16_t)(((uint16_t)in->bytes[7] << 8) | in->bytes[8]);
        const char *hit = strstr(out_own, "*8*");
        if (!hit) hit = strstr(out_own, "*9*");
        if (hit) {
            size_t pfx_len = (size_t)(hit - out_own);
            char tmp[256];
            snprintf(tmp, sizeof(tmp), "%.*s*%d*%u##", (int)pfx_len, out_own, m->dim, (unsigned)hrs);
            snprintf(out_own, out_cap, "%s", tmp);
        }
    } else if (m->who == 2 && in->bytes[4] == 0x42 && in->bytes[5] == 0x09) {
        const char *star = strstr(out_own, "*10*");
        if (star && strncmp(out_own, "*#2*", 4) == 0) {
            size_t wlen = (size_t)(star - (out_own + 4));
            char wbuf[24];
            if (wlen < sizeof(wbuf)) {
                memcpy(wbuf, out_own + 4, wlen);
                wbuf[wlen] = '\0';
                if (m->type == OWN_TYPE_CMD) {
                    snprintf(out_own, out_cap, "*2*%s*%s##", m->what, wbuf);
                } else if (m->type == OWN_TYPE_DIM_WRITE && m->dim == 21) {
                    snprintf(out_own, out_cap, "*#2*%s*21*%u*%d%d%d*%d##",
                             wbuf, (unsigned)in->bytes[7],
                             (in->bytes[6] >> 2) & 1, (in->bytes[6] >> 1) & 1, in->bytes[6] & 1,
                             (in->bytes[6] >> 3) & 1);
                } else if (m->type == OWN_TYPE_DIM_WRITE && m->dim == 11 && m->has_dim_sub) {
                    snprintf(out_own, out_cap, "*#2*%s*11#%03d*%u*%d##",
                             wbuf, m->dim_sub, (unsigned)in->bytes[7], (in->bytes[6] >> 3) & 1);
                }
            }
        }
    } else if (m->who == 5 && in->len == SCS_STD_LEN && in->bytes[3] == 0x4C) {
        int w5 = (strncmp(m->what, "50#", 3) == 0) ? 50 : 36;
        snprintf(out_own, out_cap, "*5*%d*0##", w5);
    } else if (m->who == 14 && strncmp(out_own, "*#1*", 4) == 0) {
        char where[16];
        tr_format_scs_addr(in->bytes[2], where, sizeof(where));
        int locked = (in->bytes[8] != 0x00) ? 1 : 0;
        snprintf(out_own, out_cap, "*14*%d*%s##", locked, where);
    } else if (m->who == 16 && in->len == SCS_STD_LEN) {
        uint8_t des = in->bytes[1], loc = in->bytes[2], cmd = in->bytes[3], arg = in->bytes[4];
        uint8_t tp = (uint8_t)(des >> 4), des_lo = (uint8_t)(des & 0x0F), r = (uint8_t)(cmd & 0x0F);
        char w16[16];
        if (tp == 0x0B) snprintf(w16, sizeof(w16), "0");
        else if (tp == 0x0A && loc == 0x0F) snprintf(w16, sizeof(w16), "101");
        else if (tp == 0x0A) snprintf(w16, sizeof(w16), "#%u", (unsigned)loc);
        else if (loc == 0x0F) snprintf(w16, sizeof(w16), "11%u", (unsigned)r);
        else if (tp == 0x09 && r == 0x0F && loc >= 1 && loc <= 9) snprintf(w16, sizeof(w16), "11%u", (unsigned)loc);
        else snprintf(w16, sizeof(w16), "%u%u", (unsigned)r, (unsigned)loc);

        if (des_lo == 0x01) {
            snprintf(out_own, out_cap, "*16*%d*%s##", ((arg & 0xF0) == 0x10) ? 0 : 3, w16);
        } else if (des_lo == 0x04) {
            uint8_t hi = (uint8_t)((arg >> 4) & 0x0F);
            uint8_t sub = (uint8_t)(arg & 0x0F);
            if (hi == 0x0A || hi == 0x0B) {
                snprintf(out_own, out_cap, "*16*%d%02u*%s##",
                         (hi == 0x0A) ? 50 : 51, (unsigned)(sub + 1), w16);
            } else if ((hi == 0x0C || hi == 0x0D) && tp == 0x0B) {
                snprintf(out_own, out_cap, "*16*%d%02u*11%u##",
                         (hi == 0x0C) ? 60 : 61, (unsigned)sub, (unsigned)r);
            } else if (hi <= 7 && sub >= 1 && sub <= 15) {
                static const int b16[8] = {10, 11, 12, 13, 14, 14, 15, 16};
                snprintf(out_own, out_cap, "*16*%d%02u*%s##", b16[hi], (unsigned)sub, w16);
            }
        } else if (des_lo == 0x05) {
            snprintf(out_own, out_cap, "*#16*%s*%d##", w16, m->dim);
        }
    } else if (m->who == 18 && m->dim >= 511 && m->dim <= 513) {
        const char *needle = (in->bytes[6] == 0x1A) ? "*56*" : ((in->bytes[6] == 0x1B) ? "*57*" : "*58*");
        const char *hit = strstr(out_own, needle);
        if (hit) {
            size_t pfx_len = (size_t)(hit - out_own);
            char tmp[256];
            snprintf(tmp, sizeof(tmp), "%.*s*%d*%s", (int)pfx_len, out_own, m->dim, hit + 4);
            snprintf(out_own, out_cap, "%s", tmp);
        }
    } else if (own_is_config_who(m->who) && m->type == OWN_TYPE_CMD &&
               in->bytes[5] == 0x8C && in->bytes[7] == 0x01 && in->bytes[8] == 0x00) {
        char where[16];
        tr_format_scs_addr(in->bytes[2], where, sizeof(where));
        snprintf(out_own, out_cap, "*%d*5*%s##", m->who, where);
    } else if (m->who == 1000 && strncmp(out_own, "*#1001*", 7) == 0) {
        char tail[256];
        snprintf(tail, sizeof(tail), "%s", out_own + 7);
        snprintf(out_own, out_cap, "*#1000*%s", tail);
    }
    m->valid = false; /* Consume matched pending request so spontaneous events are not misattributed */
    return true;
}
