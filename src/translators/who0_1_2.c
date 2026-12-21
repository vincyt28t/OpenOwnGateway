#include "tr_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool who1_who2_cmd_arg(int who, int what, uint8_t *arg_out) {
    if (who == 1) {
        if (what == 0) { *arg_out = 0x01; return true; }
        if (what == 1) { *arg_out = 0x00; return true; }
        if (what >= 2 && what <= 10) {
            *arg_out = (uint8_t)(((what - 1) << 4) | 0x0D);
            return true;
        }
        if (what >= 11 && what <= 18) {
            static const uint8_t timer_arg[8] = {0x16, 0x26, 0x36, 0x46, 0x56, 0x66, 0x76, 0x86};
            *arg_out = timer_arg[what - 11];
            return true;
        }
        if (what >= 20 && what <= 29) {
            /* Blinking 0.5s..5s (bt_luci: sprintf "%1XB", what - 20) */
            *arg_out = (uint8_t)(((what - 20) << 4) | 0x0B);
            return true;
        }
        if (what == 30) { *arg_out = 0x03; return true; }
        if (what == 31) { *arg_out = 0x04; return true; }
        return false;
    }
    if (what == 0) { *arg_out = 0x0A; return true; } /* Stop */
    if (what == 1) { *arg_out = 0x08; return true; } /* Up */
    if (what == 2) { *arg_out = 0x09; return true; } /* Down */
    return false;
}

static bool parse_shutter_pri_bits(const char *s, uint8_t *out_nib, int type_val) {
    if (!s || strlen(s) != 3) {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        if (s[i] != '0' && s[i] != '1') {
            return false;
        }
    }
    if (type_val != 0 && type_val != 1) {
        return false;
    }
    int bits = ((s[0] - '0') << 2) | ((s[1] - '0') << 1) | (s[2] - '0');
    *out_nib = (uint8_t)(bits | (type_val << 3));
    return true;
}

static bool parse_shutter_pri_int(int dim_sub, int type_val, uint8_t *out_nib) {
    int p1 = (dim_sub / 100) % 10;
    int p2 = (dim_sub / 10) % 10;
    int p3 = dim_sub % 10;
    if (dim_sub < 0 || dim_sub > 111 || (p1 > 1 || p2 > 1 || p3 > 1) ||
        (type_val != 0 && type_val != 1)) {
        return false;
    }
    *out_nib = (uint8_t)((p1 << 2) | (p2 << 1) | p3 | (type_val << 3));
    return true;
}

static void who1_who2_emit_ext(own_to_scs_result_t *out, bool is_gen, bool is_area, bool is_group,
                               bool has_bus, uint8_t addr, uint8_t bus,
                               uint8_t loc1, uint8_t loc2, uint8_t loc3, uint8_t cmd, uint8_t arg) {
    uint8_t d1 = is_gen ? 0xD2 : ((is_area || is_group) ? 0xD5 : 0xD1);
    uint8_t d2 = is_gen ? 0x00 : ((is_group && has_bus) ? (uint8_t)((bus << 4) | (addr & 0x0F)) : addr);
    uint8_t d3 = is_group ? (has_bus ? 0x31 : 0x00) : (has_bus ? (uint8_t)((bus << 4) | 0x01) : 0x01);
    scs_build_ext(&out->frames[out->frame_count++], d1, d2, d3, loc1, loc2, loc3, cmd, arg);
}

static bool who1_who2_parse_where(const char *where, uint8_t *addr_out, bool *is_group,
                                  bool *is_area, bool *is_gen, uint8_t *bus_out, bool *has_bus) {
    return tr_parse_where_with_bus(where, addr_out, is_group, is_area, is_gen, bus_out, has_bus);
}

