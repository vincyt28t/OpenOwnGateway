#include "tr_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parse_u32_decimal(const char *s, uint32_t *out_val) {
    if (!s || *s == '\0') return false;
    for (const char *p = s; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
    }
    char *endp = NULL;
    unsigned long long v = strtoull(s, &endp, 10);
    if (!endp || *endp != '\0' || v > 0xFFFFFFFFULL) return false;
    *out_val = (uint32_t)v;
    return true;
}

static bool parse_10xx_where(const own_frame_t *in, uint8_t *addr_out, int *zone_out, bool *is_central) {
    *addr_out = 0;
    *zone_out = 0;
    *is_central = false;
    if (strcmp(in->where, "#0") == 0) {
        *is_central = true;
        return true;
    }
    if ((strcmp(in->where, "0") == 0 || in->where[0] == '\0') && in->who == 1013) {
        *addr_out = 0;
        return true;
    }
    if (strncmp(in->where, "0#4#", 4) == 0 && in->where[4] != '\0') {
        int bus = 0;
        if (tr_parse_int_range(in->where + 4, 0, 15, &bus)) {
            *addr_out = 0;
            return true;
        }
        return false;
    }
    if (in->where[0] == '#') {
        int z = 0;
        if (tr_parse_int_range(in->where + 1, 1, 255, &z)) {
            *addr_out = (uint8_t)z;
            *zone_out = z;
            return true;
        }
        return false;
    }
    if (in->who == 1004) {
        const char *hash = strchr(in->where, '#');
        if (hash && hash != in->where && strncmp(in->where, "0#4#", 4) != 0) {
            int zv = 0, bv = 0;
            if (tr_parse_two_ints(in->where, '#', 0, 99, 0, 15, &zv, &bv)) {
                *addr_out = (uint8_t)(0x80 | zv);
                *zone_out = zv;
                return true;
            }
            return false;
        }
        int zv = 0;
        if (tr_parse_int_range(in->where, 0, 99, &zv)) {
            *addr_out = (uint8_t)zv;
            *zone_out = zv;
            return true;
        }
    }
    uint8_t addr = 0;
    bool is_grp = false, is_area = false, is_gen = false;
    if (tr_parse_scs_addr(in->where, &addr, &is_grp, &is_area, &is_gen)) {
        *addr_out = addr;
        int zv = 0;
        if (tr_parse_int_range(in->where, 1, 99, &zv)) {
            *zone_out = zv;
        }
        return true;
    }
    int where_val = 0;
    if (tr_parse_int_range(in->where, 0, 255, &where_val)) {
        *addr_out = (uint8_t)where_val;
        *zone_out = where_val;
        return true;
    }
    return false;
}

static bool who1013_local_reply(own_to_scs_result_t *out, const char *payload) {
    out->handled_locally = true;
    snprintf(out->local_event, sizeof(out->local_event), "%s", payload);
    snprintf(out->local_reply, sizeof(out->local_reply), "%s*#*1##", payload);
    return true;
}

