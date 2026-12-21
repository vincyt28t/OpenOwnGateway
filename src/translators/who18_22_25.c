#include "tr_common.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    int dim;
    uint8_t fd;
    uint8_t td;
} energy_dim_t;

static const energy_dim_t k_energy_dims[] = {
    {11, 0x00, 0x11}, {12, 0x00, 0x12}, {13, 0x00, 0x13}, {14, 0x00, 0x14},
    {15, 0x00, 0x15}, {16, 0x00, 0x16}, {17, 0x00, 0x17}, {18, 0x00, 0x18}, {19, 0x00, 0x19},
    {21, 0x10, 0x13}, {22, 0x10, 0x11}, {23, 0x10, 0x12}, {24, 0x10, 0x14},
    {25, 0x10, 0x15}, {26, 0x10, 0x16}, {27, 0x10, 0x17}, {28, 0x10, 0x18}, {29, 0x10, 0x19},
    {51, 0x50, 0x15}, {53, 0x50, 0x17}, {54, 0x50, 0x18},
    {71, 0x70, 0x03}, {73, 0x70, 0x05},
    {110, 0x00, 0x1A}, {111, 0x00, 0x1B}, {112, 0x00, 0x1C}, {113, 0x00, 0x1D},
    {114, 0x00, 0x1E}, {115, 0x00, 0x1F}, {116, 0x00, 0x20}, {117, 0x00, 0x21},
    {118, 0x00, 0x22}, {119, 0x00, 0x23}, {120, 0x00, 0x24}, {121, 0x00, 0x25},
    {122, 0x00, 0x26}, {123, 0x00, 0x27}, {124, 0x00, 0x28}, {125, 0x00, 0x29},
    {126, 0x00, 0x30}, {127, 0x00, 0x31},
    {210, 0x10, 0x07}, {212, 0x10, 0x1C},
    {515, 0x50, 0x04}, {516, 0x50, 0x05},
    {1129, 0x00, 0x81}, {1130, 0x00, 0x82}, {1131, 0x00, 0x83},
    {1132, 0x00, 0x84}, {1133, 0x00, 0x85}, {1134, 0x00, 0x86}
};

#define WHO18_MAX_AUTOUPDATE 32

typedef struct {
    bool active;
    uint8_t des1;
    uint8_t des2;
    uint8_t des3;
    uint8_t type; /* 1..4 */
    uint8_t interval_min;
    long long last_poll_sec;
} who18_au_slot_t;

static who18_au_slot_t g_who18_au[WHO18_MAX_AUTOUPDATE];

static uint8_t who18_au_opcode(int type) {
    static const uint8_t ops[4] = {0x1D, 0x82, 0x84, 0x86};
    if (type < 1 || type > 4) return 0x1D;
    return ops[type - 1];
}

static bool who18_parse_where(const char *where, uint8_t *des1_out, uint8_t *des2_out, uint8_t *des3_out) {
    *des1_out = 0xD1;
    *des2_out = 0x00;
    *des3_out = 0x02;
    int b = 0;
    if (where[0] == '7' && strchr(where, '#') != NULL) {
        int n = 0;
        if (!tr_parse_two_ints(where + 1, '#', 0, 63, 0, 3, &n, &b)) {
            return false;
        }
        int addr = 0x1B0 + (b << 6) + n;
        *des2_out = (uint8_t)(addr & 0xFF);
        *des3_out = (uint8_t)(((addr >> 8) << 4) | 0x02);
        return true;
    }
    if (strcmp(where, "92") == 0) {
        *des1_out = 0xD2;
        return true;
    }
    if (where[0] == '9' && where[1] == '1' && where[2] != '\0') {
        int n = 0;
        if (!tr_parse_int_range(where + 2, 1, 256, &n)) return false;
        int addr = 0x32F + n;
        *des2_out = (uint8_t)(addr & 0xFF);
        *des3_out = (uint8_t)(((addr >> 8) << 4) | 0x02);
        return true;
    }
    if (where[0] == '9' && where[1] == '5' && where[2] != '\0') {
        int n = 0;
        if (!tr_parse_int_range(where + 2, 0, 15, &n)) return false;
        *des1_out = 0xD5;
        *des2_out = (uint8_t)n;
        *des3_out = 0x02;
        return true;
    }
    int where_val = 0;
    if (!tr_parse_int_range(where, 1, 9999, &where_val)) {
        return false;
    }
    if (where[0] == '1' && where[1] != '\0') {
        int n = 0;
        if (!tr_parse_int_range(where + 1, 0, 127, &n)) return false;
        *des2_out = (uint8_t)n;
        return true;
    }
    if (where[0] == '3' && where[1] != '\0') {
        int n = 0;
        if (!tr_parse_int_range(where + 1, 0, 15, &n)) return false;
        *des2_out = (uint8_t)(0x80 + n);
        return true;
    }
    if (where[0] == '4' && where[1] != '\0') {
        int n = 0;
        if (!tr_parse_int_range(where + 1, 0, 15, &n)) return false;
        *des2_out = (uint8_t)(0x90 + n);
        return true;
    }
    if (where[0] == '5' && where[1] != '\0') {
        int n = 0;
        if (!tr_parse_int_range(where + 1, 0, 255, &n)) return false;
        int addr = 0xA0 + n;
        *des2_out = (uint8_t)(addr & 0xFF);
        *des3_out = (uint8_t)(((addr >> 8) << 4) | 0x02);
        return true;
    }
    if (where[0] == '6' && where[1] != '\0') {
        int n = 0;
        if (!tr_parse_int_range(where + 1, 0, 15, &n)) return false;
        int addr = 0x1A0 + n;
        *des2_out = (uint8_t)(addr & 0xFF);
        *des3_out = (uint8_t)(((addr >> 8) << 4) | 0x02);
        return true;
    }
    if (where[0] == '7' && where_val >= 70 && where_val <= 79) {
        *des2_out = (uint8_t)(0xE0 | (where_val - 70));
        return true;
    }
    if (where[0] == '8' && where[1] != '\0') {
        int n = 0;
        if (!tr_parse_int_range(where + 1, 0, 255, &n)) return false;
        int addr = 0x430 + n;
        *des2_out = (uint8_t)(addr & 0xFF);
        *des3_out = (uint8_t)(((addr >> 8) << 4) | 0x02);
        return true;
    }
    return false;
}