bool translate_who1_who2(const own_frame_t *in, own_to_scs_result_t *out) {
    uint8_t addr = 0, bus = 0;
    bool is_group = false, is_area = false, is_gen = false, has_bus = false;
    if (!who1_who2_parse_where(in->where, &addr, &is_group, &is_area, &is_gen, &bus, &has_bus)) {
        return false;
    }

    uint8_t des = is_gen ? 0xB1 : (is_area ? 0xB3 : (is_group ? 0xB5 : addr));
    uint8_t loc = (is_area || is_group) ? addr : 0x00;

    if (in->type == OWN_TYPE_STATUS_REQ) {
        if (has_bus) {
            scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00, des, loc, 0x15, 0x00);
        } else {
            scs_build_std(&out->frames[out->frame_count++], des, loc, 0x15, 0x00);
        }
        return true;
    }
    if (in->type == OWN_TYPE_DIM_REQ) {
        if (in->who == 1) {
            if (in->dim == 3) {
                /* MH202/F461: *#1*0*3## -> standard frame B1 00 1B 00 */
                if (has_bus) {
                    scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00,
                                  des, loc, 0x1B, 0x00);
                } else {
                    scs_build_std(&out->frames[out->frame_count++], des, loc, 0x1B, 0x00);
                }
                return true;
            }
            if (in->dim == 1 || in->dim == 2 || in->dim == 4) {
                uint8_t b4 = (in->dim == 2) ? 0x06 : 0x0D;
                uint8_t b5 = (in->dim == 1) ? 0x0D : 0x00;
                who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                                   0x43, b4, b5, 0x00, 0x00);
                return true;
            }
            if (in->dim == 5 || in->dim == 6 || in->dim == 7) {
                /* F461 bt_luci openwebnet_misura_illuminotecnica: DIM 5->0x15, 6->0x10, 7->0x16 */
                uint8_t sub = (in->dim == 5) ? 0x15 : ((in->dim == 6) ? 0x10 : 0x16);
                who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                                   0x43, sub, 0x00, 0x00, 0x00);
                return true;
            }
            if (in->dim == 8 || in->dim == 9) {
                uint8_t sub = (in->dim == 8) ? 0x17 : 0x07;
                who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                                   0x43, sub, 0x00, 0x00, 0x00);
                return true;
            }
            if (in->dim == 12) {
                who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                                   0x43, 0x0C, 0x00, 0x00, 0x00);
                return true;
            }
            if (in->dim == 14) {
                /* F461 bt_luci openwebnet_misura_color_temperature: 30B000000 */
                who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                                   0x43, 0x0B, 0x00, 0x00, 0x00);
                return true;
            }
            return false;
        }
        if (in->who == 2 && (in->dim == 10 || in->dim == 20)) {
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x43, 0x09, 0x00, 0x00, (uint8_t)((in->dim == 20) ? 0x01 : 0x00));
            return true;
        }
        return false;
    }
    if (in->type == OWN_TYPE_DIM_WRITE) {
        if (in->who == 1 && (in->dim == 1 || in->dim == 4) &&
            (in->val_count == 1 || in->val_count == 2)) {
            int lvl = 0, spd = 0;
            if (!tr_parse_int_range(in->values[0], 100, 200, &lvl)) return false;
            if (in->val_count == 2 && !tr_parse_int_range(in->values[1], 0, 255, &spd)) return false;
            uint8_t loc3 = (in->dim == 1) ? 0x0D : 0x00;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x0D, loc3, (uint8_t)(lvl - 100), (uint8_t)spd);
            return true;
        }
        if (in->who == 1 && in->dim == 13 && in->val_count == 4) {
            /* MH202: *#1*W*#13*<op>*<lvl>*<spd>*<ramp>## */
            int op = 0, lvl = 0, spd = 0, ramp = 0;
            if (!tr_parse_int_range(in->values[0], 0, 15, &op) ||
                !tr_parse_int_range(in->values[1], 100, 200, &lvl) ||
                !tr_parse_int_range(in->values[2], 0, 255, &spd) ||
                !tr_parse_int_range(in->values[3], 0, 15, &ramp)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x0D, (uint8_t)((ramp << 4) | op), (uint8_t)(lvl - 100), (uint8_t)spd);
            return true;
        }
        if (in->who == 1 && in->dim == 2 && in->val_count == 3) {
            int v0 = 0, v1 = 0, v2 = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &v0) ||
                !tr_parse_int_range(in->values[1], 0, 59, &v1) ||
                !tr_parse_int_range(in->values[2], 0, 59, &v2)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x06, (uint8_t)v0, (uint8_t)v1, (uint8_t)v2);
            return true;
        }
        if (in->who == 1 && (in->dim == 5 || in->dim == 6 || in->dim == 8) && in->val_count == 1) {
            /* F461 bt_luci openwebnet_scrittura_illuminotecnica: 215/210/217 %06X */
            uint32_t v = 0;
            char *endp = NULL;
            unsigned long long uv = strtoull(in->values[0], &endp, 10);
            if (!endp || *endp != '\0' || uv > 0xFFFFFFULL) return false;
            v = (uint32_t)uv;
            uint8_t sub = (in->dim == 5) ? 0x15 : ((in->dim == 6) ? 0x10 : 0x17);
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, sub, (uint8_t)((v >> 16) & 0xFF),
                               (uint8_t)((v >> 8) & 0xFF), (uint8_t)(v & 0xFF));
            return true;
        }
        if (in->who == 1 && in->dim == 7 && in->val_count == 3) {
            int v0 = 0, v1 = 0, v2 = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &v0) ||
                !tr_parse_int_range(in->values[1], 0, 255, &v1) ||
                !tr_parse_int_range(in->values[2], 0, 255, &v2)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x16, (uint8_t)v0, (uint8_t)v1, (uint8_t)v2);
            return true;
        }
        if (in->who == 1 && in->dim == 9 && in->val_count == 1) {
            int hrs = 0;
            if (!tr_parse_int_range(in->values[0], 1, 65535, &hrs)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x07, 0x00, (uint8_t)((hrs >> 8) & 0xFF), (uint8_t)(hrs & 0xFF));
            return true;
        }
        if (in->who == 1 && in->dim == 12 && in->val_count == 3) {
            int hue = 0, sat = 0, val = 0;
            if (!tr_parse_int_range(in->values[0], 0, 359, &hue) ||
                !tr_parse_int_range(in->values[1], 0, 100, &sat) ||
                !tr_parse_int_range(in->values[2], 0, 100, &val)) return false;
            uint8_t b5 = (uint8_t)((hue > 255) ? (hue - 256) : hue);
            uint8_t b6 = (uint8_t)((hue > 255) ? (sat + 0x80) : sat);
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x0C, b5, b6, (uint8_t)val);
            return true;
        }
        if (in->who == 1 && in->dim == 14 && in->val_count == 1) {
            /* F461 bt_luci openwebnet_normale_comando_illuminazione_color_temperature: 20B%04X00 */
            int tc = 0;
            if (!tr_parse_int_range(in->values[0], 0, 65535, &tc)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x0B, (uint8_t)((tc >> 8) & 0xFF), (uint8_t)(tc & 0xFF), 0x00);
            return true;
        }
        if (in->who == 2 && in->dim == 11 && in->has_dim_sub &&
            in->val_count >= 1 && in->val_count <= 2) {
            int pos = 0, tp = 1;
            uint8_t pri = 0x09;
            if (!tr_parse_int_range(in->values[0], 0, 100, &pos)) return false;
            if (in->val_count == 2 && !tr_parse_int_range(in->values[1], 0, 1, &tp)) return false;
            if (!parse_shutter_pri_int(in->dim_sub, tp, &pri)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x09, (uint8_t)(0x30 | pri), (uint8_t)pos, 0x00);
            return true;
        }
        if (in->who == 2 && in->dim == 21 && in->val_count >= 1 && in->val_count <= 2) {
            int slat = 0, tp = 1;
            uint8_t pri = 0x09;
            if (!tr_parse_int_range(in->values[0], 0, 100, &slat)) return false;
            if (in->val_count == 2 && !tr_parse_int_range(in->values[1], 0, 1, &tp)) return false;
            if (in->has_dim_sub && !parse_shutter_pri_int(in->dim_sub, tp, &pri)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x09, (uint8_t)(0x30 | pri), (uint8_t)slat, 0x01);
            return true;
        }
        if (in->who == 2 && in->dim == 12 && in->val_count >= 1 && in->val_count <= 2) {
            int n_val = 0, tp = 1;
            uint8_t pri = 0x09;
            if (!tr_parse_int_range(in->values[0], 1, 10, &n_val)) return false;
            if (in->val_count == 2 && !tr_parse_int_range(in->values[1], 0, 1, &tp)) return false;
            if (in->has_dim_sub && !parse_shutter_pri_int(in->dim_sub, tp, &pri)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x09, (uint8_t)(0x30 | pri), (uint8_t)(0x6E + n_val), 0x00);
            return true;
        }
        if (in->who == 2 && in->dim == 13 && in->val_count <= 1) {
            int tp = 1;
            uint8_t pri = 0x09;
            if (in->val_count == 1 && !tr_parse_int_range(in->values[0], 0, 1, &tp)) return false;
            if (in->has_dim_sub && !parse_shutter_pri_int(in->dim_sub, tp, &pri)) return false;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x09, (uint8_t)(0xF0 | pri), 0x00, 0x00);
            return true;
        }
        if (in->who == 2 && in->dim == 11 && !in->has_dim_sub &&
            !is_gen && !is_area && !is_group &&
            in->val_count >= 1 && in->val_count <= 3) {
            int pos = 0, slat = 0, mode = 0;
            if (!tr_parse_int_range(in->values[0], 0, 100, &pos)) return false;
            if (in->val_count >= 2 && !tr_parse_int_range(in->values[1], 0, 100, &slat)) return false;
            if (in->val_count >= 3 && !tr_parse_int_range(in->values[2], 0, 255, &mode)) return false;
            who1_who2_emit_ext(out, false, false, false, has_bus, addr, bus,
                               0x42, 0x09, (uint8_t)pos, (uint8_t)slat, (uint8_t)mode);
            return true;
        }
        return false;
    }
    if (in->type != OWN_TYPE_CMD) {
        return false;
    }

    const char *what_str = in->what;
    if (strncmp(what_str, "1000#", 5) == 0) {
        what_str += 5;
    }
    if (in->who == 1 && strchr(what_str, '#') != NULL) {
        int base_w = 0, p1 = 0, p2 = 0;
        if (in->who == 1 && tr_parse_two_ints(what_str, '#', 0, 50, 0, 255, &base_w, &p1)) {
            if (base_w == 33 && (p1 == 0 || p1 == 1) && !is_gen && !is_area && !is_group) {
                /* MH202/F461: 0 -> 0xFF, 1 -> 0x00 */
                who1_who2_emit_ext(out, false, false, false, has_bus, addr, bus,
                                   0x42, 0x14, 0x00, 0x00, (uint8_t)(p1 ? 0x00 : 0xFF));
                return true;
            }
            if (base_w == 50) {
                if (p1 < 1 || p1 > 15) return false;
                uint8_t arg = (uint8_t)((p1 << 4) | 0x06);
                if (has_bus) {
                    scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00, des, loc, 0x12, arg);
                } else {
                    scs_build_std(&out->frames[out->frame_count++], des, loc, 0x12, arg);
                }
                return true;
            }
            if (base_w == 0 || base_w == 1) {
                uint8_t op = (base_w == 0) ? 0x01 : 0x00;
                who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                                   0x42, 0x0D, op, 0x00, (uint8_t)p1);
                return true;
            }
            return false;
        }
        if (sscanf(what_str, "%d#%d#%d", &base_w, &p1, &p2) == 3) {
            /* 30#<steps>#<speed> or 31#<steps>#<speed> */
            char chk[40];
            snprintf(chk, sizeof(chk), "%d#%d#%d", base_w, p1, p2);
            if (strcmp(chk, what_str) != 0 || (base_w != 30 && base_w != 31) ||
                p1 < 1 || p1 > 100 || p2 < 0 || p2 > 255) {
                return false;
            }
            uint8_t op = (base_w == 30) ? 0x03 : 0x04;
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x0D, op, (uint8_t)p1, (uint8_t)p2);
            return true;
        }
        return false;
    }
    if (in->who == 2 && strchr(what_str, '#') != NULL) {
        char copy[48];
        if (strlen(what_str) >= sizeof(copy)) return false;
        memcpy(copy, what_str, strlen(what_str) + 1);
        char *parts[4] = {0};
        size_t np = 0;
        char *cur = copy;
        while (np < 4) {
            parts[np++] = cur;
            char *h = strchr(cur, '#');
            if (!h) break;
            *h = '\0';
            cur = h + 1;
        }
        int base_w = 0;
        if (!tr_parse_int_range(parts[0], 10, 15, &base_w)) return false;
        if (base_w == 10 || base_w == 13 || base_w == 14) {
            if (np > 3) return false;
            int tp = 1;
            uint8_t pri = 0x09;
            if (np >= 2) {
                if (np == 3 && !tr_parse_int_range(parts[2], 0, 1, &tp)) return false;
                if (!parse_shutter_pri_bits(parts[1], &pri, tp)) return false;
            }
            uint8_t op = (base_w == 10) ? 0x00 : ((base_w == 13) ? 0x50 : 0x40);
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x09, (uint8_t)(op | pri), 0x00, 0x00);
            return true;
        }
        if (base_w == 15) {
            if (np < 2 || np > 4) return false;
            int n_val = 0, tp = 1;
            if (!tr_parse_int_range(parts[1], 1, 10, &n_val)) return false;
            uint8_t pri = 0x09;
            if (np >= 3) {
                if (np == 4 && !tr_parse_int_range(parts[3], 0, 1, &tp)) return false;
                if (!parse_shutter_pri_bits(parts[2], &pri, tp)) return false;
            }
            who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                               0x42, 0x09, (uint8_t)(0x30 | pri), (uint8_t)(0x64 + n_val), 0x00);
            return true;
        }
        if (base_w != 11 && base_w != 12) return false;
        if (np < 2 || np > 4) return false;
        int step = 100, tp = 1;
        if (parts[1][0] != '\0' && !tr_parse_int_range(parts[1], 0, 100, &step)) return false;
        uint8_t pri = 0x09;
        if (np >= 3) {
            if (np == 4 && !tr_parse_int_range(parts[3], 0, 1, &tp)) return false;
            if (!parse_shutter_pri_bits(parts[2], &pri, tp)) return false;
        }
        uint8_t op_hi = (base_w == 11) ? 0x10 : 0x20;
        who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                           0x42, 0x09, (uint8_t)(op_hi | pri), (uint8_t)step, 0x00);
        return true;
    }

    int what = 0;
    if (!tr_parse_int_range(what_str, 0, 255, &what)) {
        return false;
    }
    if (in->who == 2 && (what == 10 || what == 11 || what == 12 || what == 13 || what == 14)) {
        uint8_t op = (what == 10) ? 0x09 : ((what == 11) ? 0x19 : ((what == 12) ? 0x29 : ((what == 13) ? 0x59 : 0x49)));
        uint8_t step = (what == 11 || what == 12) ? 0x64 : 0x00;
        who1_who2_emit_ext(out, is_gen, is_area, is_group, has_bus, addr, bus,
                           0x42, 0x09, op, step, 0x00);
        return true;
    }
    if (in->who == 1 && (what == 34 || what == 39)) {
        uint8_t a34 = (what == 34) ? 0x00 : 0x01;
        if (has_bus) {
            scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00, des, loc, 0x1D, a34);
        } else {
            scs_build_std(&out->frames[out->frame_count++], des, loc, 0x1D, a34);
        }
        return true;
    }
    uint8_t arg = 0;
    if (!who1_who2_cmd_arg(in->who, what, &arg)) {
        return false;
    }

    if (has_bus) {
        scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00, des, loc, 0x12, arg);
    } else {
        scs_build_std(&out->frames[out->frame_count++], des, loc, 0x12, arg);
    }
    return true;
}

