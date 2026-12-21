#include "tr_common.h"

#include <string.h>

bool translate_who3(const own_frame_t *in, own_to_scs_result_t *out) {
    /* MH202 bt_energia: *#3## or *#3*#N## (N=1..8) -> AA 00 16 14 */
    if (in->type == OWN_TYPE_STATUS_REQ) {
        if (in->where[0] == '\0') {
            scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x14);
            return true;
        }
        if (in->where[0] == '#') {
            int n = 0;
            if (!tr_parse_int_range(in->where + 1, 1, 8, &n)) return false;
            scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x14);
            return true;
        }
        int where_val = 0;
        if (!tr_parse_int_range(in->where, 0, 255, &where_val)) return false;
        scs_build_std(&out->frames[out->frame_count++], 0xB2, (uint8_t)where_val, 0x15, 0x00);
        return true;
    }

    /* MH202 bt_energia measures: *#3*10*<0..4>## */
    if (in->type == OWN_TYPE_DIM_REQ && strcmp(in->where, "10") == 0) {
        switch (in->dim) {
            case 1: scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x13); return true;
            case 2: scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x12); return true;
            case 3:
                scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x10);
                scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x11);
                return true;
            case 4:
                for (uint8_t r = 0x06; r <= 0x09; ++r) {
                    scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, r);
                }
                return true;
            case 0:
                scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x13);
                scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x12);
                scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x10);
                scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, 0x11);
                for (uint8_t r = 0x06; r <= 0x09; ++r) {
                    scs_build_std(&out->frames[out->frame_count++], 0xAA, 0x00, 0x16, r);
                }
                return true;
            default:
                return false;
        }
    }

    if (in->type != OWN_TYPE_CMD) {
        return false;
    }
    /* MH202 libplug_alarm_tr: WHAT=36#<5-digit PIN> (disarm) & WHAT=50#<5-digit PIN>#<8-bit zones> (arm) */
    if ((strncmp(in->what, "36#", 3) == 0 || strncmp(in->what, "50#", 3) == 0) &&
        (in->where[0] == '\0' || strcmp(in->where, "0") == 0)) {
        bool is_50 = (in->what[0] == '5');
        const char *pin = in->what + 3;
        for (int i = 0; i < 5; ++i) {
            if (pin[i] < '0' || pin[i] > '9') return false;
        }
        uint8_t d[5];
        for (int i = 0; i < 5; ++i) d[i] = (uint8_t)(pin[i] - '0');
        if (is_50) {
            if (pin[5] != '#') return false;
            const char *zstr = pin + 6;
            if (strlen(zstr) != 8) return false;
            uint8_t low = 0, high = 0;
            for (int i = 0; i < 4; ++i) {
                if (zstr[i] != '0' && zstr[i] != '1') return false;
                if (zstr[i] == '1') low |= (uint8_t)(1U << i);
            }
            for (int i = 0; i < 4; ++i) {
                if (zstr[4 + i] != '0' && zstr[4 + i] != '1') return false;
                if (zstr[4 + i] == '1') high |= (uint8_t)(1U << i);
            }
            scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x42, (uint8_t)((low << 4) | 0x02));
            scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x42, (uint8_t)((high << 4) | 0x0D));
        } else {
            if (pin[5] != '\0') return false;
        }
        scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x4A, (uint8_t)((d[0] << 4) | d[1]));
        scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x4B, (uint8_t)((d[2] << 4) | d[3]));
        scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x4C, (uint8_t)(0xA0 | d[4]));
        return true;
    }
    int what = 0;
    if (!tr_parse_int_range(in->what, 0, 3, &what)) {
        return false;
    }
    if (in->where[0] == '#') {
        int n = 0;
        if (!tr_parse_int_range(in->where + 1, 1, 8, &n)) {
            return false;
        }
        static const uint8_t b7_args[4] = {0x01, 0x04, 0x00, 0x0F};
        scs_build_std(&out->frames[out->frame_count++], 0xB7, (uint8_t)n, 0x13, b7_args[what]);
        return true;
    }
    int where_val = 0;
    if (!tr_parse_int_range(in->where, 0, 255, &where_val)) {
        return false;
    }
    static const uint8_t args[4] = {0x01, 0x00, 0x02, 0x03};
    scs_build_std(&out->frames[out->frame_count++], 0x9B, (uint8_t)where_val, 0x12, args[what]);
    return true;
}

static bool who4_is_valid_date(int d, int m, int y) {
    if (m < 1 || m > 12 || d < 1 || d > 31 || y < 2000 || y > 2099) {
        return false;
    }
    if (m == 2) {
        bool leap = ((y % 400) == 0) || (((y % 4) == 0) && ((y % 100) != 0));
        return d <= (leap ? 29 : 28);
    }
    if (m == 4 || m == 6 || m == 9 || m == 11) {
        return d <= 30;
    }
    return true;
}