static void who18_autoupdate_set(uint8_t des1, uint8_t des2, uint8_t des3, int type, int interval_min) {
    if (type < 1 || type > 4) return;
    int free_idx = -1;
    for (int i = 0; i < WHO18_MAX_AUTOUPDATE; ++i) {
        if (g_who18_au[i].active &&
            g_who18_au[i].des1 == des1 && g_who18_au[i].des2 == des2 && g_who18_au[i].des3 == des3 &&
            g_who18_au[i].type == (uint8_t)type) {
            if (interval_min <= 0) {
                g_who18_au[i].active = false;
                g_who18_au[i].interval_min = 0;
            } else {
                g_who18_au[i].interval_min = (uint8_t)interval_min;
                g_who18_au[i].last_poll_sec = (long long)time(NULL);
            }
            return;
        }
        if (!g_who18_au[i].active && free_idx < 0) {
            free_idx = i;
        }
    }
    if (interval_min > 0 && free_idx >= 0) {
        g_who18_au[free_idx].active = true;
        g_who18_au[free_idx].des1 = des1;
        g_who18_au[free_idx].des2 = des2;
        g_who18_au[free_idx].des3 = des3;
        g_who18_au[free_idx].type = (uint8_t)type;
        g_who18_au[free_idx].interval_min = (uint8_t)interval_min;
        g_who18_au[free_idx].last_poll_sec = (long long)time(NULL);
    }
}

size_t who18_autoupdate_tick(long long now_sec, scs_frame_t *out_frames, size_t max_frames) {
    size_t count = 0;
    for (int i = 0; i < WHO18_MAX_AUTOUPDATE && count < max_frames; ++i) {
        if (!g_who18_au[i].active || g_who18_au[i].interval_min == 0) continue;
        long long period = (long long)g_who18_au[i].interval_min * 60LL;
        if (now_sec - g_who18_au[i].last_poll_sec >= period) {
            scs_build_ext(&out_frames[count++], g_who18_au[i].des1, g_who18_au[i].des2, g_who18_au[i].des3,
                          0x33, 0x00, who18_au_opcode(g_who18_au[i].type), 0x00, 0x00);
            g_who18_au[i].last_poll_sec = now_sec;
        }
    }
    return count;
}

int who18_autoupdate_get(const char *where, int type) {
    uint8_t des1 = 0, des2 = 0, des3 = 0;
    if (!where || !who18_parse_where(where, &des1, &des2, &des3)) return -1;
    for (int i = 0; i < WHO18_MAX_AUTOUPDATE; ++i) {
        if (g_who18_au[i].active &&
            g_who18_au[i].des2 == des2 && g_who18_au[i].des3 == des3 &&
            g_who18_au[i].type == (uint8_t)type) {
            return (int)g_who18_au[i].interval_min;
        }
    }
    return 0;
}

