#include "tr_common.h"

#include <stdio.h>
#include <string.h>

/* WHO=6 & WHO=8 shared Video Door Entry / Riser Bus helpers (3488/C300X/MH202 bt_vct)
 * 12-bit address encoding: addr12 = ((cmd & 0x0F) << 8) | loc
 *   0..3999    (0x000..0xF9F): Internal unit (PI)
 *   4000..4095 (0xFA0..0xFFF): External unit (PE), e.g. 4000 -> cmd=0x6F, loc=0xA0 */
static bool who6_8_parse_where(const char *w, uint16_t *addr12, bool *has_bus, uint8_t *bus) {
    *addr12 = 0;
    *has_bus = false;
    *bus = 0;
    if (!w || w[0] == '\0') {
        return true;
    }
    char base[64];
    const char *bus4 = strstr(w, "#4#");
    const char *hash2 = (!bus4) ? strchr(w, '#') : NULL;
    size_t blen = strlen(w);
    if (bus4) {
        blen = (size_t)(bus4 - w);
        int b = 0;
        if (!tr_parse_int_range(bus4 + 3, 1, 15, &b)) return false;
        *has_bus = true;
        *bus = (uint8_t)b;
    } else if (hash2) {
        blen = (size_t)(hash2 - w);
        int b = 0;
        if (!tr_parse_int_range(hash2 + 1, 1, 15, &b)) return false;
        *has_bus = true;
        *bus = (uint8_t)b;
    }
    if (blen == 0 || blen >= sizeof(base)) {
        return false;
    }
    memcpy(base, w, blen);
    base[blen] = '\0';
    int val = 0;
    if (tr_parse_int_range(base, 0, 4095, &val)) {
        *addr12 = (uint16_t)val;
        return true;
    }
    return false;
}

static bool who6_8_emit_std_or_bus(own_to_scs_result_t *out, uint8_t des, uint16_t addr12,
                                    uint8_t arg, bool has_bus, uint8_t bus) {
    if (out->frame_count >= SCS_MAX_FRAMES) {
        return false;
    }
    uint8_t loc = (uint8_t)(addr12 & 0xFFu);
    uint8_t cmd = (uint8_t)(0x60u | ((addr12 >> 8) & 0x0Fu));
    if (has_bus) {
        scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00, des, loc, cmd, arg);
    } else {
        scs_build_std(&out->frames[out->frame_count++], des, loc, cmd, arg);
    }
    return true;
}

static bool who6_8_parse_what(const char *s, int *base_what, int *extra_count) {
    *base_what = -1;
    *extra_count = 0;
    if (!s || s[0] == '\0') {
        return false;
    }
    const char *sep = strchr(s, '#');
    if (!sep) {
        return tr_parse_int_range(s, 0, 99, base_what);
    }
    char head[16];
    size_t hlen = (size_t)(sep - s);
    if (hlen == 0 || hlen >= sizeof(head)) {
        return false;
    }
    memcpy(head, s, hlen);
    head[hlen] = '\0';
    if (!tr_parse_int_range(head, 0, 99, base_what)) {
        return false;
    }
    const char *p = sep + 1;
    while (*p != '\0') {
        const char *next = strchr(p, '#');
        char tok[16];
        size_t tlen = next ? (size_t)(next - p) : strlen(p);
        int tmp = 0;
        if (tlen == 0 || tlen >= sizeof(tok)) {
            return false;
        }
        memcpy(tok, p, tlen);
        tok[tlen] = '\0';
        if (!tr_parse_int_range(tok, 0, 9999, &tmp)) {
            return false;
        }
        (*extra_count)++;
        if (!next) break;
        p = next + 1;
    }
    return *extra_count > 0;
}