static bool who4_parse_split_where(const char *where, int *z_out, int *n_out) {
    if (strncmp(where, "3#", 2) != 0) {
        return false;
    }
    return tr_parse_two_ints(where + 2, '#', 0, 99, 1, 9, z_out, n_out);
}

static uint8_t who4_central_mode_op(int what, bool is_manual_or_prog) {
    (void)is_manual_or_prog;
    switch (what) {
        case 102: return 0x17;
        case 202: return 0x27;
        case 302: return 0x07;
        case 103: return 0x16;
        case 203: return 0x26;
        case 303: return 0x06;
        case 111: return 0x10;
        case 211: return 0x20;
        case 311: return 0x00;
        default:  return 0xFF;
    }
}

static bool translate_who4_central(const own_frame_t *in, own_to_scs_result_t *out) {
    /*
     * Central Unit & Zone via Central Unit addressing (F461 bt_termo + libwhere):
     *   "0"    -> D2 00 03 ... (zone=0)
     *   "#0"   -> D1 00 03 ... (zone=0)
     *   "#Z"   -> D1 Z  03 ... (zone=0 in OPN_ThermoWhereTransl; or C2 Z for #0#Z / 111..311)
     *   "#0#Z" -> D1 00 03 ... with zone=Z (C2 Z)
     */
    uint8_t des1 = (strcmp(in->where, "0") == 0) ? 0xD2 : 0xD1;
    uint8_t des2 = 0x00;
    uint8_t zone = 0x00;
    bool has_explicit_subzone = false;

    if (strncmp(in->where, "#0#", 3) == 0) {
        int z = 0;
        if (!tr_parse_int_range(in->where + 3, 0, 99, &z)) {
            return false;
        }
        zone = (uint8_t)z;
        has_explicit_subzone = (z > 0);
    } else if (in->where[0] == '#') {
        int z = 0;
        if (!tr_parse_int_range(in->where + 1, 0, 99, &z)) {
            return false;
        }
        if (z > 0) {
            zone = (uint8_t)z;
            has_explicit_subzone = true;
        } else {
            des2 = (uint8_t)z;
            zone = 0x00;
        }
    }

    if (in->type == OWN_TYPE_STATUS_REQ) {
        if (has_explicit_subzone) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x03, 0xC2, zone, 0x00, 0x00);
        } else {
            scs_build_std(&out->frames[out->frame_count++], 0x99, des2, 0x30, 0xC0);
        }
        return true;
    }

    if (in->type == OWN_TYPE_DIM_REQ) {
        if (in->dim == 20 && strcmp(in->where, "0") == 0) {
            scs_build_std(&out->frames[out->frame_count++], 0xB9, 0x00, 0x30, 0x10);
            return true;
        }
        if (in->dim == 30 || in->dim == 31 || in->dim == 32) {
            uint8_t arg = (in->dim == 30) ? 0xC3 : (in->dim == 31 ? 0xC4 : 0xC5);
            scs_build_std(&out->frames[out->frame_count++], 0x99, des2, 0x30, arg);
            return true;
        }
        if (in->dim == 18 && !has_explicit_subzone && des1 == 0xD1) {
            int sub = in->has_dim_sub ? in->dim_sub : 0;
            if (sub < 0 || sub > 9) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, des2, 0x03, 0x03, 0xCD, (uint8_t)sub, 0x00, 0x00);
            return true;
        }
        return false;
    }

    if (in->type == OWN_TYPE_DIM_WRITE) {
        if (in->dim == 14 && (in->val_count == 1 || in->val_count == 2)) {
            int tenths = 0, mode = 3;
            if (!tr_parse_int_range(in->values[0], 30, 400, &tenths) || (tenths % 5) != 0) {
                return false;
            }
            if (in->val_count == 2 && !tr_parse_int_range(in->values[1], 1, 3, &mode)) {
                return false;
            }
            uint8_t op = (mode == 1) ? 0x12 : (mode == 2 ? 0x22 : 0x02);
            if (has_explicit_subzone) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                              zone, op, (uint8_t)(tenths / 5));
            } else {
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                              op, (uint8_t)(tenths / 5), 0x00);
            }
            return true;
        }
        if (in->dim == 20 && in->val_count == 1 && strcmp(in->where, "0") == 0) {
            int v0 = 0;
            if (!tr_parse_int_range(in->values[0], 0, 1, &v0)) {
                return false;
            }
            scs_build_std(&out->frames[out->frame_count++], 0xB6, 0x00, 0x30, (uint8_t)(v0 ? 0x00 : 0x01));
            return true;
        }
        if (in->dim == 30 && in->val_count == 3 && !has_explicit_subzone && des2 == 0) {
            int d = 0, m = 0, y = 0;
            if (!tr_parse_int_range(in->values[0], 1, 31, &d) ||
                !tr_parse_int_range(in->values[1], 1, 12, &m) ||
                !tr_parse_int_range(in->values[2], 2000, 2099, &y) ||
                !who4_is_valid_date(d, m, y)) {
                return false;
            }
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC3,
                          (uint8_t)d, (uint8_t)m, (uint8_t)((y - 2000) & 0xFF));
            return true;
        }
        if (in->dim == 31 && in->val_count == 2 && !has_explicit_subzone && des2 == 0) {
            int h = 0, m = 0;
            if (!tr_parse_int_range(in->values[0], 0, 23, &h) ||
                !tr_parse_int_range(in->values[1], 0, 59, &m)) {
                return false;
            }
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC4,
                          (uint8_t)h, (uint8_t)m, 0x00);
            return true;
        }
        if (in->dim == 32 && in->val_count == 2 && !has_explicit_subzone && des2 == 0) {
            int h = 0, m = 0;
            if (!tr_parse_int_range(in->values[0], 0, 24, &h) ||
                !tr_parse_int_range(in->values[1], 0, 59, &m)) {
                return false;
            }
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC5,
                          (uint8_t)h, (uint8_t)m, 0x00);
            return true;
        }
        return false;
    }

    if (in->type != OWN_TYPE_CMD) {
        return false;
    }

    int w_base = 0, w_sub = 0;
    if (tr_parse_two_ints(in->what, '#', 4001, 4002, 1, 99, &w_base, &w_sub)) {
        uint8_t des = (w_base == 4001) ? 0x9D : 0x9E;
        scs_build_std(&out->frames[out->frame_count++], des, 0x80, 0x31, (uint8_t)w_sub);
        return true;
    }

    /* 112#T#M, 212#T#M, 312#T#M or 110#T / 210#T / 310#T (manual central setpoint with optional mode) */
    int w_b = 0, w_t = 0, w_m = 0;
    if (tr_parse_three_ints(in->what, '#', 112, 312, 30, 400, 0, 99, &w_b, &w_t, &w_m)) {
        if ((w_b == 112 || w_b == 212 || w_b == 312) && (w_t % 5) == 0) {
            uint8_t op = (w_b == 112) ? 0x19 : (w_b == 212 ? 0x29 : 0x09);
            if (has_explicit_subzone) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                              zone, op, (uint8_t)(w_t / 5));
            } else {
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                              op, (uint8_t)(w_t / 5), (uint8_t)w_m);
            }
            return true;
        }
    }
    if (tr_parse_two_ints(in->what, '#', 110, 310, 30, 400, &w_b, &w_t)) {
        if ((w_b == 110 || w_b == 210 || w_b == 310) && (w_t % 5) == 0) {
            uint8_t op = (w_b == 110) ? 0x19 : (w_b == 210 ? 0x29 : 0x09);
            if (has_explicit_subzone) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                              zone, op, (uint8_t)(w_t / 5));
            } else {
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                              op, (uint8_t)(w_t / 5), 0x00);
            }
            return true;
        }
    }

    /* Holiday / Return-to-weekly-program variants: 115#310N, 215#310N, 315#310N,
       13001..13255#110N/210N/310N, 23xxx, 33xxx, 3000#110N/210N/310N */
    if (tr_parse_two_ints(in->what, '#', 115, 33255, 1101, 3199, &w_base, &w_sub)) {
        int prog_grp = w_sub / 100;
        int prog_num = w_sub % 100;
        if ((prog_grp == 11 || prog_grp == 21 || prog_grp == 31) && prog_num >= 1 && prog_num <= 99) {
            uint8_t ret_p = (uint8_t)(prog_num - 1);
            if ((w_base == 115 || w_base == 215 || w_base == 315) && w_base < 1000) {
                uint8_t op = (w_base == 115) ? 0x14 : (w_base == 215 ? 0x24 : 0x04);
                if (has_explicit_subzone) {
                    scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                                  zone, op, ret_p);
                } else {
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                                  op, ret_p, 0x00);
                }
                return true;
            }
            if (w_base == 3000) {
                uint8_t op = (prog_grp == 11) ? 0x15 : (prog_grp == 21 ? 0x25 : 0x05);
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC1,
                              op, 0x00, ret_p);
                return true;
            }
            if (w_base >= 13001 && w_base <= 13255) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC1,
                              0x15, (uint8_t)(w_base - 13000), ret_p);
                return true;
            }
            if (w_base >= 23001 && w_base <= 23255) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC1,
                              0x25, (uint8_t)(w_base - 23000), ret_p);
                return true;
            }
            if (w_base >= 33001 && w_base <= 33255) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC1,
                              0x05, (uint8_t)(w_base - 33000), ret_p);
                return true;
            }
        }
        return false;
    }

    int what = 0;
    if (!tr_parse_int_range(in->what, 0, 33999, &what)) {
        return false;
    }
    if (what == 1 || what == 0) {
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                      (uint8_t)(what ? 0xF0 : 0xF1), 0x00, 0x00);
        return true;
    }
    {
        uint8_t op = who4_central_mode_op(what, false);
        if (op != 0xFF) {
            if (what == 111 || what == 211 || what == 311) {
                uint8_t z = has_explicit_subzone ? zone : des2;
                if (z == 0) return false;
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                              z, op, 0x00);
                return true;
            }
            if (has_explicit_subzone) {
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                              zone, op, 0x00);
            } else {
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                              op, 0x00, 0x00);
            }
            return true;
        }
    }
    if (what == 115 || what == 215 || what == 315) {
        uint8_t op = (what == 115) ? 0x14 : (what == 215 ? 0x24 : 0x04);
        if (has_explicit_subzone) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                          zone, op, 0x00);
        } else {
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                          op, 0x00, 0x00);
        }
        return true;
    }
    if (what == 3000) {
        scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC1,
                      0x05, 0x00, 0x00);
        return true;
    }
    if (what == 13000 || what == 23000 || what == 33000) {
        uint8_t op = (what == 13000) ? 0x15 : (what == 23000 ? 0x25 : 0x05);
        scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC1,
                      op, 0x00, 0x00);
        return true;
    }
    /* Weekly programs (1100..1199, 2100..2199, 3100..3199 -> 0x11/0x21/0x01) &
       Scenarios (1200..1299, 2200..2299, 3200..3299 -> 0x13/0x23/0x03) */
    if ((what >= 1100 && what <= 1299) || (what >= 2100 && what <= 2299) || (what >= 3100 && what <= 3299)) {
        int mode = what / 1000;
        int kind = (what / 100) % 10;
        int num = what % 100;
        if (kind != 1 && kind != 2) {
            return false;
        }
        uint8_t op = 0x00;
        if (mode == 1) op = (kind == 1) ? 0x11 : 0x13;
        else if (mode == 2) op = (kind == 1) ? 0x21 : 0x23;
        else op = (kind == 1) ? 0x01 : 0x03;
        uint8_t p = (num == 0) ? ((what == 3100 || what == 3200) ? 0xFF : 0x00) : (uint8_t)(num - 1);
        if (num == 0 && (what == 1100 || what == 2100)) p = 0x00;
        if (has_explicit_subzone) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                          zone, op, p);
        } else {
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                          op, p, 0x00);
        }
        return true;
    }
    /* Daily heating/cool/generic legacy 1301..1316 / 2301..2316 / 3301..3316 */
    if ((what >= 1301 && what <= 1316) || (what >= 2301 && what <= 2316) || (what >= 3301 && what <= 3316)) {
        int mode = what / 1000;
        int prog = (what % 100) - 1;
        uint8_t op = (mode == 1) ? 0x13 : (mode == 2 ? 0x23 : 0x03);
        if (has_explicit_subzone) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0x03, 0x02, 0xC2,
                          zone, op, (uint8_t)prog);
        } else {
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, 0x03, 0x02, 0xC1,
                          op, (uint8_t)prog, 0x00);
        }
        return true;
    }
    return false;
}