bool translate_who18(const own_frame_t *in, own_to_scs_result_t *out) {
    uint8_t des1 = 0xD1, des2 = 0, des3 = 0x02;
    if (!who18_parse_where(in->where, &des1, &des2, &des3)) {
        return false;
    }

    if (in->type == OWN_TYPE_CMD) {
        int a = 0, b = 0, c = 0;
        if (tr_parse_three_ints(in->what, '#', 52, 74, 0, 255, 0, 255, &a, &b, &c)) {
            if (a == 52) {
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                              0x33, 0x50, 0x10, (uint8_t)b, (uint8_t)c);
                return true;
            }
            if (a == 55) {
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                              0x33, 0x50, 0x13, (uint8_t)b, (uint8_t)c);
                return true;
            }
            if (a == 57) {
                if (b < 1 || b > 12 || c < 1 || c > 31) return false;
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                              0x33, 0x50, 0x1A, (uint8_t)b, (uint8_t)c);
                return true;
            }
            if (a == 71 || a == 74) {
                if (b > 3 || c > 63) return false;
                uint8_t v = (uint8_t)((b << 6) | c);
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                              0x32, 0x70, (uint8_t)(a == 71 ? 0x01 : 0x02), 0x00, v);
                return true;
            }
            return false;
        }
        if (tr_parse_two_ints(in->what, '#', 51, 510, 0, 255, &a, &b)) {
            switch (a) {
                case 51:
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x32, 0x50, 0x01, (uint8_t)b, 0x00);
                    return true;
                case 53:
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x33, 0x50, 0x11, (uint8_t)b, 0x00);
                    return true;
                case 54:
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x33, 0x50, 0x12, (uint8_t)b, 0x00);
                    return true;
                case 56:
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x33, 0x50, 0x14, (uint8_t)b, 0x00);
                    return true;
                case 58:
                    if (b < 1 || b > 12) return false;
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x33, 0x50, 0x1B, (uint8_t)b, 0x00);
                    return true;
                case 59:
                    if (b < 1 || b > 12) return false;
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x33, 0x50, 0x1C, (uint8_t)b, 0x00);
                    return true;
                case 510:
                    if (b < 1 || b > 12) return false;
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x33, 0x50, 0x1D, (uint8_t)b, 0x00);
                    return true;
                case 72:
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x32, 0x70, 0x01, (uint8_t)b, 0x00);
                    return true;
                case 73:
                    if (b < 1 || b > 254) return false;
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x32, 0x70, 0x02, (uint8_t)b, 0x00);
                    return true;
                case 75:
                    if (b < 1 || b > 2) return false;
                    scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3,
                                  0x32, 0x70, 0x04, (uint8_t)b, 0x00);
                    return true;
                default:
                    return false;
            }
        }
        int what = 0;
        if (!tr_parse_int_range(in->what, 11, 510, &what)) {
            return false;
        }
        switch (what) {
            case 11: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x00, 0x01, 0x01, 0x01); return true;
            case 12: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x00, 0x01, 0x01, 0x00); return true;
            case 13: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x00, 0x01, 0x02, 0x01); return true;
            case 14: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x00, 0x01, 0x02, 0x00); return true;
            case 21: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x02, 0x00); return true;
            case 22: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x01, 0x00); return true;
            case 23: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x06, 0x01); return true;
            case 24: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x06, 0x00); return true;
            case 25: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x03, 0x00); return true;
            case 26: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x04, 0x01); return true;
            case 27: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x04, 0x00); return true;
            case 28: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x05, 0x01); return true;
            case 29: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x05, 0x00); return true;
            case 71: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x70, 0x01, 0x00, 0x00); return true;
            case 73: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x70, 0x02, 0xFF, 0x00); return true;
            case 74: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x70, 0x02, 0x00, 0x00); return true;
            case 210: scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32, 0x10, 0x01, 0x07, 0x00); return true;
            default: return false;
        }
    }

    if (in->type != OWN_TYPE_DIM_REQ && in->type != OWN_TYPE_DIM_WRITE) {
        return false;
    }

    if (in->type == OWN_TYPE_DIM_WRITE) {
        if (in->dim == 1200 && in->val_count == 1) {
            int type = in->has_dim_sub ? in->dim_sub : 1;
            int mins = 0;
            if (type < 1 || type > 4 || !tr_parse_int_range(in->values[0], 0, 255, &mins)) {
                return false;
            }
            who18_autoupdate_set(des1, des2, des3, type, mins);
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32,
                          0x00, 0x02, who18_au_opcode(type), (uint8_t)mins);
            return true;
        }
        if (in->dim == 211 && in->val_count == 2) {
            int a = 0, b = 0;
            if (!tr_parse_int_range(in->values[0], 0, 15, &a) ||
                !tr_parse_int_range(in->values[1], 0, 15, &b)) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32,
                          0x10, 0x1B, 0x00, (uint8_t)((a << 4) | b));
            return true;
        }
        if ((in->dim >= 11 && in->dim <= 19) || (in->dim >= 24 && in->dim <= 29) ||
            (in->dim >= 110 && in->dim <= 127) ||
            in->dim == 210 || in->dim == 212 || in->dim == 213 || in->dim == 214 || in->dim == 215 ||
            in->dim == 517 || (in->dim >= 1129 && in->dim <= 1134)) {
            if (in->val_count != 1) return false;
            int val = 0;
            if (!tr_parse_int_range(in->values[0], 0, 65535, &val)) return false;
            if (in->dim == 212 && (val < 1 || val > 180)) return false;
            if (in->dim == 213 && val > 10) return false;
            if (in->dim == 214 && (val < 10 || val > 180)) return false;
            if (in->dim == 517) {
                int sub = in->has_dim_sub ? in->dim_sub : 0;
                if (sub < 1 || sub > 2) return false;
                scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32,
                              0x50, (uint8_t)(5 + sub), (uint8_t)(val >> 8), (uint8_t)(val & 0xFF));
                return true;
            }
            uint8_t fd = (in->dim == 210 || (in->dim >= 212 && in->dim <= 215) || (in->dim >= 24 && in->dim <= 29)) ? 0x10 : 0x00;
            uint8_t td = 0;
            if (in->dim == 210) td = 0x1A;
            else if (in->dim == 212) td = 0x1C;
            else if (in->dim == 213) td = 0x1D;
            else if (in->dim == 214) td = 0x1E;
            else if (in->dim == 215) td = 0x20;
            else {
                for (size_t i = 0; i < sizeof(k_energy_dims) / sizeof(k_energy_dims[0]); ++i) {
                    if (k_energy_dims[i].dim == in->dim) {
                        td = k_energy_dims[i].td;
                        break;
                    }
                }
            }
            if (td == 0) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x32,
                          fd, td, (uint8_t)(val >> 8), (uint8_t)(val & 0xFF));
            return true;
        }
        return false;
    }

    /* DIM_REQ with optional parameters */
    if (in->dim == 113 && in->has_dim_sub) {
        int val = in->dim_sub;
        if (val < 0 || val > 65535) return false;
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x34,
                      0x00, 0x1D, (uint8_t)(val >> 8), (uint8_t)(val & 0xFF));
        return true;
    }
    if (in->dim == 52) {
        if (in->has_dim_sub && in->has_dim_sub2 && in->val_count == 0) {
            if (in->dim_sub2 < 1 || in->dim_sub2 > 12) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                          0x50, 0x16, (uint8_t)in->dim_sub, (uint8_t)in->dim_sub2);
            return true;
        }
        if (in->has_dim_sub && !in->has_dim_sub2 && in->val_count == 1) {
            int m = 0;
            if (!tr_parse_int_range(in->values[0], 1, 12, &m)) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                          0x50, 0x16, (uint8_t)in->dim_sub, (uint8_t)m);
            return true;
        }
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x50, 0x16, 0x00, 0x00);
        return true;
    }
    if (in->dim == 55) {
        uint8_t y = in->has_dim_sub ? (uint8_t)in->dim_sub : 0x00;
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x50, 0x19, 0x00, y);
        return true;
    }
    if (in->dim == 56) {
        if (in->has_dim_sub && in->has_dim_sub2 && in->val_count == 0) {
            if (in->dim_sub2 < 1 || in->dim_sub2 > 12) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                          0x50, 0x10, (uint8_t)in->dim_sub, (uint8_t)in->dim_sub2);
            return true;
        }
        if (in->has_dim_sub && !in->has_dim_sub2 && in->val_count == 1) {
            int m = 0;
            if (!tr_parse_int_range(in->values[0], 1, 12, &m)) return false;
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                          0x50, 0x10, (uint8_t)in->dim_sub, (uint8_t)m);
            return true;
        }
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x50, 0x1A, 0x00, 0x00);
        return true;
    }
    if (in->dim == 57) {
        if (in->has_dim_sub) {
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                          0x50, 0x11, (uint8_t)in->dim_sub, 0x00);
            return true;
        }
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x50, 0x1B, 0x00, 0x00);
        return true;
    }
    if (in->dim == 58) {
        if (in->has_dim_sub) {
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                          0x50, 0x12, (uint8_t)in->dim_sub, 0x00);
            return true;
        }
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x50, 0x1C, 0x00, 0x00);
        return true;
    }
    if (in->dim == 59 && in->has_dim_sub) {
        int t = 0;
        if (in->has_dim_sub2 && in->val_count == 0) {
            if (in->dim_sub2 < 0 || in->dim_sub2 > 255) return false;
            t = in->dim_sub2;
        } else if (!in->has_dim_sub2 && in->val_count == 1) {
            if (!tr_parse_int_range(in->values[0], 0, 255, &t)) return false;
        } else {
            return false;
        }
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                      0x50, 0x13, (uint8_t)in->dim_sub, (uint8_t)t);
        return true;
    }
    if (in->dim == 72) {
        if (in->has_dim_sub && (in->dim_sub < 1 || in->dim_sub > 2)) return false;
        uint8_t tot = in->has_dim_sub ? (uint8_t)in->dim_sub : 0x00;
        uint8_t td  = in->has_dim_sub ? 0x04 : 0x01;
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x70, td, tot, 0x00);
        return true;
    }
    if (in->dim == 74) {
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x70, 0x02, 0x00, 0x00);
        return true;
    }
    if (in->dim == 75) {
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x70, 0x04, 0x00, 0x00);
        return true;
    }
    if (in->dim >= 250 && in->dim <= 263) {
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x10, 0x10, 0x00, 0x00);
        return true;
    }
    if (in->dim >= 270 && in->dim <= 279) {
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x10, 0x22, 0x00, 0x00);
        return true;
    }
    if (in->dim == 510) {
        int m = in->has_dim_sub ? in->dim_sub : 0;
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x50, 0x14, (uint8_t)m, 0x00);
        return true;
    }
    if (in->dim == 511) {
        int d = 0;
        if (!in->has_dim_sub || in->dim_sub < 1 || in->dim_sub > 12) return false;
        if (in->has_dim_sub2 && in->val_count == 0) {
            if (in->dim_sub2 < 1 || in->dim_sub2 > 31) return false;
            d = in->dim_sub2;
        } else if (!in->has_dim_sub2 && in->val_count == 1) {
            if (!tr_parse_int_range(in->values[0], 1, 31, &d)) return false;
        } else {
            return false;
        }
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                      0x50, 0x1A, (uint8_t)in->dim_sub, (uint8_t)d);
        return true;
    }
    if (in->dim >= 512 && in->dim <= 514) {
        if (!in->has_dim_sub || in->dim_sub < 1 || in->dim_sub > 12) return false;
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                      0x50, (uint8_t)(0x1B + (in->dim - 512)), (uint8_t)in->dim_sub, 0x00);
        return true;
    }
    if (in->dim == 517) {
        if (!in->has_dim_sub || in->dim_sub < 1 || in->dim_sub > 2) return false;
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                      0x50, (uint8_t)(5 + in->dim_sub), 0x00, 0x00);
        return true;
    }
    if (in->dim >= 401 && in->dim <= 428) {
        scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33, 0x7E,
                      (uint8_t)(0x11 + (in->dim - 401)), 0x00, 0x00);
        return true;
    }
    for (size_t i = 0; i < sizeof(k_energy_dims) / sizeof(k_energy_dims[0]); ++i) {
        if (k_energy_dims[i].dim == in->dim) {
            scs_build_ext(&out->frames[out->frame_count++], des1, des2, des3, 0x33,
                          k_energy_dims[i].fd, k_energy_dims[i].td, 0x00, 0x00);
            return true;
        }
    }
    return false;
}