/* WHO=6 Video Door Entry (extracted from MH202 bt_vct) */
bool translate_who6(const own_frame_t *in, own_to_scs_result_t *out) {
    if (in->type != OWN_TYPE_CMD) {
        return false;
    }
    int what = 0, extra = 0;
    if (!who6_8_parse_what(in->what, &what, &extra)) {
        return false;
    }
    if (extra > 0 && what != 31 && what != 32) {
        return false;
    }
    uint16_t dove = 0;
    uint8_t bus = 0;
    bool has_bus = false;
    if (!who6_8_parse_where(in->where, &dove, &has_bus, &bus)) {
        return false;
    }
    switch (what) {
        case 0:
        case 31:
        case 32:
            return who6_8_emit_std_or_bus(out, 0x98, dove, 0xA0, has_bus, bus) &&
                   who6_8_emit_std_or_bus(out, 0xA0, dove, 0x01, has_bus, bus);
        case 1:
            return who6_8_emit_std_or_bus(out, 0x98, dove, 0xA4, has_bus, bus);
        case 9:
            return who6_8_emit_std_or_bus(out, 0xB5, dove, 0x88, has_bus, bus);
        case 10:
            return who6_8_emit_std_or_bus(out, 0x96, dove, 0xA4, has_bus, bus);
        case 11:
            return who6_8_emit_std_or_bus(out, 0xBD, dove, 0xA0, has_bus, bus);
        case 12:
            return who6_8_emit_std_or_bus(out, 0xBD, dove, 0xA4, has_bus, bus);
        case 22:
            return who6_8_emit_std_or_bus(out, 0xB6, dove, 0x01, has_bus, bus);
        case 23:
            return who6_8_emit_std_or_bus(out, 0x96, dove, 0xA0, has_bus, bus);
        case 24:
            return who6_8_emit_std_or_bus(out, 0xB6, dove, 0x00, has_bus, bus);
        default:
            return false;
    }
}

/* WHO=16 Legacy Sound System L2/L3 (extracted from MH202 bt_difson) */
static bool parse_who16_where(const char *w, uint8_t *tp, uint8_t *mp, uint8_t *r,
                              bool *is_gen, bool *is_source, uint8_t *src_idx) {
    *is_gen = false;
    *is_source = false;
    *src_idx = 0;
    if (strcmp(w, "0") == 0) {
        *tp = 0x0B; *mp = 0x00; *r = 0x00;
        *is_gen = true;
        return true;
    }
    if (w[0] == '#') {
        int a = 0;
        if (!tr_parse_int_range(w + 1, 1, 9, &a)) return false;
        *tp = 0x0A; *mp = (uint8_t)a; *r = 0x01;
        return true;
    }
    int num = 0;
    if (!tr_parse_int_range(w, 11, 199, &num)) return false;
    if (num >= 11 && num <= 99) {
        *tp = 0x09; *mp = (uint8_t)(num % 10); *r = (uint8_t)(num / 10);
        return true;
    }
    if (num >= 101 && num <= 109) {
        *tp = 0x0A; *mp = 0x0F; *r = 0x01;
        *is_source = true;
        *src_idx = (uint8_t)(num - 100);
        return true;
    }
    if (num >= 111 && num <= 199) {
        *tp = 0x09; *mp = 0x0F; *r = (uint8_t)(num % 10);
        *is_source = true;
        *src_idx = (uint8_t)(num % 10);
        return true;
    }
    return false;
}