bool translate_who4(const own_frame_t *in, own_to_scs_result_t *out) {
    /* Split Control (DIM=22) on WHERE = 3#Z#N (Z=0..99, N=1..9) */
    int sp_z = 0, sp_n = 0;
    if (who4_parse_split_where(in->where, &sp_z, &sp_n)) {
        if (in->dim != 22) {
            return false;
        }
        uint8_t des2 = (uint8_t)(0x80 | (sp_z & 0x7F));
        uint8_t des3 = (uint8_t)(((sp_n & 0x0F) << 4) | 0x03);
        if (in->type == OWN_TYPE_DIM_REQ && in->val_count == 0) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, des2, des3, 0x03, 0x16, 0x00, 0x00, 0x00);
            return true;
        }
        if (in->type == OWN_TYPE_DIM_WRITE && in->val_count == 4) {
            uint8_t mod = 0xFF, sp = 0xFF, vel = 0x0F, swing = 0xF0;
            if (in->values[0][0] != '\0') {
                int v = 0;
                if (!tr_parse_int_range(in->values[0], 0, 5, &v)) return false;
                mod = (uint8_t)v;
            }
            if (in->values[1][0] != '\0') {
                int tenths = 0;
                if (!tr_parse_int_range(in->values[1], 0, 1270, &tenths) || (tenths % 5) != 0) return false;
                sp = (uint8_t)(tenths / 5);
            }
            if (in->values[2][0] != '\0') {
                int v = 0;
                if (!tr_parse_int_range(in->values[2], 0, 15, &v) || (v > 4 && v != 15)) return false;
                vel = (uint8_t)(v & 0x0F);
            }
            if (in->values[3][0] != '\0') {
                int v = 0;
                if (!tr_parse_int_range(in->values[3], 0, 15, &v) || (v != 0 && v != 1 && v != 15)) return false;
                swing = (v == 1) ? 0x00 : (v == 0 ? 0x10 : 0xF0);
            }
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, des2, des3, 0x02, 0x16,
                          (uint8_t)(swing | vel), mod, sp);
            return true;
        }
        return false;
    }

    int z_a = 0, z_b = 0;
    if (tr_parse_two_ints(in->where, '#', 0, 99, 0, 9, &z_a, &z_b)) {
        uint8_t ext_des2 = (uint8_t)(0x80 | (z_a & 0x7F));
        uint8_t ext_des3 = (uint8_t)(((z_b & 0x0F) << 4) | 0x03);
        if (in->type == OWN_TYPE_DIM_REQ) {
            if (in->dim == 20) {
                if (z_a == 0 && z_b == 0) {
                    scs_build_std(&out->frames[out->frame_count++], 0xB9, 0x00, 0x30, 0x10);
                } else if (z_b == 0) {
                    scs_build_std(&out->frames[out->frame_count++], 0xA9, (uint8_t)z_a, 0x30, 0x10);
                } else {
                    scs_build_std(&out->frames[out->frame_count++], 0x99, ext_des2,
                                  (uint8_t)(0x30 | (z_b & 0x0F)), 0x10);
                }
                return true;
            }
            if (z_b >= 1) {
                if (in->dim == 16) {
                    scs_build_std(&out->frames[out->frame_count++], 0x99, ext_des2,
                                  (uint8_t)(0x30 | (z_b & 0x0F)), 0x90);
                    return true;
                }
                if (in->dim == 17) {
                    scs_build_ext(&out->frames[out->frame_count++], 0xD1, ext_des2, ext_des3,
                                  0x03, 0x14, 0x00, 0x00, 0x00);
                    return true;
                }
                if (in->dim == 21) {
                    scs_build_ext(&out->frames[out->frame_count++], 0xD1, ext_des2, ext_des3,
                                  0x03, 0x17, 0x00, 0x00, 0x00);
                    return true;
                }
                if (in->dim == 29) {
                    scs_build_ext(&out->frames[out->frame_count++], 0xD1, ext_des2, ext_des3,
                                  0x03, 0x19, 0x00, 0x00, 0x00);
                    return true;
                }
            }
            return false;
        }
        if (in->type == OWN_TYPE_DIM_WRITE) {
            if (in->dim == 20 && in->val_count == 1) {
                int v0 = 0;
                if (!tr_parse_int_range(in->values[0], 0, 1, &v0)) return false;
                uint8_t arg = (uint8_t)(v0 ? 0x00 : 0x01);
                if (z_a == 0 && z_b == 0) {
                    scs_build_std(&out->frames[out->frame_count++], 0xB6, 0x00, 0x30, arg);
                } else if (z_b == 0) {
                    scs_build_std(&out->frames[out->frame_count++], 0xA6, (uint8_t)z_a, 0x30, arg);
                } else {
                    scs_build_std(&out->frames[out->frame_count++], 0x96, ext_des2,
                                  (uint8_t)(0x30 | (z_b & 0x0F)), arg);
                }
                return true;
            }
            if (z_b >= 1 && in->dim == 17 && in->val_count == 3) {
                int v0 = 0, v1 = 0, tenths = 0;
                if (!tr_parse_int_range(in->values[0], 0, 255, &v0) ||
                    !tr_parse_int_range(in->values[1], 0, 255, &v1) ||
                    !tr_parse_int_range(in->values[2], 30, 400, &tenths) || (tenths % 5) != 0) {
                    return false;
                }
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, ext_des2, ext_des3,
                              0x02, 0x14, (uint8_t)v0, (uint8_t)v1, (uint8_t)(tenths / 5));
                return true;
            }
            if (z_b >= 1 && in->dim == 21 && in->val_count == 3) {
                int v0 = 0, v1 = 0, v2 = 0;
                if (!tr_parse_int_range(in->values[0], 0, 3, &v0) ||
                    !tr_parse_int_range(in->values[1], 0, 3, &v1) ||
                    !tr_parse_int_range(in->values[2], 0, 100, &v2)) {
                    return false;
                }
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, ext_des2, ext_des3,
                              0x02, 0x17, (uint8_t)v0, (uint8_t)v1, (uint8_t)v2);
                return true;
            }
            if (z_b >= 1 && in->dim == 29 && in->val_count == 3) {
                int v0 = 0, v1 = 0, v2 = 0;
                if (!tr_parse_int_range(in->values[0], 0, 100, &v0) ||
                    !tr_parse_int_range(in->values[1], 0, 3, &v1) ||
                    !tr_parse_int_range(in->values[2], 0, 100, &v2)) {
                    return false;
                }
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, ext_des2, ext_des3,
                              0x02, 0x19, (uint8_t)v0, (uint8_t)v1, (uint8_t)v2);
                return true;
            }
            return false;
        }
        if (in->type != OWN_TYPE_CMD || z_b < 1) {
            return false;
        }
        int w_base = 0, w_sub = 0;
        if (tr_parse_two_ints(in->what, '#', 4001, 4002, 1, 99, &w_base, &w_sub)) {
            uint8_t des = (w_base == 4001) ? 0x9D : 0x9E;
            scs_build_std(&out->frames[out->frame_count++], des, ext_des2,
                          (uint8_t)(0x30 | (z_b & 0x0F)), (uint8_t)w_sub);
            return true;
        }
        return false;
    }

    if (strcmp(in->where, "0") == 0 || in->where[0] == '#') {
        return translate_who4_central(in, out);
    }

    /* 3-digit probe addressing: 001..099 (all slave probes 1..8) or 101..899 (slave probe S of zone NN) */
    if (strlen(in->where) == 3 &&
        (in->type == OWN_TYPE_STATUS_REQ || (in->type == OWN_TYPE_DIM_REQ && in->dim == 0))) {
        int probe = in->where[0] - '0';
        int z_num = 0;
        if (probe >= 0 && probe <= 8 && tr_parse_int_range(in->where + 1, 1, 99, &z_num)) {
            if (probe == 0) {
                for (uint8_t p = 1; p <= 8; ++p) {
                    scs_build_std(&out->frames[out->frame_count++], 0x99, (uint8_t)z_num,
                                  (uint8_t)(0x30 + p), 0x00);
                }
            } else {
                scs_build_std(&out->frames[out->frame_count++], 0x99, (uint8_t)z_num,
                              (uint8_t)(0x30 + probe), 0x00);
            }
            return true;
        }
    }

    int zone_val = 0;
    if (!tr_parse_int_range(in->where, 1, 99, &zone_val)) {
        return false;
    }
    uint8_t zone = (uint8_t)zone_val;

    if (in->type == OWN_TYPE_STATUS_REQ) {
        /* F461 bt_termo status sequence: temp (0x00), target SP (0x12), base SP (0x0E), local offset (0x0D) */
        scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x00);
        scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x12);
        scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x0E);
        scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x0D);
        return true;
    }
    if (in->type == OWN_TYPE_DIM_REQ) {
        switch (in->dim) {
            case 0:  scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x00); return true;
            case 2:  scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x0C); return true;
            case 3:  scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x0F); return true;
            case 4:  scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x03, 0x01, 0x00, 0x00, 0x00); return true;
            case 5:  scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x03, 0x02, 0x00, 0x00, 0x00); return true;
            case 6:  scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x03, 0x03, 0x00, 0x00, 0x00); return true;
            case 7:  scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x03, 0x05, 0x00, 0x00, 0x00); return true;
            case 8: {
                int probe = in->has_dim_sub ? in->dim_sub : 1;
                if (probe < 1 || probe > 8) return false;
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x03, 0x04, (uint8_t)(probe - 1), 0x00, 0x00);
                return true;
            }
            case 11: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x0B); return true;
            case 12: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x12); return true;
            case 13: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x0D); return true;
            case 14: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x0E); return true;
            case 15: {
                uint8_t sub = in->has_dim_sub ? (uint8_t)in->dim_sub : 0x00;
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x03, 0x21, sub, 0x00, 0x00);
                return true;
            }
            case 17: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x11); return true;
            case 18: {
                int sub = in->has_dim_sub ? in->dim_sub : 1;
                if (sub < 0 || sub > 9) return false;
                scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x03, 0xCD, (uint8_t)sub, 0x00, 0x00);
                return true;
            }
            case 19: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0x13); return true;
            case 20: scs_build_std(&out->frames[out->frame_count++], 0xA9, zone, 0x30, 0x10); return true;
            case 27: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0xF1); return true;
            case 28: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0xF2); return true;
            case 30: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0xC3); return true;
            case 31: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0xC4); return true;
            case 32: scs_build_std(&out->frames[out->frame_count++], 0x99, zone, 0x30, 0xC5); return true;
            case 60: scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x03, 0x08, 0x00, 0x00, 0x00); return true;
            default: return false;
        }
    }

    if (in->type == OWN_TYPE_DIM_WRITE) {
        if (in->dim == 14 && (in->val_count == 1 || in->val_count == 2)) {
            int tenths = 0, mode = 1;
            if (!tr_parse_int_range(in->values[0], 30, 400, &tenths) || (tenths % 5) != 0) {
                return false;
            }
            if (in->val_count == 2 && !tr_parse_int_range(in->values[1], 1, 3, &mode)) {
                return false;
            }
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)(0x8F + mode), zone, 0x30, (uint8_t)(tenths / 5));
            return true;
        }
        if (in->dim == 11 && in->val_count == 1) {
            int val = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &val)) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02, 0x0B, (uint8_t)val, 0x00, 0x00);
            return true;
        }
        if (in->dim == 8 && in->has_dim_sub && in->val_count == 1) {
            int tenths = 0;
            if (in->dim_sub < 1 || in->dim_sub > 8 ||
                !tr_parse_int_range(in->values[0], 30, 400, &tenths) || (tenths % 5) != 0) {
                return false;
            }
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02, 0x04,
                          (uint8_t)(in->dim_sub - 1), (uint8_t)(tenths / 5), 0x00);
            return true;
        }
        if (in->dim == 18 && in->val_count == 2) {
            int v0 = 0, v1 = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &v0) ||
                !tr_parse_int_range(in->values[1], 0, 255, &v1)) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02, 0xCD, (uint8_t)v0, (uint8_t)v1, 0x00);
            return true;
        }
        if (in->dim == 20 && (in->val_count == 1 || in->val_count == 2)) {
            static const uint8_t k_act_map[23] = {
                0x01, 0x00, 0x10, 0x11, 0x12, 0x20, 0x21, 0x22,
                0x23, 0x2F, 0x30, 0x31, 0x32, 0x3F, 0x24, 0x25,
                0x26, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45
            };
            int v0 = 0, v1 = 0;
            uint8_t arg = 0;
            if (in->val_count == 2) {
                if (!tr_parse_int_range(in->values[0], 1, 1, &v0) ||
                    !tr_parse_int_range(in->values[1], 1, 100, &v1)) return false;
                arg = (uint8_t)(0x80 + v1);
            } else {
                if (!tr_parse_int_range(in->values[0], 0, 200, &v0)) return false;
                if (v0 >= 100) arg = (uint8_t)(0x80 + (v0 - 100));
                else if (v0 <= 22) arg = k_act_map[v0];
                else return false;
            }
            scs_build_std(&out->frames[out->frame_count++], 0xA6, zone, 0x30, arg);
            return true;
        }
        if (in->dim == 2 && in->val_count == 1) {
            int val = 0;
            if (!tr_parse_int_range(in->values[0], 0, 1999, &val)) return false;
            uint16_t raw = (uint16_t)((val >= 1000) ? (0x8000U | (unsigned)(val - 1000)) : (unsigned)val);
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02, 0x0C,
                          (uint8_t)((raw >> 8) & 0xFF), (uint8_t)(raw & 0xFF), 0x00);
            return true;
        }
        if (in->dim == 3 && in->val_count == 1) {
            int tenths = 0;
            if (!tr_parse_int_range(in->values[0], 30, 400, &tenths) || (tenths % 5) != 0) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02, 0x0F,
                          (uint8_t)(tenths / 5), 0x00, 0x00);
            return true;
        }
        if ((in->dim == 4 || in->dim == 5) && in->val_count == 1) {
            int v0 = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &v0)) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02,
                          (uint8_t)(in->dim == 4 ? 0x01 : 0x02), (uint8_t)v0, 0x00, 0x00);
            return true;
        }
        if (in->dim == 7 && in->val_count == 2) {
            int v0 = 0, v1 = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &v0) ||
                !tr_parse_int_range(in->values[1], 0, 255, &v1)) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02, 0x05,
                          (uint8_t)v0, (uint8_t)v1, 0x00);
            return true;
        }
        if (in->dim == 21 && in->val_count == 3) {
            int v0 = 0, v1 = 0, v2 = 0;
            if (!tr_parse_int_range(in->values[0], 0, 255, &v0) ||
                !tr_parse_int_range(in->values[1], 0, 255, &v1) ||
                !tr_parse_int_range(in->values[2], 0, 255, &v2)) return false;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02, 0x17,
                          (uint8_t)v0, (uint8_t)v1, (uint8_t)v2);
            return true;
        }
        return false;
    }

    if (in->type == OWN_TYPE_CMD) {
        int what = 0;
        if (!tr_parse_int_range(in->what, 0, 9999, &what)) {
            return false;
        }
        switch (what) {
            case 0:   scs_build_std(&out->frames[out->frame_count++], 0x93, zone, 0x30, 0x01); return true;
            case 1:   scs_build_std(&out->frames[out->frame_count++], 0x93, zone, 0x30, 0x00); return true;
            case 39:  scs_build_std(&out->frames[out->frame_count++], 0x93, zone, 0x30, 0x0D); return true;
            case 40:  scs_build_std(&out->frames[out->frame_count++], 0x93, zone, 0x30, 0x0E); return true;
            case 41:  scs_build_std(&out->frames[out->frame_count++], 0x9F, zone, 0x30, 0xE0); return true;
            case 42:  scs_build_std(&out->frames[out->frame_count++], 0x9F, zone, 0x30, 0xE1); return true;
            case 43:  scs_build_std(&out->frames[out->frame_count++], 0x9F, zone, 0x30, 0xE2); return true;
            case 44:  scs_build_std(&out->frames[out->frame_count++], 0x9F, zone, 0x30, 0xE5); return true;
            case 45:  scs_build_ext(&out->frames[out->frame_count++], 0xD1, zone, 0x03, 0x02, 0xF0, 0xFF, 0xFF, 0x00); return true;
            case 102: scs_build_std(&out->frames[out->frame_count++], 0x93, zone, 0x30, 0x02); return true;
            case 202: scs_build_std(&out->frames[out->frame_count++], 0x93, zone, 0x30, 0x03); return true;
            case 302: scs_build_std(&out->frames[out->frame_count++], 0x93, zone, 0x30, 0x04); return true;
            case 103:
            case 203:
            case 303: scs_build_std(&out->frames[out->frame_count++], 0x93, zone, 0x30, 0x0F); return true;
            default:  return false;
        }
    }
    return false;
}