static uint8_t sound_source_arg(int src) {
    /* Low nibbles 0,1,2,3,C,8,9,A,B,F match who22_rev_source() 1-to-1 */
    static const uint8_t map[11] = {0x30, 0x30, 0x31, 0x32, 0x33, 0x3C, 0x38, 0x39, 0x3A, 0x3B, 0x3F};
    if (src >= 1 && src <= 10) {
        return map[src];
    }
    return 0x30;
}

static bool parse_who22_where(const char *where, uint8_t *tp_out, uint8_t *mp_out, uint8_t *r_out) {
    int a = 0, b = 0, c = 0;
    if (strcmp(where, "3") == 0) {
        *tp_out = 0x0A; *mp_out = 0x00; *r_out = 0x00;
        return true;
    }
    if (strcmp(where, "6") == 0) {
        *tp_out = 0x0A; *mp_out = 0xF0; *r_out = 0x01;
        return true;
    }
    if (tr_parse_two_ints(where, '#', 0, 5, 0, 99, &a, &b)) {
        if (a == 1 && b == 1) { *tp_out = 0x09; *mp_out = 0xF0; *r_out = 0x00; return true; }
        if (a == 2) { *tp_out = 0x09; *mp_out = (uint8_t)b; *r_out = 0x0F; return true; }
        if (a == 4) { *tp_out = 0x0A; *mp_out = (uint8_t)b; *r_out = 0x01; return true; }
        if ((a == 0 || a == 5) && b == 1) { *tp_out = 0x0B; *mp_out = 0xF0; *r_out = 0x00; return true; }
    }
    if (tr_parse_three_ints(where, '#', 0, 5, 0, 99, 0, 15, &a, &b, &c)) {
        if (a == 3) { *tp_out = 0x09; *mp_out = (uint8_t)b; *r_out = (uint8_t)c; return true; }
        if ((a == 0 || a == 5) && b == 2) { *tp_out = 0x0B; *mp_out = (uint8_t)c; *r_out = 0x0F; return true; }
        if ((a == 0 || a == 5) && b == 4) { *tp_out = 0x0B; *mp_out = (uint8_t)c; *r_out = 0x01; return true; }
    }
    /* 5#3#A#P or 0#3#A#P */
    if ((strncmp(where, "5#3#", 4) == 0 || strncmp(where, "0#3#", 4) == 0) &&
        tr_parse_two_ints(where + 4, '#', 0, 99, 0, 15, &b, &c)) {
        *tp_out = 0x0B; *mp_out = (uint8_t)b; *r_out = (uint8_t)c;
        return true;
    }
    int num = 0;
    if (strcmp(where, "0") == 0) {
        *tp_out = 0x0B; *mp_out = 0x00; *r_out = 0x00;
        return true;
    }
    if (tr_parse_int_range(where, 1, 255, &num)) {
        *tp_out = 0x0A; *mp_out = (uint8_t)num; *r_out = 0x02;
        return true;
    }
    return false;
}