bool translate_who16(const own_frame_t *in, own_to_scs_result_t *out) {
    if (in->type == OWN_TYPE_DIM_REQ && strcmp(in->where, "1000") == 0 && in->dim == 11) {
        scs_build_ext(&out->frames[out->frame_count++], 0xD1, 0x00, 0xF8, 0x33, 0x03, 0x01, 0x00, 0x00);
        return true;
    }

    uint8_t tp = 0, mp = 0, r = 0, src_idx = 0;
    bool is_gen = false, is_src = false;
    if (!parse_who16_where(in->where, &tp, &mp, &r, &is_gen, &is_src, &src_idx)) {
        return false;
    }
    uint8_t cmd_byte = (uint8_t)(0x80 | (r & 0x0F));

    if (in->type == OWN_TYPE_DIM_REQ) {
        if (in->dim == 1) {
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, cmd_byte, 0x00);
            return true;
        }
        if (in->dim == 5) {
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, cmd_byte, 0x8F);
            return true;
        }
        if (in->dim == 6 && is_src) {
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, cmd_byte, 0xA3);
            return true;
        }
        if (in->dim == 7 && is_src) {
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x05), mp, cmd_byte, 0xC3);
            return true;
        }
        if (in->dim == 8 && is_src && tp == 0x09) {
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, src_idx, 0xF8, 0x35, 0x01, 0x40, 0x04, 0x00);
            return true;
        }
        return false;
    }

    if (in->type == OWN_TYPE_DIM_WRITE) {
        if (in->dim == 1 && in->val_count == 1) {
            int vol = 0;
            if (!tr_parse_int_range(in->values[0], 0, 31, &vol)) return false;
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x03), mp, cmd_byte, (uint8_t)vol);
            return true;
        }
        if (in->dim == 6 && is_src && tp == 0x09 && in->val_count == 1) {
            int freq = 0;
            if (!tr_parse_int_range(in->values[0], 87500, 108000, &freq)) return false;
            int code = ((freq - 87000) * 4) / 50 + 0x1B30;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, src_idx, 0xF8, 0x32, 0x02, 0x0F,
                          (uint8_t)(code >> 8), (uint8_t)(code & 0xFF));
            return true;
        }
        if ((in->dim == 7 || in->dim == 10) && is_src && in->val_count == 1) {
            int st = 0;
            if (!tr_parse_int_range(in->values[0], 0, 5, &st)) return false;
            uint8_t arg = (uint8_t)((in->dim == 7 ? 0xC0 : 0xD0) | (st & 0x0F));
            scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x03), mp, cmd_byte, arg);
            return true;
        }
        if (in->dim == 9 && is_src && tp == 0x09 && in->val_count == 2) {
            int freq = 0, st = 0;
            if (!tr_parse_int_range(in->values[0], 87500, 108000, &freq) ||
                !tr_parse_int_range(in->values[1], 1, 5, &st)) return false;
            int code = ((freq - 87000) * 4) / 50 + 0x1B30;
            scs_build_ext(&out->frames[out->frame_count++], 0xD1, src_idx, 0xF8, 0x32, 0x02,
                          (uint8_t)(st - 1), (uint8_t)(code >> 8), (uint8_t)(code & 0xFF));
            return true;
        }
        return false;
    }

    if (in->type != OWN_TYPE_CMD) {
        return false;
    }
    int what = 0;
    if (!tr_parse_int_range(in->what, 0, 6199, &what)) {
        return false;
    }
    if (what == 0 || what == 3 || what == 13 || what == 23) {
        if (what == 23 && is_src) {
            uint8_t d = (tp == 0x0A) ? 0xA1 : 0x91;
            uint8_t l = (tp == 0x0A) ? 0x0F : mp;
            uint8_t c = (tp == 0x0A) ? 0x81 : 0x8F;
            scs_build_std(&out->frames[out->frame_count++], d, l, c, 0x03);
            return true;
        }
        uint8_t arg = (what == 0) ? 0x13 : 0x03;
        if (is_gen && (what == 3 || what == 13)) {
            if (what == 3) {
                scs_build_std(&out->frames[out->frame_count++], 0x90, 0x01, 0x8F, 0x03);
            }
            scs_build_std(&out->frames[out->frame_count++], 0xB0 | (what == 13 ? 0x01 : 0x00), 0x00, 0x80, 0x03);
            return true;
        }
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x01), mp, cmd_byte, arg);
        return true;
    }
    if (what == 30 || what == 40) {
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x07), mp, cmd_byte,
                      (uint8_t)(what == 30 ? 0x10 : 0x00));
        return true;
    }
    if (what == 53 && is_src && tp == 0x0A) {
        scs_build_std(&out->frames[out->frame_count++], 0x90, 0x01, 0x8F, (uint8_t)((src_idx << 4) | 0x03));
        return true;
    }
    if ((what == 101 || what == 102) && is_src && tp == 0x09) {
        scs_build_ext(&out->frames[out->frame_count++], 0xD1, src_idx, 0xF8, 0x35, 0x01,
                      (uint8_t)(what == 101 ? 0x41 : 0x42), 0x04, 0x00);
        return true;
    }
    /* Native bt_difson Freq+/- (5001..5016 / 5101..5116) & Station+/- (6001..6015 / 6101..6115) */
    if ((what >= 5001 && what <= 5016) || (what >= 5101 && what <= 5116)) {
        if (!is_src || tp != 0x09) return false;
        int base = what / 100;
        int step = what % 100;
        if (step < 1 || step > 16) return false;
        uint8_t hi = (base == 50) ? 0xA0 : 0xB0;
        scs_build_std(&out->frames[out->frame_count++], 0x94, src_idx, 0x8F,
                      (uint8_t)(hi | ((step - 1) & 0x0F)));
        return true;
    }
    if ((what >= 6001 && what <= 6015) || (what >= 6101 && what <= 6115)) {
        if (!is_src || tp != 0x09) return false;
        int base = what / 100;
        int step = what % 100;
        if (step < 1 || step > 15) return false;
        uint8_t hi = (base == 60) ? 0xC0 : 0xD0;
        scs_build_std(&out->frames[out->frame_count++], 0xB4, mp, cmd_byte,
                      (uint8_t)(hi | (step & 0x0F)));
        return true;
    }
    if (what >= 1001 && what <= 1615) {
        int base = what / 100;
        int step = what % 100;
        if (step < 1 || step > 15) return false;
        uint8_t hi = 0;
        switch (base) {
            case 10: hi = 0x00; break; /* Vol+ */
            case 11: hi = 0x10; break; /* Vol- */
            case 12: hi = 0x20; break; /* Freq+ */
            case 13: hi = 0x30; break; /* Freq- */
            case 14: hi = 0x40; break; /* Station+ */
            case 15: hi = 0x60; break; /* Track+ */
            case 16: hi = 0x70; break; /* Track- */
            default: return false;
        }
        scs_build_std(&out->frames[out->frame_count++], (uint8_t)((tp << 4) | 0x04), mp, cmd_byte,
                      (uint8_t)(hi | (step & 0x0F)));
        return true;
    }
    return false;
}

