#include "tr_common.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* WHO=6 & WHO=8 shared Video Door Entry / Riser Bus helpers (MH202 bt_vct) */
static bool who6_8_parse_where(const char *w, uint8_t *dove, bool *has_bus, uint8_t *bus) {
    *dove = 0;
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
    if (tr_parse_int_range(base, 0, 255, &val)) {
        *dove = (uint8_t)val;
        return true;
    }
    if (tr_parse_int_range(base, 4000, 4255, &val)) {
        *dove = (uint8_t)(val - 4000);
        if (!*has_bus) {
            *has_bus = true;
            *bus = 2; /* 40xx riser address in bt_vct */
        }
        return true;
    }
    return false;
}

static bool who6_8_emit_std_or_bus(own_to_scs_result_t *out, uint8_t des, uint8_t dove,
                                    uint8_t cmd, uint8_t arg, bool has_bus, uint8_t bus) {
    if (out->frame_count >= SCS_MAX_FRAMES) {
        return false;
    }
    if (has_bus) {
        scs_build_ext(&out->frames[out->frame_count++], 0xEC, bus, 0x00, 0x00, des, dove, cmd, arg);
    } else {
        scs_build_std(&out->frames[out->frame_count++], des, dove, cmd, arg);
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
    if (extra > 0 && what != 31) {
        return false;
    }
    uint8_t dove = 0, bus = 0;
    bool has_bus = false;
    if (!who6_8_parse_where(in->where, &dove, &has_bus, &bus)) {
        return false;
    }
    switch (what) {
        case 0:
        case 31:
        case 32:
            return who6_8_emit_std_or_bus(out, 0x98, dove, 0x60, 0xA0, has_bus, bus) &&
                   who6_8_emit_std_or_bus(out, 0xA6, dove, 0x60, 0x00, has_bus, bus);
        case 1:
            return who6_8_emit_std_or_bus(out, 0x98, dove, 0x60, 0xA4, has_bus, bus);
        case 9:
            return who6_8_emit_std_or_bus(out, 0xB5, dove, 0x60, 0x88, has_bus, bus);
        case 10:
            return who6_8_emit_std_or_bus(out, 0x96, dove, 0x60, 0xA4, has_bus, bus);
        case 11:
            return who6_8_emit_std_or_bus(out, 0xBD, dove, 0x60, 0xA0, has_bus, bus);
        case 12:
            return who6_8_emit_std_or_bus(out, 0xBD, dove, 0x60, 0xA4, has_bus, bus);
        case 22:
            return who6_8_emit_std_or_bus(out, 0xB6, dove, 0x60, 0x01, has_bus, bus);
        case 23:
            return who6_8_emit_std_or_bus(out, 0x96, dove, 0x60, 0xA0, has_bus, bus);
        case 24:
            return who6_8_emit_std_or_bus(out, 0xB6, dove, 0x60, 0x00, has_bus, bus);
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
    uint8_t pe = 0, bus = 0;
    bool has_bus = false;
    if (!who6_8_parse_where(in->where, &pe, &has_bus, &bus)) {
        return false;
    }
    switch (what) {
        case 0:
        case 9:
            return who6_8_emit_std_or_bus(out, 0xB5, pe, 0x60, 0x88, has_bus, bus);
        case 1:
            return who6_8_emit_std_or_bus(out, 0x98, pe, 0x60, 0xA0, has_bus, bus);
        case 10:
            return who6_8_emit_std_or_bus(out, 0x96, pe, 0x60, 0xA4, has_bus, bus);
        case 11:
            return who6_8_emit_std_or_bus(out, 0xBD, pe, 0x60, 0xA0, has_bus, bus);
        case 12:
            return who6_8_emit_std_or_bus(out, 0xBD, pe, 0x60, 0xA4, has_bus, bus);
        case 22:
            return who6_8_emit_std_or_bus(out, 0xB6, pe, 0x60, 0x01, has_bus, bus);
        case 23:
            return who6_8_emit_std_or_bus(out, 0x96, pe, 0x60, 0xA0, has_bus, bus);
        case 24:
            return who6_8_emit_std_or_bus(out, 0xB6, pe, 0x60, 0x00, has_bus, bus);
        default:
            return false;
    }
}

/*
 * WHO=17 Scenario / Task Manager (WHO_17.pdf v1.0)
 * WHAT: 1=Start, 2=Stop, 3=Enable, 4=Disable; WHERE: 0 (General) or 1..300
 * Status reply: *17*[1-2]*<where>## followed by *17*[3-4]*<where>## and *#*1##.
 * Supports local stateful execution tracking, enable/disable gating, optional
 * bound OWN->SCS action dispatch on start/stop, and timed scene completion.
 */
typedef struct {
    bool defined;
    uint8_t run_state;      /* 1 = Started, 2 = Stopped */
    uint8_t enabled_state;  /* 3 = Enabled, 4 = Disabled */
    uint32_t run_count;
    unsigned int duration_sec;
    long long started_at_sec;
    char start_own[64];
    char stop_own[64];
} who17_scene_t;

static who17_scene_t s_who17_scenes[301];

static void who17_init_scene_if_needed(int id) {
    if (id < 1 || id > 300 || s_who17_scenes[id].defined) {
        return;
    }
    s_who17_scenes[id].defined = true;
    s_who17_scenes[id].run_state = 2;
    s_who17_scenes[id].enabled_state = 3;
}

static void who17_append_action_frames(const char *cmd_str, own_to_scs_result_t *out) {
    if (!cmd_str || cmd_str[0] == '\0' || !out) {
        return;
    }
    own_frame_t act_own;
    own_to_scs_result_t act_res;
    if (!own_parse_frame(cmd_str, &act_own) || act_own.who == 17) {
        return; /* guard against recursive WHO=17 loop */
    }
    if (own_to_scs(&act_own, &act_res) && !act_res.handled_locally) {
        for (size_t i = 0; i < act_res.frame_count && out->frame_count < SCS_MAX_FRAMES; ++i) {
            out->frames[out->frame_count++] = act_res.frames[i];
        }
    }
}

static bool who17_apply_what(int id, int what, own_to_scs_result_t *out) {
    who17_init_scene_if_needed(id);
    who17_scene_t *sc = &s_who17_scenes[id];
    switch (what) {
        case 1: /* Start Scene */
            if (sc->enabled_state == 4) {
                return false; /* Disabled scene cannot be started */
            }
            sc->run_state = 1;
            sc->run_count++;
            sc->started_at_sec = (long long)time(NULL);
            who17_append_action_frames(sc->start_own, out);
            return true;
        case 2: /* Stop Scene */
            sc->run_state = 2;
            sc->started_at_sec = 0;
            who17_append_action_frames(sc->stop_own, out);
            return true;
        case 3: /* Enable Scene */
            sc->enabled_state = 3;
            return true;
        case 4: /* Disable Scene */
            sc->enabled_state = 4;
            if (sc->run_state == 1) {
                sc->run_state = 2;
                sc->started_at_sec = 0;
                who17_append_action_frames(sc->stop_own, out);
            }
            return true;
        default:
            return false;
    }
}

static bool who17_append_str(char *buf, size_t cap, size_t *pos, const char *str) {
    size_t len = strlen(str);
    if (*pos + len >= cap) {
        return false;
    }
    memcpy(buf + *pos, str, len);
    *pos += len;
    buf[*pos] = '\0';
    return true;
}

void who17_reset(void) {
    memset(s_who17_scenes, 0, sizeof(s_who17_scenes));
}

bool who17_register_scene_action(int id, const char *start_own, const char *stop_own,
                                 unsigned int duration_sec) {
    if (id < 1 || id > 300) {
        return false;
    }
    who17_init_scene_if_needed(id);
    who17_scene_t *sc = &s_who17_scenes[id];
    sc->duration_sec = duration_sec;
    if (start_own && start_own[0] != '\0') {
        own_frame_t f;
        if (!own_parse_frame(start_own, &f) || f.who == 17 || strlen(start_own) >= sizeof(sc->start_own)) {
            return false;
        }
        snprintf(sc->start_own, sizeof(sc->start_own), "%s", start_own);
    } else {
        sc->start_own[0] = '\0';
    }
    if (stop_own && stop_own[0] != '\0') {
        own_frame_t f;
        if (!own_parse_frame(stop_own, &f) || f.who == 17 || strlen(stop_own) >= sizeof(sc->stop_own)) {
            return false;
        }
        snprintf(sc->stop_own, sizeof(sc->stop_own), "%s", stop_own);
    } else {
        sc->stop_own[0] = '\0';
    }
    return true;
}

size_t who17_tick(long long now_sec, scs_frame_t *out_frames, size_t max_frames,
                  char *out_events, size_t events_cap) {
    size_t fcnt = 0;
    size_t epos = 0;
    if (out_events && events_cap > 0) {
        out_events[0] = '\0';
    }
    for (int id = 1; id <= 300; ++id) {
        who17_scene_t *sc = &s_who17_scenes[id];
        if (!sc->defined || sc->run_state != 1 || sc->duration_sec == 0) {
            continue;
        }
        if (now_sec - sc->started_at_sec >= (long long)sc->duration_sec) {
            sc->run_state = 2;
            sc->started_at_sec = 0;
            if (sc->stop_own[0] != '\0' && out_frames && fcnt < max_frames) {
                own_frame_t act_own;
                own_to_scs_result_t act_res;
                if (own_parse_frame(sc->stop_own, &act_own) && act_own.who != 17 &&
                    own_to_scs(&act_own, &act_res) && !act_res.handled_locally) {
                    for (size_t i = 0; i < act_res.frame_count && fcnt < max_frames; ++i) {
                        out_frames[fcnt++] = act_res.frames[i];
                    }
                }
            }
            if (out_events && events_cap > 0) {
                char ev[32];
                snprintf(ev, sizeof(ev), "*17*2*%d##", id);
                (void)who17_append_str(out_events, events_cap, &epos, ev);
            }
        }
    }
    return fcnt;
}

bool translate_who17(const own_frame_t *in, own_to_scs_result_t *out) {
    int id = 0;
    if (!tr_parse_int_range(in->where, 0, 300, &id)) {
        return false;
    }

    if (in->type == OWN_TYPE_STATUS_REQ) {
        out->handled_locally = true;
        size_t rpos = 0;
        size_t epos = 0;
        out->local_reply[0] = '\0';
        out->local_event[0] = '\0';
        if (id == 0) {
            for (int i = 1; i <= 300; ++i) {
                if (!s_who17_scenes[i].defined) {
                    continue;
                }
                char pair[64];
                snprintf(pair, sizeof(pair), "*17*%u*%d##*17*%u*%d##",
                         (unsigned)s_who17_scenes[i].run_state, i,
                         (unsigned)s_who17_scenes[i].enabled_state, i);
                if (rpos + strlen(pair) + sizeof(OWN_ACK) >= sizeof(out->local_reply)) {
                    break;
                }
                who17_append_str(out->local_reply, sizeof(out->local_reply), &rpos, pair);
                (void)who17_append_str(out->local_event, sizeof(out->local_event), &epos, pair);
            }
            who17_append_str(out->local_reply, sizeof(out->local_reply), &rpos, OWN_ACK);
            return true;
        }
        uint8_t rstate = s_who17_scenes[id].defined ? s_who17_scenes[id].run_state : 2;
        uint8_t estate = s_who17_scenes[id].defined ? s_who17_scenes[id].enabled_state : 3;
        snprintf(out->local_reply, sizeof(out->local_reply), "*17*%u*%d##*17*%u*%d##%s",
                 (unsigned)rstate, id, (unsigned)estate, id, OWN_ACK);
        snprintf(out->local_event, sizeof(out->local_event), "*17*%u*%d##*17*%u*%d##",
                 (unsigned)rstate, id, (unsigned)estate, id);
        return true;
    }

    if (in->type == OWN_TYPE_CMD) {
        int what = 0;
        if (!tr_parse_int_range(in->what, 1, 4, &what)) {
            return false;
        }
        if (id == 0) {
            for (int i = 1; i <= 300; ++i) {
                if (s_who17_scenes[i].defined) {
                    (void)who17_apply_what(i, what, out);
                }
            }
        } else {
            if (!who17_apply_what(id, what, out)) {
                return false;
            }
        }
        out->handled_locally = true;
        snprintf(out->local_reply, sizeof(out->local_reply), "%s", OWN_ACK);
        snprintf(out->local_event, sizeof(out->local_event), "*17*%d*%d##", what, id);
        return true;
    }

    return false;
}