static bool who22_parse_what(const char *s, int *what_out, int params[4], int *param_count, bool *has_hash) {
    *what_out = -1;
    *param_count = 0;
    *has_hash = false;
    if (!s || s[0] == '\0') {
        return false;
    }
    const char *sep = strchr(s, '#');
    if (!sep) {
        return tr_parse_int_range(s, 0, 99, what_out);
    }
    *has_hash = true;
    char head[16];
    size_t hlen = (size_t)(sep - s);
    if (hlen == 0 || hlen >= sizeof(head)) {
        return false;
    }
    memcpy(head, s, hlen);
    head[hlen] = '\0';
    if (!tr_parse_int_range(head, 0, 99, what_out)) {
        return false;
    }
    const char *p = sep + 1;
    if (*p == '\0') {
        return true; /* e.g. "5#" or "55#" trailing hash = default step */
    }
    while (*p != '\0') {
        if (*param_count >= 4) {
            return false;
        }
        const char *next = strchr(p, '#');
        size_t tlen = next ? (size_t)(next - p) : strlen(p);
        if (tlen == 0) {
            if (!next) break;
            return false;
        }
        char tok[16];
        if (tlen >= sizeof(tok)) {
            return false;
        }
        memcpy(tok, p, tlen);
        tok[tlen] = '\0';
        int v = 0;
        if (!tr_parse_int_range(tok, 0, 99, &v)) {
            return false;
        }
        params[(*param_count)++] = v;
        if (!next) break;
        p = next + 1;
    }
    return true;
}