/* WHO=14 Actuator Lock/Unlock (verified from F461 bt_luci: 2140000FF / 214000000) */
bool translate_who14(const own_frame_t *in, own_to_scs_result_t *out) {
    char base_where[64];
    uint8_t bus = 0;
    bool has_bus = false;
    const char *bus_tag = strstr(in->where, "#4#");
    if (bus_tag) {
        size_t blen = (size_t)(bus_tag - in->where);
        int bus_i = 0;
        if (blen == 0 || blen >= sizeof(base_where) ||
            !tr_parse_int_range(bus_tag + 3, 1, 15, &bus_i)) {
            return false;
        }
        memcpy(base_where, in->where, blen);
        base_where[blen] = '\0';
        bus = (uint8_t)bus_i;
        has_bus = true;
    } else {
        snprintf(base_where, sizeof(base_where), "%s", in->where);
    }

    uint8_t addr = 0;
    bool is_grp = false, is_area = false, is_gen = false;
    if (!tr_parse_scs_addr(base_where, &addr, &is_grp, &is_area, &is_gen) ||
        is_grp || is_area || is_gen) {
        return false;
    }
    if (in->type == OWN_TYPE_STATUS_REQ) {
        if (has_bus) return false;
        scs_build_ext(&out->frames[out->frame_count++], 0xD1, addr, 0x01, 0x43, 0x14, 0x00, 0x00, 0x00);
        return true;
    }
    if (in->type == OWN_TYPE_CMD) {
        int what = 0;
        if (!tr_parse_int_range(in->what, 0, 1, &what)) {
            return false;
        }
        uint8_t cmd = (uint8_t)(what ? 0x10 : 0x11);
        if (has_bus) {
            scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00,
                          addr, 0x00, cmd, 0x00);
        } else {
            scs_build_std(&out->frames[out->frame_count++], addr, 0x00, cmd, 0x00);
        }
        return true;
    }
    return false;
}