/* WHO=8 Video Door Entry / Telephony Call Control (MH202 bt_vct compatibility) */
bool translate_who8(const own_frame_t *in, own_to_scs_result_t *out) {
    if (in->type != OWN_TYPE_CMD) {
        return false;
    }
    int what = 0, extra = 0;
    if (!who6_8_parse_what(in->what, &what, &extra)) {
        return false;
    }
    if (extra > 0 && what != 1 && what != 9) {
        return false;
    }
    uint16_t pe = 0;
    uint8_t bus = 0;
    bool has_bus = false;
    if (!who6_8_parse_where(in->where, &pe, &has_bus, &bus)) {
        return false;
    }
    switch (what) {
        case 0:
        case 9:
            return who6_8_emit_std_or_bus(out, 0xB5, pe, 0x88, has_bus, bus);
        case 1:
            return who6_8_emit_std_or_bus(out, 0x98, pe, 0xA0, has_bus, bus) &&
                   who6_8_emit_std_or_bus(out, 0xA0, pe, 0x01, has_bus, bus);
        case 10:
        case 19:
            return who6_8_emit_std_or_bus(out, 0x96, pe, 0xA4, has_bus, bus);
        case 11:
            return who6_8_emit_std_or_bus(out, 0xBD, pe, 0xA0, has_bus, bus);
        case 12:
        case 21:
            return who6_8_emit_std_or_bus(out, 0xBD, pe, 0xA4, has_bus, bus);
        case 22:
            return who6_8_emit_std_or_bus(out, 0xBD, pe, 0xA0, has_bus, bus);
        case 20:
        case 23:
            return who6_8_emit_std_or_bus(out, 0x96, pe, 0xA0, has_bus, bus);
        case 24:
            return who6_8_emit_std_or_bus(out, 0xB6, pe, 0x00, has_bus, bus);
        default:
            return false;
    }
}