bool translate_who22(const own_frame_t *in, own_to_scs_result_t *out) {
    uint8_t tp = 0, mp = 0, r = 0;
    if (!parse_who22_where(in->where, &tp, &mp, &r)) {
        return false;
    }
    uint8_t d1 = (uint8_t)((tp == 0x0B) ? 0xD2 : ((tp == 0x09) ? 0xD1 : 0xD5));
    uint8_t lr = (uint8_t)(0x80 | (r & 0x0F));

    if (in->type == OWN_TYPE_STATUS_REQ) {
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x01), mp, lr, 0xFF);
        return true;
    }
    if (in->type == OWN_TYPE_DIM_REQ) {
        switch (in->dim) {
            case 1:  scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, lr, 0x00); return true;
            case 2:
            case 3:
            case 4:  scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x33, 0x07, 0x00, 0x00, 0x00); return true;
            case 5:  scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, lr, 0x8F); return true;
            case 6:  scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, lr, 0xA3); return true;
            case 7:  scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, lr, 0xE0); return true;
            case 8:  scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x0F), mp, lr, 0x00); return true;
            case 11: scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, lr, 0xC3); return true;
            case 12: scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, lr, 0x9F); return true;
            case 13: scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x33, 0x03, 0x00, 0x00, 0x00); return true;
            case 17: scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x33, 0x08, 0x00, 0x00, 0x00); return true;
            case 18:
            case 19:
            case 20: scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x33, 0x0C, 0x00, 0x00, 0x00); return true;
            case 21:
                if (in->has_dim_sub) {
                    if (in->dim_sub < 1 || in->dim_sub > 3) return false;
                    scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x33,
                                  (uint8_t)(0x08 + in->dim_sub), 0x00, 0x00, 0x00);
                    return true;
                }
                scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x33, 0x09, 0x00, 0x00, 0x00);
                scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x33, 0x0A, 0x00, 0x00, 0x00);
                scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x33, 0x0B, 0x00, 0x00, 0x00);
                return true;
            default: return false;
        }
    }
    if (in->type == OWN_TYPE_DIM_WRITE) {
        if (in->dim == 1 && in->val_count == 1) {
            int vol = 0;
            if (!tr_parse_int_range(in->values[0], 0, 31, &vol)) return false;
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x03), mp, lr, (uint8_t)vol);
            return true;
        }
        if ((in->dim == 2 || in->dim == 3 || in->dim == 4) && in->val_count == 1) {
            int val = 0;
            if (!tr_parse_int_range(in->values[0], 1, 63, &val)) return false;
            uint8_t b1 = (in->dim == 2) ? (uint8_t)val : 0xC0;
            uint8_t b2 = (in->dim == 3) ? (uint8_t)val : 0xC0;
            uint8_t b3 = (in->dim == 4) ? (uint8_t)val : 0xC0;
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x07, b1, b2, b3);
            return true;
        }
        if (in->dim == 5 && in->val_count == 2) {
            int mod = 0, freq = 0;
            if (!tr_parse_int_range(in->values[0], 1, 4, &mod) ||
                !tr_parse_int_range(in->values[1], 1, 999999, &freq)) return false;
            int code = ((freq - 87000) * 4) / 50 + 0x1B30;
            if (code < 0) code = 0;
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x02,
                          (uint8_t)(((mod - 1) << 4) | 0x0F), (uint8_t)(code >> 8), (uint8_t)(code & 0xFF));
            return true;
        }
        if (in->dim == 11 && in->val_count == 3) {
            int mod = 0, freq = 0, st = 0;
            if (!tr_parse_int_range(in->values[0], 1, 4, &mod) ||
                !tr_parse_int_range(in->values[1], 1, 999999, &freq) ||
                !tr_parse_int_range(in->values[2], 1, 15, &st)) return false;
            int code = ((freq - 87000) * 4) / 50 + 0x1B30;
            if (code < 0) code = 0;
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x02,
                          (uint8_t)(((mod - 1) << 4) | (st - 1)), (uint8_t)(code >> 8), (uint8_t)(code & 0xFF));
            return true;
        }
        if (in->dim == 12 && in->val_count == 2) {
            int st = 0, mm = 0;
            if (!tr_parse_int_range(in->values[0], 0, 1, &st) ||
                !tr_parse_int_range(in->values[1], 1, 11, &mm)) return false;
            uint8_t src_b = (uint8_t)(sound_source_arg((mm == 11) ? 10 : mm) & 0x0F);
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x01), mp, lr,
                          (uint8_t)((st ? 0x00 : 0x10) | src_b));
            return true;
        }
        if (in->dim == 17 && in->val_count == 1) {
            int bal = 0;
            if (!tr_parse_int_range(in->values[0], 1, 63, &bal)) return false;
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x08, (uint8_t)bal, 0x00, 0x00);
            return true;
        }
        if (in->dim == 18 && in->val_count == 1) {
            int lvl = 0;
            if (!tr_parse_int_range(in->values[0], 0, 10, &lvl)) return false;
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x0C, 0x35, (uint8_t)lvl, 0x00);
            return true;
        }
        if (in->dim == 19 && in->val_count == 1) {
            int preset = 0;
            if (!tr_parse_int_range(in->values[0], 2, 25, &preset)) return false;
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x0C, 0x33, 0x00, (uint8_t)preset);
            return true;
        }
        if (in->dim == 20 && in->val_count == 1) {
            int loud = 0;
            if (!tr_parse_int_range(in->values[0], 0, 1, &loud)) return false;
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x0C,
                          (uint8_t)(0x30 | (loud & 0x01)), 0x00, 0x80);
            return true;
        }
        if (in->dim == 21 && in->has_dim_sub && in->dim_sub >= 1 && in->dim_sub <= 3) {
            int b1 = 0, b2 = 0, b3 = 0xC0;
            if (in->dim_sub <= 2) {
                if (in->val_count != 3 ||
                    !tr_parse_int_range(in->values[0], 1, 63, &b1) ||
                    !tr_parse_int_range(in->values[1], 1, 63, &b2) ||
                    !tr_parse_int_range(in->values[2], 1, 63, &b3)) return false;
            } else {
                if (in->val_count != 2 ||
                    !tr_parse_int_range(in->values[0], 1, 63, &b1) ||
                    !tr_parse_int_range(in->values[1], 1, 63, &b2)) return false;
            }
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32,
                          (uint8_t)(0x08 + in->dim_sub), (uint8_t)b1, (uint8_t)b2, (uint8_t)b3);
            return true;
        }
        return false;
    }
    if (in->type != OWN_TYPE_CMD) {
        return false;
    }

    int what = 0, wparams[4] = {0}, wpc = 0;
    bool has_sub = false;
    if (!who22_parse_what(in->what, &what, wparams, &wpc, &has_sub)) {
        return false;
    }
    int sub = (wpc >= 1) ? wparams[0] : 1;

    if (what == 18) {
        if (wpc != 1 || sub < 1 || sub > 4) return false;
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x04), mp, lr,
                      (uint8_t)(0xFB + sub));
        return true;
    }
    if (what == 19 || what == 20) {
        if (wpc != 1 || sub < 1 || sub > 11) return false;
        uint8_t src_b = (uint8_t)(sound_source_arg((sub == 11) ? 10 : sub) & 0x0F);
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x07), mp, lr,
                      (uint8_t)(((what == 19) ? 0x10 : 0x00) | src_b));
        return true;
    }
    if (what == 21 || what == 22 || what == 23) {
        if (wpc == 2) {
            if (wparams[0] < 1 || wparams[0] > 11 || wparams[1] < 0 || wparams[1] > 15) return false;
            uint8_t src_b = (uint8_t)(sound_source_arg((wparams[0] == 11) ? 10 : wparams[0]) & 0x0F);
            uint8_t dlo = (what == 21) ? 0x08 : (what == 22 ? 0x09 : 0x0A);
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | dlo), mp, lr,
                          (uint8_t)((wparams[1] << 4) | src_b));
            return true;
        }
        if (what != 22) return false;
    }
    if (what == 24 || what == 25) {
        if (wpc != 1 || sub < 1 || sub > 27) return false;
        bool pressed = (what == 24);
        uint8_t arg_b = (sub <= 14)
                            ? (uint8_t)((pressed ? 0x80 : 0x00) | (sub - 1))
                            : (uint8_t)((pressed ? 0x90 : 0x10) | (sub - 15));
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x0B), mp, lr, arg_b);
        return true;
    }
    if (what >= 26 && what <= 29) {
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x0F), mp, lr,
                      (uint8_t)(0x10 | (what - 26)));
        return true;
    }
    if (what == 30) {
        if (wpc != 1 || sub < 0 || sub > 15) return false;
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x0F), mp, lr,
                      (uint8_t)(0x20 | sub));
        return true;
    }
    if (what == 44 || what == 45) {
        if (wpc != 2 || wparams[0] < 1 || wparams[0] > 8 || wparams[1] < 1 || wparams[1] > 63) return false;
        int band = wparams[0] - 1;
        uint8_t reg = (uint8_t)(0x09 + (band / 3));
        uint8_t v = (uint8_t)((wparams[1] & 0x3F) | ((what == 45) ? 0x80 : 0x40));
        uint8_t b0 = (band % 3 == 0) ? v : 0xC0;
        uint8_t b1 = (band % 3 == 1) ? v : 0xC0;
        uint8_t b2 = (band % 3 == 2) ? v : 0xC0;
        scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, reg, b0, b1, b2);
        return true;
    }
    if (what >= 46 && what <= 49) {
        if (wpc != 1 || sub < 1 || sub > 63) return false;
        scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x0C,
                      (uint8_t)(0x35 + (what - 46)), (uint8_t)sub, 0x00);
        return true;
    }
    if (what >= 50 && what <= 53) {
        if (wpc != 1 || sub < 1 || sub > 63) return false;
        uint8_t b0 = (what == 50 || what == 51) ? (uint8_t)sub : 0xC0;
        uint8_t b1 = (what == 52 || what == 53) ? (uint8_t)sub : 0xC0;
        scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x0D, b0, b1, 0xC0);
        return true;
    }
    if (what == 33) {
        if (wpc != 1 || sub < 0 || sub > 15) return false;
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x03), mp, lr,
                      (uint8_t)(0xD0 | (sub & 0x0F)));
        return true;
    }
    if (what >= 36 && what <= 43) {
        if (wpc != 1 || sub < 1 || sub > 63) return false;
        bool is_dec = (what == 37 || what == 39 || what == 41 || what == 43);
        uint8_t v = (uint8_t)((sub & 0x3F) | (is_dec ? 0x80 : 0x40));
        if (what == 36 || what == 37) {
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x07, 0xC0, 0xC0, v);
        } else if (what == 38 || what == 39) {
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x07, 0xC0, v, 0xC0);
        } else if (what == 40 || what == 41) {
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x07, v, 0xC0, 0xC0);
        } else {
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x08, v, 0x00, 0x00);
        }
        return true;
    }

    if (what == 31 || what == 32 || (what >= 55 && what <= 59)) {
        if (what == 31 || what == 32) {
            scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x35, 0x01,
                          (uint8_t)(what == 31 ? 0x41 : 0x42), 0x04, 0x00);
            return true;
        }
        if (what == 57 && (wpc != 1 || sub < 1 || sub > 25)) return false;
        uint8_t p_arg = (what == 55) ? 0xC1 : (what == 56 ? 0xC2 : (what == 58 ? 0xC3 : (what == 59 ? 0xC4 : (uint8_t)sub)));
        scs_build_ext(&out->frames[out->frame_count++], d1, mp, lr, 0x32, 0x0C, 0x33, 0x00, p_arg);
        return true;
    }

    if (what == 34 || what == 35) {
        if (what == 34) {
            int mm = (wpc >= 1) ? wparams[0] : 4;
            if (mm < 1 || mm > 11) return false;
            uint8_t src_b = (uint8_t)(sound_source_arg((mm == 11) ? 10 : mm) & 0x0F);
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x01), mp, lr, src_b);
            return true;
        }
        /* WHAT=35#<mm>#<area>#<sourceID>: turn ON amplifier to specific sourceID */
        int src_id = (wpc >= 3) ? wparams[2] : ((wpc >= 1) ? wparams[0] : 1);
        if (src_id < 1 || src_id > 10) return false;
        uint8_t src_b = (uint8_t)(sound_source_arg(src_id) & 0x0F);
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x02), mp, lr, src_b);
        return true;
    }

    uint8_t des_lo = 0x04, arg = 0x00;
    if ((what == 0 || what == 1 || what == 2 || what == 22)) {
        if (wpc >= 1 && (wparams[0] < 1 || wparams[0] > 11)) return false;
        sub = (wpc >= 1 && wparams[0] <= 10) ? wparams[0] : (wpc >= 1 ? 10 : 1);
    }
    if (what >= 3 && what <= 12 && (wpc == 1 && (sub < 1 || sub > 15))) {
        return false;
    }
    if (what == 17 && (sub < 1 || sub > 6)) {
        return false;
    }
    uint8_t src_byte = (uint8_t)(sound_source_arg(sub) & 0x0F);
    switch (what) {
        case 0:  des_lo = 0x01; arg = (uint8_t)(0x10 | src_byte); break; /* OFF */
        case 1:  des_lo = 0x01; arg = (uint8_t)(0x00 | src_byte); break; /* ON */
        case 2:
        case 22: des_lo = 0x02; arg = src_byte; break;                   /* Source select / sliding */
        case 3:  des_lo = 0x04; arg = (uint8_t)(0x00 | (sub & 0x0F)); break; /* Vol+ */
        case 4:  des_lo = 0x04; arg = (uint8_t)(0x10 | (sub & 0x0F)); break; /* Vol- */
        case 5:  des_lo = 0x04; arg = (uint8_t)(0x20 | ((has_sub && wpc >= 1) ? (sub & 0x0F) : 0)); break; /* Freq+ */
        case 6:  des_lo = 0x04; arg = (uint8_t)(0x30 | ((has_sub && wpc >= 1) ? (sub & 0x0F) : 0)); break; /* Freq- */
        case 9:  des_lo = 0x04; arg = (uint8_t)(0x40 | (sub & 0x0F)); break; /* Station+ */
        case 10: des_lo = 0x04; arg = (uint8_t)(0x50 | (sub & 0x0F)); break; /* Station- */
        case 11: des_lo = 0x04; arg = (uint8_t)(0x60 | ((has_sub && wpc >= 1) ? (sub & 0x0F) : 1)); break; /* Track+ */
        case 12: des_lo = 0x04; arg = (uint8_t)(0x70 | ((has_sub && wpc >= 1) ? (sub & 0x0F) : 1)); break; /* Track- */
        case 13: des_lo = 0x05; arg = 0x30; break; /* Standby */
        case 14: des_lo = 0x05; arg = 0x31; break; /* Pause */
        case 15: des_lo = 0x05; arg = 0x32; break; /* Stop */
        case 16: des_lo = 0x05; arg = 0x33; break; /* Menu */
        case 17: des_lo = 0x05; arg = (uint8_t)(0x33 + (sub <= 3 ? sub : (sub + 1))); break; /* Play */
        default: return false;
    }
    scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | des_lo), mp,
                  (uint8_t)(0x80 | (r & 0x0F)), arg);
    return true;
}