static bool who5_is_valid_what(int what) {
    return (what >= 0 && what <= 18) || what == 26 || what == 27 || what == 31;
}

bool translate_who5(const own_frame_t *in, own_to_scs_result_t *out) {
    uint8_t loc = 0xC1;
    int where_val = 0;
    if (in->where[0] == '#') {
        if (!tr_parse_int_range(in->where + 1, 0, 99, &where_val)) {
            return false;
        }
        loc = (uint8_t)where_val;
    } else if (in->where[0] != '\0') {
        if (!tr_parse_int_range(in->where, 0, 255, &where_val)) {
            return false;
        }
        if (where_val != 0) {
            loc = (uint8_t)where_val;
        }
    }
    if (in->type == OWN_TYPE_STATUS_REQ) {
        if (in->where[0] == '\0' || strcmp(in->where, "0") == 0) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0xC1, 0x04, 0x03, 0xBB, 0x00, 0x00, 0x00);
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0xC1, 0x04, 0x03, 0xDD, 0x00, 0x00, 0x00);
            return true;
        }
        scs_build_std(&out->frames[out->frame_count++], 0xB4, loc, 0x43, (uint8_t)where_val);
        return true;
    }
    if (in->type != OWN_TYPE_CMD) {
        return false;
    }
    /* MH202 libplug_alarm_tr: WHAT=36#<5-digit PIN> (disarm) & WHAT=50#<5-digit PIN>#<8-bit zones> (arm) */
    if ((strncmp(in->what, "36#", 3) == 0 || strncmp(in->what, "50#", 3) == 0) &&
        (in->where[0] == '\0' || strcmp(in->where, "0") == 0)) {
        bool is_50 = (in->what[0] == '5');
        const char *pin = in->what + 3;
        for (int i = 0; i < 5; ++i) {
            if (pin[i] < '0' || pin[i] > '9') return false;
        }
        uint8_t d[5];
        for (int i = 0; i < 5; ++i) d[i] = (uint8_t)(pin[i] - '0');
        if (is_50) {
            if (pin[5] != '#') return false;
            const char *zstr = pin + 6;
            if (strlen(zstr) != 8) return false;
            uint8_t low = 0, high = 0;
            for (int i = 0; i < 4; ++i) {
                if (zstr[i] != '0' && zstr[i] != '1') return false;
                if (zstr[i] == '1') low |= (uint8_t)(1U << i);
            }
            for (int i = 0; i < 4; ++i) {
                if (zstr[4 + i] != '0' && zstr[4 + i] != '1') return false;
                if (zstr[4 + i] == '1') high |= (uint8_t)(1U << i);
            }
            scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x42, (uint8_t)((low << 4) | 0x02));
            scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x42, (uint8_t)((high << 4) | 0x0D));
        } else {
            if (pin[5] != '\0') return false;
        }
        scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x4A, (uint8_t)((d[0] << 4) | d[1]));
        scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x4B, (uint8_t)((d[2] << 4) | d[3]));
        scs_build_std(&out->frames[out->frame_count++], 0xC1, 0xCD, 0x4C, (uint8_t)(0xA0 | d[4]));
        return true;
    }
    int what = 0;
    if (!tr_parse_int_range(in->what, 0, 31, &what) || !who5_is_valid_what(what)) {
        return false;
    }
    uint8_t arg = (uint8_t)(what == 0 ? 0x01 : (what == 1 ? 0x00 : what));
    scs_build_std(&out->frames[out->frame_count++], 0xB4, loc, 0x49, arg);
    return true;
}