bool translate_who_10xx(const own_frame_t *in, own_to_scs_result_t *out) {
    if (in->who == 1013 && (in->where[0] == '\0' || strcmp(in->where, "0") == 0 || strcmp(in->where, "#0") == 0) &&
        in->type == OWN_TYPE_DIM_REQ) {
        if (in->dim == 1)  return who1013_local_reply(out, "*#1013**1*134*15*5*0##");
        if (in->dim == 2)  return who1013_local_reply(out, "*#1013**2*2*0*11##");
        if (in->dim == 3)  return who1013_local_reply(out, "*#1013**3*2*0*11##");
        if (in->dim == 4)  return who1013_local_reply(out, "*#1013**4*0*0*0*0*0*0##");
        if (in->dim == 5)  return who1013_local_reply(out, "*#1013**5*0*0*0*0*0*0##");
        if (in->dim == 6)  return who1013_local_reply(out, "*#1013**6*134##");
        if (in->dim == 7)  return who1013_local_reply(out, "*#1013**7*111111101111111111111111##");
        if (in->dim == 11) return who1013_local_reply(out, "*#1013**11*0000##");
        if (in->dim == 30) return who1013_local_reply(out, "*#1013**30*0*0*0##");
        if (in->dim == 31) return who1013_local_reply(out, "*#1013**31*0*0*1##");
        if (in->dim == 0)  return who1013_local_reply(out, "*#1013**1*134*15*5*0##*#1013**2*2*0*11##");
        out->handled_locally = false;
    }

    uint8_t addr = 0;
    int zone = 0;
    bool is_central = false;
    if (!parse_10xx_where(in, &addr, &zone, &is_central)) {
        return false;
    }

    int sys = own_who_to_scs_sys(in->who);
    uint8_t scs_sys = (sys > 0) ? (uint8_t)sys : 0x0F;
    if (in->who == 1004 && in->where[0] != '#' && strchr(in->where, '#') != NULL &&
        strncmp(in->where, "0#4#", 4) != 0) {
        int zv = 0, bv = 0;
        if (tr_parse_two_ints(in->where, '#', 0, 99, 0, 15, &zv, &bv)) {
            scs_sys = (uint8_t)((bv << 4) | 0x03);
        }
    }
    bool is_bcast = (strcmp(in->where, "0") == 0 || (in->who == 1013 && in->where[0] == '\0'));
    uint8_t des1 = (is_bcast || in->who == 1013) ? 0xD2 : 0xD1;
    uint8_t hi = (in->who == 1013) ? 0x00 : ((is_bcast || in->who == 1004) ? 0x30 : 0x40);
    uint8_t w_l1 = (uint8_t)(hi | 0x02);
    uint8_t r_l1 = (uint8_t)(hi | 0x03);
    uint8_t f_l1 = (uint8_t)(hi | 0x0F);
    uint8_t p_l1 = (uint8_t)(hi | 0x08);

    /* WHO=1004 Thermoregulation Diagnostics (OPN_OpenScsDiagTermoTr) */
    if (in->who == 1004 && in->type == OWN_TYPE_DIM_REQ) {
        if (in->dim == 7 && is_central) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x43, 0x86, 0x00, 0x00, 0x00);
            return true;
        }
        if (in->dim == 11 && is_central) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x43, 0x89, 0x00, 0x00, 0x00);
            return true;
        }
        if (in->dim == 20) {
            if (!is_central) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x43, 0x8F, 0x00, 0xFF, 0x00);
            return true;
        }
        if (in->dim == 21) {
            if (is_central) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x43, 0x8F, 0x00, 0x00, 0x00);
                return true;
            }
            if (zone >= 1 && zone <= 99) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x43, 0x8F, 0x00, (uint8_t)zone, 0x00);
                return true;
            }
            return false;
        }
        if (in->dim == 22) {
            if (is_central) {
                out->handled_locally = true;
                snprintf(out->local_reply, sizeof(out->local_reply),
                         "*#1004*#0*22*0000000000000000##*#*1##");
                return true;
            }
            if (zone >= 1 && zone <= 99) {
                out->handled_locally = true;
                snprintf(out->local_reply, sizeof(out->local_reply),
                         "*#1004*#%d*22*0000000000000000##*#*1##", zone);
                return true;
            }
            return false;
        }
        if (in->dim == 23) {
            if (!is_central) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x43, 0x8F, 0x00, 0x64, 0x00);
            return true;
        }
    }

    if (in->type == OWN_TYPE_DIM_REQ) {
        if (in->dim == 0) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C, 0x00, 0x01, 0x00);
            return true;
        }
        /* OPN_OpenScsDiagGenTr: DIM 1..8 -> 0x80..0x87, DIM 9 (MH202 o2s_events) -> 0x88, DIM 10 -> 0x8E, DIM 11 -> 0x89, DIM 12 -> 0x8A */
        if (in->dim >= 1 && in->dim <= 8) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1,
                          (uint8_t)(0x80 + (in->dim - 1)), 0x00, 0x00, 0x00);
            return true;
        }
        if (in->dim == 9) {
            uint8_t c = in->has_dim_sub ? (uint8_t)in->dim_sub : 0x00;
            uint8_t a = in->has_dim_sub2 ? (uint8_t)in->dim_sub2 : 0x00;
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x88, 0x10, c, a);
            return true;
        }
        if (in->dim == 10) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x8E, 0x00, 0x00, 0x00);
            return true;
        }
        if (in->dim == 11) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x89, 0x00, 0x00, 0x00);
            return true;
        }
        if (in->dim == 12) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x8A, 0x00, 0x00, 0x00);
            return true;
        }
        /* OPN_OpenScsDiagIdTr: DIM 13, 13#0, 13#1 */
        if (in->dim == 13 && !in->has_dim_sub && !in->has_dim_sub2) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD0, 0x00, scs_sys, 0xF3, 0x00, 0x00, 0x00, 0x00);
            return true;
        }
        if (in->dim == 13 && in->has_dim_sub && !in->has_dim_sub2 &&
            (in->dim_sub == 0 || in->dim_sub == 1)) {
            uint8_t loc1 = (in->dim_sub == 0) ? 0xF8 : 0xF9;
            scs_build_ext(&out->frames[out->frame_count++], 0xD0, 0x00, scs_sys, loc1, 0x00, 0x00, 0x00, 0x00);
            return true;
        }
        /* OPN_OpenScsPptTr read: 40#1<SCE> */
        if (in->dim == 40 && in->has_dim_sub && !in->has_dim_sub2 &&
            in->dim_sub >= 101 && in->dim_sub <= 355) {
            int sce = in->dim_sub - 100;
            uint8_t des3 = (in->who == 1027) ? 0x19 : 0x09;
            uint8_t loc2 = (uint8_t)((scs_sys << 4) | 0x01);
            scs_build_ext(&out->frames[out->frame_count++], 0xD2, addr, des3, p_l1, loc2,
                          (uint8_t)sce, 0x01, 0x00);
            return true;
        }
        if (in->dim == 62) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0x04, 0xFF, 0xFF, 0x00);
            return true;
        }
        if (in->dim == 64) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0xFE, 0x00, 0x00, 0x00);
            return true;
        }
        /* OPN_OpenScsKeyObjTr (Key Objects) */
        if (in->dim == 30 && in->has_dim_sub && in->has_dim_sub2 &&
            (in->dim_sub == 0 || in->dim_sub == 1) && in->dim_sub2 <= 127) {
            /* F461 libdiag R30P2: #30#<0|1>#<n_ko> -> 8B <00|02> 00 <n_ko> */
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x8B,
                          (in->dim_sub == 1) ? 0x02 : 0x00, 0x00, (uint8_t)in->dim_sub2);
            return true;
        }
        if (in->dim == 30 && in->has_dim_sub && !in->has_dim_sub2 && in->dim_sub <= 127) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x8B,
                          (uint8_t)in->dim_sub, 0x02, 0x00);
            return true;
        }
        if ((in->dim == 32 || in->dim == 33) && in->has_dim_sub && !in->has_dim_sub2 && in->dim_sub <= 127) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x8D,
                          (in->dim == 33) ? 0x02 : 0x00, 0x00, (uint8_t)(in->dim_sub | 0x80));
            return true;
        }
        if ((in->dim == 35 || in->dim == 36) && in->has_dim_sub && in->has_dim_sub2 &&
            in->dim_sub <= 255 && in->dim_sub2 <= 255) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x8D,
                          (in->dim == 36) ? 0x02 : 0x00, (uint8_t)in->dim_sub, (uint8_t)in->dim_sub2);
            return true;
        }
        if ((in->dim == 37 || in->dim == 38) && in->has_dim_sub && !in->has_dim_sub2 && in->dim_sub <= 127) {
            uint8_t loc3 = (in->dim == 38) ? 0x06 : 0x04;
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x8D,
                          loc3, 0x00, (uint8_t)in->dim_sub);
            return true;
        }
        /* OPN_OpenScsPptTr writes: #40#1<SCE>*<VAL> */
        if (in->dim == 40 && in->has_dim_sub && !in->has_dim_sub2 &&
            in->dim_sub >= 101 && in->dim_sub <= 355 && in->val_count == 1) {
            int sce = in->dim_sub - 100;
            int val_p = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &val_p)) return false;
            uint8_t des3 = (in->who == 1027) ? 0x19 : 0x09;
            uint8_t loc2 = (uint8_t)((scs_sys << 4) | 0x01);
            scs_build_ext(&out->frames[out->frame_count++], 0xD2, addr, des3, p_l1, loc2,
                          (uint8_t)sce, 0x00, (uint8_t)val_p);
            return true;
        }
        return false;
    }

    if (in->type == OWN_TYPE_DIM_WRITE) {
        if ((in->dim == 4 || in->dim == 5) && in->val_count == 6) {
            uint8_t c[6];
            for (size_t i = 0; i < 6; ++i) {
                int v = 0;
                if (!tr_parse_int_range(in->values[i], 0, 15, &v)) return false;
                c[i] = (uint8_t)v;
            }
            uint8_t sub = (in->dim == 4) ? 0x83 : 0x84;
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, sub,
                          (uint8_t)((c[0] << 4) | c[1]),
                          (uint8_t)((c[2] << 4) | c[3]),
                          (uint8_t)((c[4] << 4) | c[5]));
            return true;
        }
        if (in->dim == 60 && (in->val_count == 1 || in->val_count == 3)) {
            int bus_i = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &bus_i)) return false;
            if (in->val_count == 1) {
                scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0x01,
                              (uint8_t)bus_i, 0x00, 0x00);
                return true;
            }
            int tgt_who = 0, tgt_addr = 0;
            uint8_t w_b = 0;
            bool ig = false, ia = false, igen = false;
            if (!tr_parse_int_range(in->values[1], 0, 255, &tgt_who)) return false;
            int tgt_sys = own_who_to_scs_sys(tgt_who);
            if (tgt_sys < 0) return false;
            if (tr_parse_scs_addr(in->values[2], &w_b, &ig, &ia, &igen)) {
                tgt_addr = w_b;
            } else if (!tr_parse_int_range(in->values[2], 0, 255, &tgt_addr)) {
                return false;
            }
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0x01,
                          (uint8_t)bus_i, (uint8_t)(tgt_sys << 4), (uint8_t)tgt_addr);
            return true;
        }
        if (in->dim == 61 && in->val_count == 1) {
            int grp = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &grp)) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0x02,
                          (uint8_t)grp, 0x00, 0x00);
            return true;
        }
        if (in->dim == 63 && in->val_count == 1) {
            int v = 0;
            if (!tr_parse_int_range(in->values[0], 0, 1, &v)) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0x05,
                          (uint8_t)v, 0x00, 0x00);
            return true;
        }
        if (in->dim == 90 && in->val_count == 2) {
            /* F461 libdiag W90P0 o2s_setChannelIdentification: 8C <cmd 0..127> 0D <ch 0..255> */
            int ch = 0, cmd_v = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &ch) ||
                !tr_parse_int_range(in->values[1], 0, 127, &cmd_v)) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C,
                          (uint8_t)cmd_v, 0x0D, (uint8_t)ch);
            return true;
        }
        /* OPN_OpenScsKeyObjTr writes: #30*SLOT*KEYO, #32#SLOT*SYS*ADDR, #35#INDEX#SLOT*VAL */
        if (in->dim == 30 && !in->has_dim_sub && in->val_count == 2) {
            int slot = 0, keyo = 0;
            if (!tr_parse_int_range(in->values[0], 0, 127, &slot) ||
                !tr_parse_int_range(in->values[1], 0, 65535, &keyo)) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8B,
                          (uint8_t)((keyo >> 8) & 0xFF), (uint8_t)(keyo & 0xFF), (uint8_t)slot);
            return true;
        }
        if (in->dim == 32 && in->has_dim_sub && !in->has_dim_sub2 &&
            in->dim_sub <= 127 && in->val_count == 2) {
            int tgt_who = 0, tgt_addr = 0;
            uint8_t tgt_bus = 0;
            uint8_t d32_l1 = 0x32;
            if (!tr_parse_int_range(in->values[0], 0, 255, &tgt_who)) return false;
            int tgt_sys = own_who_to_scs_sys(tgt_who);
            if (tgt_sys < 0) return false;
            const char *s = in->values[1];
            if (tgt_who == 1) {
                if (strcmp(s, "0") == 0) {
                    tgt_addr = 0;
                    d32_l1 = 0x32;
                } else if (s[0] == '#') {
                    int g = 0;
                    if (!tr_parse_int_range(s + 1, 0, 15, &g)) return false;
                    tgt_addr = g;
                    d32_l1 = 0x32;
                } else if (strcmp(s, "100") == 0) {
                    tgt_bus = 1;
                    tgt_addr = 0x0A;
                    d32_l1 = 0x42;
                } else {
                    const char *b4 = strstr(s, "#4#");
                    if (b4) {
                        char base[16];
                        size_t blen = (size_t)(b4 - s);
                        int b = 0;
                        uint8_t w_b = 0;
                        bool ig = false, ia = false, igen = false;
                        if (blen == 0 || blen >= sizeof(base)) return false;
                        memcpy(base, s, blen);
                        base[blen] = '\0';
                        if (!tr_parse_scs_addr(base, &w_b, &ig, &ia, &igen) ||
                            !tr_parse_int_range(b4 + 3, 1, 15, &b)) return false;
                        tgt_bus = (uint8_t)b;
                        tgt_addr = w_b;
                        d32_l1 = 0x42;
                    } else {
                        uint8_t w_b = 0;
                        bool ig = false, ia = false, igen = false;
                        if (!tr_parse_scs_addr(s, &w_b, &ig, &ia, &igen)) return false;
                        tgt_addr = w_b;
                        d32_l1 = 0x42;
                    }
                }
            } else if (tgt_who == 4) {
                int z = 0, b = 0;
                if (strcmp(s, "0") == 0 || strcmp(s, "#0") == 0) {
                    tgt_addr = 0;
                } else if (s[0] == '#') {
                    if (!tr_parse_int_range(s + 1, 0, 99, &z)) return false;
                    tgt_addr = 0;
                } else if (strchr(s, '#') != NULL) {
                    if (!tr_parse_two_ints(s, '#', 0, 99, 0, 15, &z, &b)) return false;
                    tgt_bus = (uint8_t)b;
                    tgt_addr = 0x80 | z;
                } else {
                    if (!tr_parse_int_range(s, 0, 99, &z)) return false;
                    tgt_addr = z;
                }
            } else if (tgt_who == 5) {
                int n = 0;
                if (s[0] == '#') {
                    if (!tr_parse_int_range(s + 1, 0, 15, &n)) return false;
                    tgt_addr = 0;
                } else {
                    if (!tr_parse_int_range(s, 0, 15, &n)) return false;
                    tgt_addr = 0xC1 + n;
                }
            } else if (tgt_who == 13) {
                int n = 0;
                if (!tr_parse_int_range(s, 0, 255, &n)) return false;
                tgt_addr = n;
                d32_l1 = 0x02;
            } else if (tgt_who == 18) {
                int n = 0, b = 0;
                if (strcmp(s, "0") == 0) {
                    tgt_addr = 0;
                } else if (s[0] == '7' && strchr(s, '#') != NULL) {
                    if (!tr_parse_two_ints(s + 1, '#', 0, 63, 0, 3, &n, &b)) return false;
                    int a = 0x1B0 + (b << 6) + n;
                    tgt_bus = (uint8_t)(a >> 8);
                    tgt_addr = a & 0xFF;
                } else if (s[0] == '9' && s[1] == '1' && s[2] != '\0') {
                    if (!tr_parse_int_range(s + 2, 1, 256, &n)) return false;
                    int a = 0x32F + n;
                    tgt_bus = (uint8_t)(a >> 8);
                    tgt_addr = a & 0xFF;
                } else if (s[0] == '1' && s[1] != '\0' && tr_parse_int_range(s + 1, 0, 127, &n)) {
                    tgt_addr = n;
                } else if (s[0] == '3' && s[1] != '\0' && tr_parse_int_range(s + 1, 0, 15, &n)) {
                    tgt_addr = 0x80 + n;
                } else if (s[0] == '4' && s[1] != '\0' && tr_parse_int_range(s + 1, 0, 15, &n)) {
                    tgt_addr = 0x90 + n;
                } else if (s[0] == '5' && s[1] != '\0' && tr_parse_int_range(s + 1, 0, 15, &n)) {
                    tgt_addr = 0xA0 + n;
                } else {
                    return false;
                }
            } else {
                uint8_t w_b = 0;
                bool ig = false, ia = false, igen = false;
                if (tr_parse_scs_addr(s, &w_b, &ig, &ia, &igen)) {
                    tgt_addr = w_b;
                } else if (!tr_parse_int_range(s, 0, 255, &tgt_addr)) {
                    return false;
                }
            }
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, d32_l1, 0x8D,
                          (uint8_t)((tgt_sys << 4) | tgt_bus), (uint8_t)tgt_addr, (uint8_t)(in->dim_sub | 0x80));
            return true;
        }
        if (in->dim == 35 && in->has_dim_sub && in->has_dim_sub2 &&
            in->dim_sub <= 255 && in->dim_sub2 <= 255 && in->val_count == 1) {
            int val_par = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &val_par)) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8D,
                          (uint8_t)val_par, (uint8_t)in->dim_sub, (uint8_t)in->dim_sub2);
            return true;
        }
        /* OPN_OpenScsDiagIdTr writes: #13*ID, #14*VAL */
        if ((in->dim == 13 || in->dim == 14) && !in->has_dim_sub && !in->has_dim_sub2 && in->val_count == 1) {
            uint32_t v = 0;
            if (!parse_u32_decimal(in->values[0], &v)) return false;
            uint8_t loc1 = (in->dim == 13) ? 0xF2 : 0xF5;
            scs_build_ext(&out->frames[out->frame_count++], 0xD0, 0x00, scs_sys, loc1,
                          (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v);
            return true;
        }
        /* OPN_OpenScsPptTr writes: #40#1<SCE>*<VAL> */
        if (in->dim == 40 && in->has_dim_sub && !in->has_dim_sub2 &&
            in->dim_sub >= 101 && in->dim_sub <= 355 && in->val_count == 1) {
            int sce = in->dim_sub - 100;
            int val_p = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &val_p)) return false;
            uint8_t des3 = (in->who == 1027) ? 0x19 : 0x09;
            uint8_t loc1 = (in->who == 1001 || in->who == 1027) ? 0x48 : ((in->who == 1013) ? 0x08 : 0x38);
            uint8_t loc2 = (uint8_t)((scs_sys << 4) | 0x01);
            scs_build_ext(&out->frames[out->frame_count++], 0xD2, addr, des3, loc1, loc2,
                          (uint8_t)sce, 0x00, (uint8_t)val_p);
            return true;
        }
        return false;
    }

    if (in->type == OWN_TYPE_CMD) {
        /* OPN_OpenScsDiagIdTr commands: 9#ID, 10#ID, 11#ID (32-bit ID) */
        const char *hash = strchr(in->what, '#');
        if (hash && hash != in->what && !strchr(hash + 1, '#')) {
            char cmd_buf[8];
            size_t clen = (size_t)(hash - in->what);
            if (clen < sizeof(cmd_buf)) {
                memcpy(cmd_buf, in->what, clen);
                cmd_buf[clen] = '\0';
                int cmd_n = 0;
                uint32_t id = 0;
                if (tr_parse_int_range(cmd_buf, 9, 11, &cmd_n) && parse_u32_decimal(hash + 1, &id)) {
                    uint8_t loc1 = (cmd_n == 9) ? 0xF6 : ((cmd_n == 10) ? 0xF7 : 0xFA);
                    scs_build_ext(&out->frames[out->frame_count++], 0xD0, 0x00, scs_sys, loc1,
                                  (uint8_t)(id >> 24), (uint8_t)(id >> 16), (uint8_t)(id >> 8), (uint8_t)id);
                    return true;
                }
            }
        }
        int a = 0, b = 0, c = 0;
        if (tr_parse_three_ints(in->what, '#', 102, 102, 0, 15, 0, 63, &a, &b, &c)) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C,
                          (uint8_t)((b << 4) | 0x02), 0x0F, (uint8_t)c);
            return true;
        }
        /* OPN_OpenScsKeyObjTr: 13#0..1#SLOT */
        if (tr_parse_three_ints(in->what, '#', 13, 13, 0, 1, 0, 127, &a, &b, &c)) {
            scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, r_l1, 0x8B,
                          (b == 0) ? 0x04 : 0x06, 0x00, (uint8_t)c);
            return true;
        }
        /* OPN_OpenScsPptTr: 19#1<SCE>#0/1 */
        if (tr_parse_three_ints(in->what, '#', 19, 19, 101, 355, 0, 1, &a, &b, &c)) {
            int sce = b - 100;
            uint8_t des3 = (in->who == 1027) ? 0x19 : 0x09;
            uint8_t loc2 = (uint8_t)((scs_sys << 4) | 0x01);
            scs_build_ext(&out->frames[out->frame_count++], 0xD2, addr, des3, p_l1, loc2,
                          (uint8_t)sce, 0x00, (c == 0) ? 0x67 : 0x68);
            return true;
        }
        if (tr_parse_two_ints(in->what, '#', 8, 101, 0, 65535, &a, &b)) {
            if (a == 8) {
                /* MH202 OPN_OpenScsDiagGenTr::o2s_getAddrByModel (N8P1) */
                scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x88,
                              0x10, (uint8_t)((b >> 8) & 0xFF), (uint8_t)(b & 0xFF));
                return true;
            }
            if (a == 14 && b <= 127) {
                scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8B,
                              0x00, 0x00, (uint8_t)(b | 0x80));
                return true;
            }
            if ((a == 15 || a == 16 || a == 17) && b >= 101 && b <= 355) {
                /* OPN_OpenScsPptTr: 15/16/17#1<SCE> -> B1 <SCE> 90/91/92 00 */
                int sce = b - 100;
                if (sce >= 1 && sce <= 255) {
                    uint8_t cmd_b = (a == 15) ? 0x90 : ((a == 16) ? 0x91 : 0x92);
                    scs_build_std(&out->frames[out->frame_count++], 0xB1, (uint8_t)sce, cmd_b, 0x00);
                    return true;
                }
            }
            if (a == 18 && b >= 101 && b <= 355) {
                /* OPN_OpenScsPptTr: 18#1<SCE> */
                int sce = b - 100;
                uint8_t des3 = (in->who == 1027) ? 0x19 : 0x09;
                uint8_t loc2 = (uint8_t)((scs_sys << 4) | 0x01);
                scs_build_ext(&out->frames[out->frame_count++], 0xD2, 0x00, des3, p_l1, loc2,
                              (uint8_t)sce, 0x00, 0x66);
                return true;
            }
            if (a == 60 && b <= 4) {
                scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0x01, (uint8_t)b, 0x00, 0x00);
                return true;
            }
            if (a == 61) {
                scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0x02, (uint8_t)b, 0x00, 0x00);
                return true;
            }
            if (a == 63 && b <= 4) {
                scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, f_l1, 0x05, (uint8_t)b, 0x00, 0x00);
                return true;
            }
            if ((a == 100 || a == 101) && b <= 15) {
                uint8_t sub = (a == 100) ? 0x00 : 0x01;
                scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C,
                              (uint8_t)((b << 4) | sub), 0x0F, 0x00);
                return true;
            }
            return false;
        }
        int what = 0;
        if (!tr_parse_int_range(in->what, 0, 1001, &what)) {
            return false;
        }
        switch (what) {
            case 1:    scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C, 0x00, 0x00, 0x00); return true;
            case 2:    scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C, 0x00, 0x00, 0xFF); return true;
            case 3:    scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C, 0x00, 0x00, 0xFA); return true;
            case 4:    scs_build_ext(&out->frames[out->frame_count++], des1, 0x00, scs_sys, 0x32, 0x8C, 0x00, 0x00, 0xAA); return true;
            case 5:    scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C, 0x00, 0x01, 0x00); return true;
            case 6:    scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C, 0x00, 0x01, 0xFF); return true;
            case 7:    scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C, 0x00, 0x00, 0xF0); return true;
            case 12:   scs_build_ext(&out->frames[out->frame_count++], 0xD0, 0x00, scs_sys, 0xFB, 0x00, 0x00, 0x00, 0x00); return true;
            case 80:   scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0x8C, 0x00, 0x0C, 0x00); return true;
            case 1000: scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0xB0, 0x00, 0x99, 0x00); return true;
            case 1001: scs_build_ext(&out->frames[out->frame_count++], des1, addr, scs_sys, w_l1, 0xB0, 0x00, 0x99, 0x0F); return true;
            default:   return false;
        }
    }

    return false;
}