static void who25_emit(own_to_scs_result_t *out, bool has_bus, uint8_t bus,
                       uint8_t des, uint8_t loc, uint8_t cmd, uint8_t arg) {
    if (has_bus) {
        scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00, des, loc, cmd, arg);
    } else {
        scs_build_std(&out->frames[out->frame_count++], des, loc, cmd, arg);
    }
}

static uint8_t who25_dry_addr(int xx) {
    if (xx < 99) {
        return (uint8_t)(((xx / 10) << 4) | (xx % 10));
    }
    return (uint8_t)(xx + 0x36);
}

bool translate_who25(const own_frame_t *in, own_to_scs_result_t *out) {
    if (in->type != OWN_TYPE_CMD && in->type != OWN_TYPE_STATUS_REQ) {
        return false;
    }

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
        if (strlen(in->where) >= sizeof(base_where)) return false;
        memcpy(base_where, in->where, strlen(in->where) + 1);
    }

    uint8_t des = 0xB1, loc = 0;
    bool is_cen_plus = false;
    bool is_dry = false;
    int cen_obj = 0;
    if (base_where[0] == '1' && base_where[1] != '\0') {
        int obj = 0;
        if (!tr_parse_int_range(base_where + 1, 0, 255, &obj)) return false;
        des = 0xB1;
        loc = (uint8_t)obj;
    } else if (base_where[0] == '2' && base_where[1] != '\0') {
        int obj = 0;
        if (!tr_parse_int_range(base_where + 1, 0, 2047, &obj)) return false;
        des = 0xB2;
        loc = (uint8_t)(obj & 0xFF);
        cen_obj = obj;
        is_cen_plus = true;
    } else if (base_where[0] == '3' && base_where[1] != '\0') {
        int xx = 0;
        if (!tr_parse_int_range(base_where + 1, 0, 199, &xx)) return false;
        des = 0xB4;
        loc = who25_dry_addr(xx);
        is_dry = true;
    } else {
        int w = 0;
        if (!tr_parse_int_range(base_where, 0, 255, &w)) return false;
        des = 0xB1;
        loc = (uint8_t)w;
    }

    if (in->type == OWN_TYPE_STATUS_REQ) {
        if (!is_dry) return false;
        who25_emit(out, has_bus, bus, 0xB4, 0x00, 0x90, loc);
        return true;
    }

    int what = 0, btn = 0, step = 1;
    if (tr_parse_three_ints(in->what, '#', 11, 28, 0, 3, 1, 8, &what, &btn, &step)) {
        if (!is_cen_plus && !is_dry && (what == 13 || what == 14)) {
            uint8_t cmd = (what == 13) ? 0x95 : 0x96;
            who25_emit(out, has_bus, bus, des, loc, cmd,
                       (uint8_t)(((step - 1) << 4) | (btn & 0x0F)));
            return true;
        }
        return false;
    }
    if (tr_parse_two_ints(in->what, '#', 11, 32, 0, 255, &what, &btn)) {
        if (is_dry && (what == 31 || what == 32) && (btn == 0 || btn == 1)) {
            who25_emit(out, has_bus, bus, 0xB4, loc, (uint8_t)(0x91 + btn), (uint8_t)(what - 31));
            return true;
        }
        if (!is_cen_plus && !is_dry && what == 11 && btn >= 0 && btn <= 255) {
            who25_emit(out, has_bus, bus, des, loc, 0x93, (uint8_t)btn);
            return true;
        }
        if (is_cen_plus && what >= 21 && what <= 28 && btn >= 0 && btn <= 31) {
            uint8_t cmd = (uint8_t)(0x90 + (what - 21));
            uint8_t arg = (uint8_t)((btn & 0x1F) | ((cen_obj & 0x700) >> 3));
            who25_emit(out, has_bus, bus, des, loc, cmd, arg);
            return true;
        }
        return false;
    }
    if (!is_cen_plus && !is_dry && tr_parse_int_range(in->what, 11, 15, &what)) {
        uint8_t cmd = (uint8_t)(0x93 + (what - 11));
        who25_emit(out, has_bus, bus, des, loc, cmd, 0x00);
        return true;
    }
    return false;
}
