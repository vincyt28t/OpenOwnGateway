#include "tr_common.h"

#include <stdio.h>
#include <string.h>

static bool format_who22_where(uint8_t tp, uint8_t mp, uint8_t r, char *out, size_t cap) {
    if (tp == 0x0A && mp == 0x00 && r == 0x00) {
        snprintf(out, cap, "3");
        return true;
    }
    if (tp == 0x0A && mp == 0xF0 && r == 0x01) {
        snprintf(out, cap, "6");
        return true;
    }
    if (tp == 0x0A && r == 0x01) {
        snprintf(out, cap, "4#%u", (unsigned)mp);
        return true;
    }
    if (tp == 0x0A && r == 0x02) {
        snprintf(out, cap, "%u", (unsigned)mp);
        return true;
    }
    if (tp == 0x09 && mp == 0x00 && r == 0x00) {
        snprintf(out, cap, "1#1");
        return true;
    }
    if (tp == 0x09 && r == 0x0F) {
        snprintf(out, cap, "2#%u", (unsigned)mp);
        return true;
    }
    if (tp == 0x09) {
        snprintf(out, cap, "3#%u#%u", (unsigned)mp, (unsigned)r);
        return true;
    }
    if (tp == 0x0B && mp == 0x00 && r == 0x00) {
        snprintf(out, cap, "5#1");
        return true;
    }
    if (tp == 0x0B && r == 0x0F) {
        snprintf(out, cap, "5#2#%u", (unsigned)mp);
        return true;
    }
    if (tp == 0x0B && r == 0x01) {
        snprintf(out, cap, "5#4#%u", (unsigned)mp);
        return true;
    }
    if (tp == 0x0B) {
        snprintf(out, cap, "5#3#%u#%u", (unsigned)mp, (unsigned)r);
        return true;
    }
    return false;
}

static int who22_rev_source(uint8_t src_nibble) {
    switch (src_nibble & 0x0F) {
        case 0x00: return 1;
        case 0x01: return 2;
        case 0x02: return 3;
        case 0x03: return 4;
        case 0x0C: return 5;
        case 0x08: return 6;
        case 0x09: return 7;
        case 0x0A: return 8;
        case 0x0B: return 9;
        case 0x0F: return 10;
        default:   return -1;
    }
}

static void format_who12_area(uint8_t area, char *out, size_t cap) {
    if (area == 0x00) {
        snprintf(out, cap, "00");
    } else if (area == 0x0A) {
        snprintf(out, cap, "100");
    } else {
        snprintf(out, cap, "%u", (unsigned)area);
    }
}

bool tr_rx_who1_who2_arg(uint8_t arg, const char *where, const char *bus_sfx,
                         char *out_own, size_t out_cap) {
    const char *pfx = (bus_sfx == NULL || bus_sfx[0] != '\0') ? "1000#" : "";
    const char *sfx = bus_sfx ? bus_sfx : "";
    if (arg == 0x00) {
        snprintf(out_own, out_cap, "*1*%s1*%s%s##", pfx, where, sfx);
        return true;
    }
    if (arg == 0x01) {
        snprintf(out_own, out_cap, "*1*%s0*%s%s##", pfx, where, sfx);
        return true;
    }
    if (arg == 0x02 || ((arg == 0x03 || arg == 0x04) && sfx[0] == '\0') || arg == 0x05) {
        snprintf(out_own, out_cap, "*1*%s255*%s%s##", pfx, where, sfx);
        return true;
    }
    if ((arg == 0x03 || arg == 0x04) && sfx[0] != '\0') {
        snprintf(out_own, out_cap, "*1*%s%d*%s%s##", pfx, (arg == 0x03) ? 30 : 31, where, sfx);
        return true;
    }
    if (arg == 0x0E) {
        snprintf(out_own, out_cap, "*1*%s19*%s%s##", pfx, where, sfx);
        return true;
    }
    if ((arg & 0x0F) == 0x0D && (arg >> 4) <= 9) {
        snprintf(out_own, out_cap, "*1*%s%u*%s%s##", pfx, (unsigned)((arg >> 4) + 1), where, sfx);
        return true;
    }
    if ((arg & 0x0F) == 0x06 && (arg >> 4) >= 1 && (arg >> 4) <= 8) {
        snprintf(out_own, out_cap, "*1*1000#%u*%s%s##", (unsigned)((arg >> 4) + 10), where, sfx);
        return true;
    }
    if ((arg & 0x0F) == 0x06 && (arg >> 4) >= 9) {
        snprintf(out_own, out_cap, "*1*1000#50#%u*%s%s##", (unsigned)(arg >> 4), where, sfx);
        return true;
    }
    if ((arg & 0x0F) == 0x0B && (arg >> 4) <= 9) {
        snprintf(out_own, out_cap, "*1*%s%u*%s%s##", pfx, (unsigned)((arg >> 4) + 20), where, sfx);
        return true;
    }
    if (arg == 0xFB) {
        snprintf(out_own, out_cap, "*1*1000#35*%s%s##", where, sfx);
        return true;
    }
    if (arg == 0x08 || arg == 0x09 || arg == 0x0A) {
        int what = (arg == 0x0A) ? 0 : ((arg == 0x08) ? 1 : 2);
        snprintf(out_own, out_cap, "*2*%s%d*%s%s##", pfx, what, where, sfx);
        return true;
    }
    return false;
}

static bool tr_rx_who0_cmd(uint8_t des, uint8_t loc, uint8_t cmd, uint8_t arg, const char *bus_sfx,
                           char *out_own, size_t out_cap) {
    const char *sfx = bus_sfx ? bus_sfx : "";
    char where[16];
    if (des == 0xB8 && cmd == 0x17) {
        tr_format_scs_addr(loc, where, sizeof(where));
        snprintf(out_own, out_cap, "*0*%u*%s%s##", (unsigned)arg, where, sfx);
        return true;
    }
    if (loc == 0x00 && cmd == 0x14 && arg >= 1 && arg <= 32) {
        tr_format_scs_addr(des, where, sizeof(where));
        snprintf(out_own, out_cap, "*0*%u*%s%s##", (unsigned)arg, where, sfx);
        return true;
    }
    if (cmd == 0x1C && (des == 0xB8 || loc == 0x00 || sfx[0] != '\0')) {
        uint8_t addr = (des == 0xB8) ? loc : ((loc == 0x00) ? des : loc);
        tr_format_scs_addr(addr, where, sizeof(where));
        if (arg == 0x00) {
            snprintf(out_own, out_cap, "*0*42*%s%s##", where, sfx);
            return true;
        }
        if (arg == 0xFF) {
            snprintf(out_own, out_cap, "*0*43*%s%s##", where, sfx);
            return true;
        }
        if (arg == 0xE0) {
            snprintf(out_own, out_cap, "*0*44*%s%s##", where, sfx);
            return true;
        }
        if (arg >= 0x21 && arg <= 0x3F) {
            snprintf(out_own, out_cap, "*0*42#%u*%s%s##", (unsigned)(arg - 0x20), where, sfx);
            return true;
        }
        if (arg == 0x40) {
            snprintf(out_own, out_cap, "*0*40*%s%s##", where, sfx);
            return true;
        }
        if (arg >= 0x41 && arg <= 0x5F) {
            snprintf(out_own, out_cap, "*0*40#%u*%s%s##", (unsigned)(arg - 0x40), where, sfx);
            return true;
        }
        if (arg == 0x60) {
            snprintf(out_own, out_cap, "*0*41*%s%s##", where, sfx);
            return true;
        }
        if (arg >= 0x61 && arg <= 0x7F) {
            snprintf(out_own, out_cap, "*0*41#%u*%s%s##", (unsigned)(arg - 0x60), where, sfx);
            return true;
        }
        if (arg == 0xA0) {
            snprintf(out_own, out_cap, "*0*46*%s%s##", where, sfx);
            return true;
        }
        if (arg >= 0xA1 && arg <= 0xBF) {
            snprintf(out_own, out_cap, "*0*46#%u*%s%s##", (unsigned)(arg - 0xA0), where, sfx);
            return true;
        }
        if (arg >= 0xC0 && arg <= 0xDF) {
            snprintf(out_own, out_cap, "*0*45*%s%s##", where, sfx);
            return true;
        }
    }
    return false;
}

void format_energy_where(uint8_t des2, uint8_t des3, char *out, size_t cap) {
    int hi = (des3 >> 4) & 0x0F;
    int addr = (hi << 8) | des2;
    if (addr >= 0x80 && addr < 0x90) {
        snprintf(out, cap, "3%d", addr - 0x80);
    } else if (addr >= 0x90 && addr < 0xA0) {
        snprintf(out, cap, "4%d", addr - 0x90);
    } else if (addr >= 0xA0 && addr < 0x1A0 && (addr < 0xE0 || addr > 0xE9)) {
        snprintf(out, cap, "5%d", addr - 0xA0);
    } else if (addr >= 0xE0 && addr <= 0xE9) {
        snprintf(out, cap, "7%d", addr - 0xE0);
    } else if (addr >= 0x1A0 && addr < 0x1B0) {
        snprintf(out, cap, "6%d", addr - 0x1A0);
    } else if (addr >= 0x1B0 && addr < 0x330) {
        int off = addr - 0x1B0;
        snprintf(out, cap, "7%d#%d", off & 0x3F, off >> 6);
    } else if (addr >= 0x330 && addr < 0x430) {
        snprintf(out, cap, "91%d", (addr - 0x330) + 1);
    } else if (addr >= 0x430 && addr < 0x530) {
        snprintf(out, cap, "8%d", addr - 0x430);
    } else {
        snprintf(out, cap, "%u", (unsigned)des2);
    }
}

static bool tr_rx_who6_vct(uint8_t des, uint8_t loc, uint8_t arg, const char *bus_sfx,
                           char *out_own, size_t out_cap) {
    const char *sfx = bus_sfx ? bus_sfx : "";
    if (des == 0xB6) {
        snprintf(out_own, out_cap, "*6*%d*%u%s##", (arg & 0x01) ? 22 : 24, (unsigned)loc, sfx);
        return true;
    }
    if (des == 0x96 && (arg == 0xA4 || arg == 0xA0)) {
        snprintf(out_own, out_cap, "*6*%d*%u%s##", (arg == 0xA4) ? 10 : 23, (unsigned)loc, sfx);
        return true;
    }
    if (des == 0xBD && (arg == 0xA4 || arg == 0xA0)) {
        snprintf(out_own, out_cap, "*6*%d*%u%s##", (arg == 0xA4) ? 12 : 11, (unsigned)loc, sfx);
        return true;
    }
    if (des == 0x98 && (arg == 0xA0 || arg == 0xA4)) {
        snprintf(out_own, out_cap, "*6*%d*%u%s##", (arg == 0xA0) ? 0 : 1, (unsigned)loc, sfx);
        return true;
    }
    if (des == 0xA6) {
        snprintf(out_own, out_cap, "*6*31*%u%s##", (unsigned)loc, sfx);
        return true;
    }
    if (des == 0xB5 && arg == 0x88) {
        snprintf(out_own, out_cap, "*6*9*%u%s##", (unsigned)loc, sfx);
        return true;
    }
    return false;
}

static bool tr_rx_who15_cen(uint8_t loc, uint8_t cmd, uint8_t arg, const char *bus_sfx,
                            char *out_own, size_t out_cap) {
    char where[16];
    const char *sfx = bus_sfx ? bus_sfx : "";
    tr_format_scs_addr(loc, where, sizeof(where));
    if (cmd == 0x14) {
        snprintf(out_own, out_cap, "*15*%02u*%s%s##", (unsigned)arg, where, sfx);
        return true;
    }
    if (cmd == 0x10 || cmd == 0x11) {
        uint8_t mode = (uint8_t)(arg >> 5);
        uint8_t btn = (uint8_t)(arg & 0x1F);
        if (cmd == 0x10 && mode == 0) {
            snprintf(out_own, out_cap, "*15*%02u*%s%s##", (unsigned)btn, where, sfx);
            return true;
        }
        if (mode <= 3) {
            snprintf(out_own, out_cap, "*15*%02u#%u*%s%s##", (unsigned)btn, (unsigned)mode, where, sfx);
            return true;
        }
    }
    return false;
}

bool scs_std_to_own(const scs_frame_t *in, char *out_own, size_t out_cap) {
    uint8_t des = in->bytes[1];
    uint8_t loc = in->bytes[2];
    uint8_t cmd = in->bytes[3];
    uint8_t arg = in->bytes[4];
    char where[12];

    if (des == 0xB8 && cmd == 0x12) {
        tr_format_scs_addr(loc, where, sizeof(where));
        return tr_rx_who1_who2_arg(arg, where, "", out_own, out_cap);
    }
    if (des == 0xB1 && loc == 0x00 && cmd == 0x12) {
        return tr_rx_who1_who2_arg(arg, "0", NULL, out_own, out_cap);
    }
    if (des == 0xB3 && cmd == 0x12) {
        format_who12_area(loc, where, sizeof(where));
        return tr_rx_who1_who2_arg(arg, where, NULL, out_own, out_cap);
    }
    if (des == 0xB5 && cmd == 0x12) {
        snprintf(where, sizeof(where), "#%u", (unsigned)loc);
        return tr_rx_who1_who2_arg(arg, where, NULL, out_own, out_cap);
    }
    if (loc == 0x00 && cmd == 0x12 && des != 0x9B &&
        des != 0xB1 && des != 0xB3 && des != 0xB5 && des != 0xB8) {
        tr_format_scs_addr(des, where, sizeof(where));
        return tr_rx_who1_who2_arg(arg, where, NULL, out_own, out_cap);
    }
    if ((cmd == 0x10 || cmd == 0x11) && arg == 0x00) {
        if (des == 0xB8) {
            tr_format_scs_addr(loc, where, sizeof(where));
            snprintf(out_own, out_cap, "*14*%d*%s##", (cmd == 0x10) ? 1 : 0, where);
            return true;
        }
        if (loc == 0x00 && des != 0x9B && des != 0xB1 && des != 0xB3 && des != 0xB5) {
            tr_format_scs_addr(des, where, sizeof(where));
            snprintf(out_own, out_cap, "*14*%d*%s##", (cmd == 0x10) ? 1 : 0, where);
            return true;
        }
    }
    if (cmd == 0x15 && arg == 0x00) {
        if (des == 0xB1 && loc == 0x00) {
            snprintf(out_own, out_cap, "*#1*0##");
            return true;
        }
        if (des == 0xB3) {
            format_who12_area(loc, where, sizeof(where));
            snprintf(out_own, out_cap, "*#1*%s##", where);
            return true;
        }
        if (des == 0xB5) {
            snprintf(out_own, out_cap, "*#1*#%u##", (unsigned)loc);
            return true;
        }
        if (des == 0xB8) {
            tr_format_scs_addr(loc, where, sizeof(where));
            snprintf(out_own, out_cap, "*#1*%s##", where);
            return true;
        }
        if (loc == 0x00) {
            tr_format_scs_addr(des, where, sizeof(where));
            snprintf(out_own, out_cap, "*#1*%s##", where);
            return true;
        }
    }

    if (des == 0xB0 && loc == 0x00 && cmd == 0x99) {
        snprintf(out_own, out_cap, "*1000*%u*0##", (unsigned)arg);
        return true;
    }
    if (tr_rx_who0_cmd(des, loc, cmd, arg, "", out_own, out_cap)) {
        return true;
    }

    /* CEN WHO=15: preserves 4-digit A/PL (e.g. 0x5C -> "0512") */
    if (des == 0xCD && tr_rx_who15_cen(loc, cmd, arg, "", out_own, out_cap)) {
        return true;
    }

    /* WHO=22 B8 <loc> 81..8F <arg> -> *22*21#<1+(arg&0x0F)>#<arg>>4>*5#<2|3#slot>#<loc>## */
    if (des == 0xB8 && cmd >= 0x81 && cmd <= 0x8F) {
        int a1 = 1 + (int)(arg & 0x0F);
        int a2 = (int)(arg >> 4);
        if (cmd == 0x8F) {
            snprintf(out_own, out_cap, "*22*21#%d#%d*5#2#%u##", a1, a2, (unsigned)loc);
        } else {
            snprintf(out_own, out_cap, "*22*21#%d#%d*5#3#%u#%u##",
                     a1, a2, (unsigned)(cmd & 0x0F), (unsigned)loc);
        }
        return true;
    }

    /* Auxiliary WHO=9 */
    if ((des & 0xF0) == 0xB0 && (cmd == 0x9A || cmd == 0x9B || cmd == 0x9C)) {
        uint8_t sub = (uint8_t)(arg & 0x0F);
        uint8_t unit = (uint8_t)(arg >> 4);
        for (size_t i = 0; i < sizeof(k_aux_map) / sizeof(k_aux_map[0]); ++i) {
            if (k_aux_map[i].cmd == cmd && k_aux_map[i].sub == sub) {
                snprintf(out_own, out_cap, "*9*%u*%u##", (unsigned)k_aux_map[i].what, (unsigned)unit);
                return true;
            }
        }
    }

    /* Load control WHO=3 */
    if (des == 0x9B && cmd == 0x12) {
        int what = -1;
        if (arg == 0x01) what = 0;
        else if (arg == 0x00) what = 1;
        else if (arg == 0x02) what = 2;
        else if (arg == 0x03) what = 3;
        else return false;
        snprintf(out_own, out_cap, "*3*%d*%u##", what, (unsigned)loc);
        return true;
    }

    /* OPN_OpenScsPptTr: B1 <SCE> 90/91/92 00 -> *1001*15/16/17#1<SCE>*0## */
    if (des == 0xB1 && arg == 0x00 && cmd >= 0x90 && cmd <= 0x92) {
        int what = (cmd == 0x90) ? 15 : ((cmd == 0x91) ? 16 : 17);
        snprintf(out_own, out_cap, "*1001*%d#1%02u*0##", what, (unsigned)loc);
        return true;
    }

    /* CEN+ WHO=25: distinguishes 21..26 (0x90..0x95 on 0xB2) & 11..15 (0x93..0x97 on 0xB1) */
    if (des == 0xB2 && cmd >= 0x90 && cmd <= 0x97) {
        int what = 21 + (int)(cmd - 0x90);
        uint8_t btn = (uint8_t)(arg & 0x1F);
        unsigned addr = (unsigned)loc + ((arg & 0x20) ? 256u : 0u);
        snprintf(out_own, out_cap, "*25*%d#%u*2%u##", what, (unsigned)btn, addr);
        return true;
    }
    if (des == 0xB1 && cmd >= 0x93 && cmd <= 0x97) {
        int what = 11 + (int)(cmd - 0x93);
        if (what == 13 || what == 14) {
            snprintf(out_own, out_cap, "*25*%d#%u#%u*1%u##",
                     what, (unsigned)(arg & 0x0F), (unsigned)((arg >> 4) + 1), (unsigned)loc);
        } else {
            snprintf(out_own, out_cap, "*25*%d#%u*1%u##", what, (unsigned)arg, (unsigned)loc);
        }
        return true;
    }

    /* Load control WHO=3 (bt_energia 0xB7 cmd=0x13 & 0xAA cmd=0x1A) */
    if (des == 0xB2 && cmd == 0x15 && arg == 0x00) {
        snprintf(out_own, out_cap, "*#3*%u##", (unsigned)loc);
        return true;
    }
    if (des == 0xB7 && cmd == 0x13 && loc >= 1 && loc <= 8) {
        int what = -1;
        if (arg == 0x01) what = 0;
        else if (arg == 0x04) what = 1;
        else if (arg == 0x00) what = 2;
        else if (arg == 0x0F) what = 3;
        else return false;
        snprintf(out_own, out_cap, "*3*%d*#%u##", what, (unsigned)loc);
        return true;
    }
    if (des == 0xAA && cmd == 0x16) {
        if (arg == 0x14) {
            if (loc >= 1 && loc <= 8) {
                snprintf(out_own, out_cap, "*#3*#%u##", (unsigned)loc);
            } else {
                snprintf(out_own, out_cap, "*#3##");
            }
            return true;
        }
        if (arg == 0x13 || arg == 0x12 || arg == 0x10 || arg == 0x11 || (arg >= 0x06 && arg <= 0x09)) {
            int dim = (arg == 0x13) ? 1 : (arg == 0x12 ? 2 : ((arg == 0x10 || arg == 0x11) ? 3 : 4));
            snprintf(out_own, out_cap, "*#3*10*%d##", dim);
            return true;
        }
    }
    if (des == 0xAA && cmd == 0x1A) {
        if (loc >= 1 && loc <= 8) {
            snprintf(out_own, out_cap, "*#3*#%u*1*%u##", (unsigned)loc, (unsigned)arg);
        } else {
            snprintf(out_own, out_cap, "*#3*10*1*%u##", (unsigned)arg);
        }
        return true;
    }
    if (des == 0xAA && loc == 0x00 && (cmd == 0x18 || cmd == 0x19 || cmd == 0x1B)) {
        int dim = (cmd == 0x19) ? 2 : ((cmd == 0x18) ? 3 : 4);
        snprintf(out_own, out_cap, "*#3*10*%d*%u##", dim, (unsigned)arg);
        return true;
    }

    /* Video Door Entry WHO=6 (MH202 bt_vct, cmd=0x60) */
    if (cmd == 0x60 && tr_rx_who6_vct(des, loc, arg, "", out_own, out_cap)) {
        return true;
    }

    /* Sound Diffusion WHO=22 (tp=0x09/0x0A/0x0B, des_lo=0x01..0x05) & WHO=16 (des_lo=0x03/0x06/0x07) */
    {
        uint8_t tp = (uint8_t)(des >> 4);
        uint8_t des_lo = (uint8_t)(des & 0x0F);
        char s_where[24];
        if ((tp == 0x09 || tp == 0x0A || tp == 0x0B) && (cmd & 0xF0) == 0x80 &&
            (des_lo == 0x03 || des_lo == 0x06 || des_lo == 0x07)) {
            uint8_t r = (uint8_t)(cmd & 0x0F);
            char w16[16];
            if (tp == 0x0B) snprintf(w16, sizeof(w16), "0");
            else if (tp == 0x0A && loc == 0x0F) snprintf(w16, sizeof(w16), "101");
            else if (tp == 0x0A) snprintf(w16, sizeof(w16), "#%u", (unsigned)loc);
            else if (loc == 0x0F) snprintf(w16, sizeof(w16), "11%u", (unsigned)r);
            else snprintf(w16, sizeof(w16), "%u%u", (unsigned)r, (unsigned)loc);

            if (des_lo == 0x03) {
                if ((arg & 0xF0) == 0xD0 &&
                    format_who22_where(tp, loc, r, s_where, sizeof(s_where))) {
                    snprintf(out_own, out_cap, "*22*33#%u*%s##", (unsigned)(arg & 0x0F), s_where);
                    return true;
                }
                if (arg <= 0x1F) {
                    snprintf(out_own, out_cap, "*#16*%s*1*%u##", w16, (unsigned)arg);
                    return true;
                }
                if ((arg & 0xF0) == 0xC0) {
                    snprintf(out_own, out_cap, "*#16*%s*7*%u##", w16, (unsigned)(arg & 0x0F));
                    return true;
                }
                if ((arg & 0xF0) == 0xD0) {
                    snprintf(out_own, out_cap, "*#16*%s*10*%u##", w16, (unsigned)(arg & 0x0F));
                    return true;
                }
            } else if (des_lo == 0x07) {
                if (arg == 0x10 || arg == 0x00) {
                    snprintf(out_own, out_cap, "*16*%d*%s##", (arg == 0x10) ? 30 : 40, w16);
                    return true;
                }
            } else {
                uint8_t hi = (uint8_t)((arg >> 4) & 0x0F);
                uint8_t lo = (uint8_t)(arg & 0x0F);
                if (arg <= 0x1F) {
                    snprintf(out_own, out_cap, "*#16*%s*1*%u##", w16, (unsigned)arg);
                    return true;
                }
                if (hi == 0x08) {
                    int w = (lo == 0x00) ? 0 : (lo == 0x03 ? 3 : (lo == 0x0F ? 13 : -1));
                    if (w >= 0) {
                        snprintf(out_own, out_cap, "*16*%d*%s##", w, w16);
                        return true;
                    }
                }
            }
        }
        if ((tp == 0x09 || tp == 0x0A || tp == 0x0B) && (cmd & 0xF0) == 0x80 &&
            format_who22_where(tp, loc, (uint8_t)(cmd & 0x0F), s_where, sizeof(s_where))) {
            if (des_lo == 0x01) {
                int state = ((arg & 0xF0) == 0x10) ? 0 : 1;
                snprintf(out_own, out_cap, "*22*%d*%s##", state, s_where);
                return true;
            }
            if (des_lo == 0x02) {
                int src = who22_rev_source(arg);
                if (src > 0) {
                    snprintf(out_own, out_cap, "*22*2#%d*%s##", src, s_where);
                    return true;
                }
            }
            if (des_lo == 0x04) {
                if (tp == 0x09 && cmd == 0x8F && loc >= 1 && loc <= 9 &&
                    ((arg & 0xF0) == 0xA0 || (arg & 0xF0) == 0xB0)) {
                    int base = ((arg & 0xF0) == 0xA0) ? 50 : 51;
                    snprintf(out_own, out_cap, "*16*%d%02u*11%u##",
                             base, (unsigned)((arg & 0x0F) + 1), (unsigned)loc);
                    return true;
                }
                if (tp == 0x0B && loc == 0x0F && (cmd & 0xF0) == 0x80 &&
                    ((arg & 0xF0) == 0xC0 || (arg & 0xF0) == 0xD0) &&
                    (arg & 0x0F) >= 1 && (arg & 0x0F) <= 15) {
                    int base = ((arg & 0xF0) == 0xC0) ? 60 : 61;
                    snprintf(out_own, out_cap, "*16*%d%02u*11%u##",
                             base, (unsigned)(arg & 0x0F), (unsigned)(cmd & 0x0F));
                    return true;
                }
                static const int what_hi[8] = {3, 4, 5, 6, 9, 10, 11, 12};
                uint8_t hi = (uint8_t)((arg >> 4) & 0x0F);
                uint8_t sub = (uint8_t)(arg & 0x0F);
                if (hi < 8) {
                    if (sub == 0 && (hi == 2 || hi == 3)) {
                        snprintf(out_own, out_cap, "*22*%d*%s##", what_hi[hi], s_where);
                        return true;
                    }
                    if (sub >= 1 && sub <= 15) {
                        snprintf(out_own, out_cap, "*22*%d#%u*%s##", what_hi[hi], (unsigned)sub, s_where);
                        return true;
                    }
                }
            }
            if (des_lo == 0x05) {
                if (arg >= 0x30 && arg <= 0x33) {
                    snprintf(out_own, out_cap, "*22*%d*%s##", 13 + (int)(arg - 0x30), s_where);
                    return true;
                }
                if (arg >= 0x34 && arg <= 0x36) {
                    snprintf(out_own, out_cap, "*22*17#%u*%s##", (unsigned)(arg - 0x33), s_where);
                    return true;
                }
                if (arg >= 0x38 && arg <= 0x3A) {
                    snprintf(out_own, out_cap, "*22*17#%u*%s##", (unsigned)(arg - 0x34), s_where);
                    return true;
                }
            }
        }
    }

    /* Thermoregulation */
    if ((des == 0xB4 || des == 0xB5) && cmd >= 0x30 && cmd <= 0x38) {
        int tenths = (des == 0xB4) ? (int)arg : (256 + (int)arg);
        uint8_t probe = (uint8_t)(cmd - 0x30);
        if (probe == 0) {
            snprintf(out_own, out_cap, "*#4*%u*0*%04d##", (unsigned)loc, tenths);
        } else {
            snprintf(out_own, out_cap, "*#4*%u%02u*0*%04d##", (unsigned)probe, (unsigned)loc, tenths);
        }
        return true;
    }
    if (des == 0xB7 && cmd == 0x30) {
        const char *mode_str = NULL;
        switch (arg) {
            case 0xF0: mode_str = "1"; break;
            case 0xF1: mode_str = "0"; break;
            case 0xF2: mode_str = "102"; break;
            case 0xF3: mode_str = "202"; break;
            case 0xFF: mode_str = "303"; break;
            default: break;
        }
        if (mode_str) {
            snprintf(out_own, out_cap, "*4*%s*%u##", mode_str, (unsigned)loc);
            return true;
        }
    }
    if ((des == 0x90 || des == 0x91 || des == 0x92) && cmd == 0x30) {
        int tenths = (int)arg * 5;
        int mode = (int)(des - 0x8F);
        snprintf(out_own, out_cap, "*#4*%u*#14*%04d*%d##", (unsigned)loc, tenths, mode);
        return true;
    }
    if (des == 0x93 && cmd == 0x30) {
        int what = -1;
        switch (arg) {
            case 0x00: what = 1; break;
            case 0x01: what = 0; break;
            case 0x02: what = 102; break;
            case 0x03: what = 202; break;
            case 0x04: what = 302; break;
            case 0x0D: what = 39; break;
            case 0x0E: what = 40; break;
            case 0x0F: what = 303; break;
            default:   break;
        }
        if (what >= 0) {
            snprintf(out_own, out_cap, "*4*%d*%u##", what, (unsigned)loc);
            return true;
        }
    }
    if ((des == 0x9D || des == 0x9E) && (cmd & 0xF0) == 0x30) {
        int scen = (des == 0x9D) ? 4001 : 4002;
        uint8_t zb = (uint8_t)(cmd & 0x0F);
        if ((loc & 0x80) && zb > 0) {
            if (arg == 0xFF) {
                snprintf(out_own, out_cap, "*4*%d*%u#%u##",
                         scen, (unsigned)(loc & 0x7F), (unsigned)zb);
            } else {
                snprintf(out_own, out_cap, "*4*%d#%u*%u#%u##",
                         scen, (unsigned)arg, (unsigned)(loc & 0x7F), (unsigned)zb);
            }
        } else {
            if (arg == 0xFF) {
                snprintf(out_own, out_cap, "*4*%d*%u##", scen, (unsigned)loc);
            } else {
                snprintf(out_own, out_cap, "*4*%d#%u*%u##", scen, (unsigned)arg, (unsigned)loc);
            }
        }
        return true;
    }
    if ((des == 0x9F || des == 0xBF) && cmd == 0x30) {
        int what = (arg == 0xE0) ? 41 : (arg == 0xE1) ? 42 : (arg == 0xE2) ? 43 : (arg == 0xE5) ? 44 : -1;
        if (what > 0) {
            snprintf(out_own, out_cap, "*4*%d*%u##", what, (unsigned)loc);
            return true;
        }
    }
    if ((des == 0x96 || des == 0xA6 || des == 0xB6 || (des == 0xB7 && (loc & 0x80))) &&
        (cmd & 0xF0) == 0x30) {
        uint8_t sub = (uint8_t)(cmd & 0x0F);
        int state = 0;
        switch (arg) {
            case 0x00: state = 1; break;
            case 0x01: state = 0; break;
            case 0x10: state = 2; break;
            case 0x11: state = 3; break;
            case 0x12: state = 4; break;
            case 0x20: state = 5; break;
            case 0x21: state = 6; break;
            case 0x22: state = 7; break;
            case 0x23: state = 8; break;
            case 0x24: state = 14; break;
            case 0x25: state = 15; break;
            case 0x26: state = 16; break;
            case 0x2F: state = 9; break;
            case 0x30: state = 10; break;
            case 0x31: state = 11; break;
            case 0x32: state = 12; break;
            case 0x3F: state = 13; break;
            default:
                if (arg >= 0x40 && arg <= 0x45) {
                    state = 17 + (int)(arg - 0x40);
                } else if (arg >= 0x80 && arg <= 0xE4) {
                    state = (int)arg - 0x1C;
                }
                break;
        }
        if (des == 0xB6) {
            snprintf(out_own, out_cap, "*#4*0#%u*20*%d##", (unsigned)sub, state);
        } else if ((des == 0x96 || des == 0xB7) && (loc & 0x80)) {
            snprintf(out_own, out_cap, "*#4*%u#%u*20*%d##", (unsigned)(loc & 0x7F), (unsigned)sub, state);
        } else if (sub > 0) {
            snprintf(out_own, out_cap, "*#4*%u#%u*20*%d##", (unsigned)loc, (unsigned)sub, state);
        } else {
            snprintf(out_own, out_cap, "*#4*%u*20*%d##", (unsigned)loc, state);
        }
        return true;
    }

    /* Alarm WHO=5: central (0 / 0xC1) or zone (#Z) */
    if (des == 0xB4 && cmd >= 0x40 && cmd <= 0x4F) {
        if (cmd == 0x49) {
            int what = (arg == 0x00) ? 1 : (arg == 0x01 ? 0 : (int)arg);
            if (loc == 0xC1) {
                snprintf(out_own, out_cap, "*5*%d*0##", what);
            } else {
                snprintf(out_own, out_cap, "*5*%d*#%u##", what, (unsigned)loc);
            }
            return true;
        }
        if (cmd == 0x42 && loc == 0xC1) {
            if (arg == 0x09 || arg == 0x0E || arg == 0x18 || arg == 0x19) {
                int w = (arg == 0x09) ? 27 : (arg == 0x0E ? 10 : (arg == 0x18 ? 6 : 26));
                snprintf(out_own, out_cap, "*5*%d*##", w);
                return true;
            }
        }
        if (cmd == 0x41 || cmd == 0x42 || cmd == 0x4A) {
            int what = (cmd == 0x41) ? 4 : (cmd == 0x42 ? 12 : 11); /* tamper=4, fault=12, alarm=11 */
            if (loc == 0xC1) {
                snprintf(out_own, out_cap, "*5*%d*0##", what);
            } else {
                snprintf(out_own, out_cap, "*5*%d*#%u##", what, (unsigned)loc);
            }
            return true;
        }
        if (cmd == 0x44 && loc == 0xC1) {
            if (arg == 0x10) {
                snprintf(out_own, out_cap, "*5*3*##");
                return true;
            }
            if (arg == 0x20) {
                snprintf(out_own, out_cap, "*5*2*0##");
                return true;
            }
            unsigned z = (unsigned)((arg >> 4) & 0x0F);
            uint8_t m = (uint8_t)(arg & 0x0F);
            if (m != 0) {
                size_t pos = 0;
                if ((m & 0x01) && pos < out_cap) {
                    int n = snprintf(out_own + pos, out_cap - pos, "*5*15*#%u##", z);
                    if (n > 0 && (size_t)n < out_cap - pos) pos += (size_t)n;
                    else if (n >= (int)(out_cap - pos)) pos = out_cap;
                }
                if ((m & 0x06) && pos < out_cap) {
                    int n = snprintf(out_own + pos, out_cap - pos, "*5*16*#%u##", z);
                    if (n > 0 && (size_t)n < out_cap - pos) pos += (size_t)n;
                    else if (n >= (int)(out_cap - pos)) pos = out_cap;
                }
                if ((m & 0x08) && pos < out_cap) {
                    int n = snprintf(out_own + pos, out_cap - pos, "*5*17*#%u##", z);
                    if (n > 0 && (size_t)n < out_cap - pos) pos += (size_t)n;
                    else if (n >= (int)(out_cap - pos)) pos = out_cap;
                }
                return pos > 0;
            }
        }
        if (cmd == 0x43 && loc == 0xC1) {
            size_t pos = 0;
            if (arg & 0x08) {
                int n = snprintf(out_own + pos, out_cap - pos, "*5*1*0##*5*%d*0##",
                                 (arg & 0x02) ? 8 : 9);
                if (n > 0 && (size_t)n < out_cap - pos) pos += (size_t)n;
                else if (n >= (int)(out_cap - pos)) pos = out_cap;
            }
            for (unsigned z = 1; z <= 4 && pos < out_cap; ++z) {
                int what_z = (arg & (1U << (z + 3))) ? 18 : 11;
                int n = snprintf(out_own + pos, out_cap - pos, "*5*%d*#%u##", what_z, z);
                if (n < 0 || (size_t)n >= out_cap - pos) break;
                pos += (size_t)n;
            }
            return pos > 0;
        }
        if (cmd == 0x4E && loc == 0xC1 && arg != 0x00) {
            snprintf(out_own, out_cap, "*5*%d**##", (arg & 0x02) ? 8 : 9);
            return true;
        }
        if (loc == 0xC1) {
            snprintf(out_own, out_cap, "*#5*0*%u*%u##", (unsigned)cmd, (unsigned)arg);
        } else {
            snprintf(out_own, out_cap, "*#5*#%u*%u*%u##", (unsigned)loc, (unsigned)cmd, (unsigned)arg);
        }
        return true;
    }

    return false;
}

bool scs_ext_to_own(const scs_frame_t *in, char *out_own, size_t out_cap) {
    uint8_t des1 = in->bytes[1];
    uint8_t des2 = in->bytes[2];
    uint8_t des3 = in->bytes[3];
    uint8_t loc1 = in->bytes[4];
    uint8_t loc2 = in->bytes[5];
    uint8_t loc3 = in->bytes[6];
    uint8_t cmd = in->bytes[7];
    uint8_t arg = in->bytes[8];

    /* F422 Multi-bus / Gateway encapsulated (0xEC / 0xE4) */
    if (des1 == 0xE4 && des2 == 0x00 && des3 == 0x00 && loc1 == 0x00) {
        scs_frame_t inner;
        scs_build_std(&inner, loc2, loc3, cmd, arg);
        return scs_std_to_own(&inner, out_own, out_cap);
    }
    if (des1 == 0xEC || des1 == 0xE4) {
        char bus_sfx[12];
        snprintf(bus_sfx, sizeof(bus_sfx), "#4#%02u", (unsigned)des2);
        if (loc2 == 0xCD && (cmd == 0x14 || cmd == 0x10 || cmd == 0x11)) {
            return tr_rx_who15_cen(loc3, cmd, arg, bus_sfx, out_own, out_cap);
        }
        if (loc2 == 0xB0 && loc3 == 0x00 && (cmd == 0x9A || cmd == 0x9B || cmd == 0x9C)) {
            int w = -1;
            uint8_t sub = (uint8_t)(arg & 0x0F);
            uint8_t aux_w = (uint8_t)(arg >> 4);
            for (size_t i = 0; i < sizeof(k_aux_map) / sizeof(k_aux_map[0]); ++i) {
                if (k_aux_map[i].cmd == cmd && k_aux_map[i].sub == sub) {
                    w = k_aux_map[i].what;
                    break;
                }
            }
            if (w >= 0) {
                snprintf(out_own, out_cap, "*9*%d*%u%s##", w, (unsigned)aux_w, bus_sfx);
                return true;
            }
        }
        if (loc3 == 0x00 && (cmd == 0x10 || cmd == 0x11)) {
            char where14[16];
            tr_format_scs_addr(loc2, where14, sizeof(where14));
            snprintf(out_own, out_cap, "*14*%d*%s%s##", (cmd == 0x10) ? 1 : 0, where14, bus_sfx);
            return true;
        }
        if (cmd == 0x60 && tr_rx_who6_vct(loc2, loc3, arg, bus_sfx, out_own, out_cap)) {
            return true;
        }
        if (tr_rx_who0_cmd(loc2, loc3, cmd, arg, bus_sfx, out_own, out_cap)) {
            return true;
        }
        if (cmd == 0x12 || cmd == 0x15) {
            char where[16];
            if (loc2 == 0xB1) {
                snprintf(where, sizeof(where), "0");
            } else if (loc2 == 0xB3) {
                format_who12_area(loc3, where, sizeof(where));
            } else if (loc2 == 0xB5) {
                snprintf(where, sizeof(where), "#%u", (unsigned)loc3);
            } else if (loc2 == 0xB8) {
                tr_format_scs_addr(loc3, where, sizeof(where));
            } else {
                tr_format_scs_addr(loc2, where, sizeof(where));
            }
            if (cmd == 0x15 && arg == 0x00) {
                snprintf(out_own, out_cap, "*#1*%s%s##", where, bus_sfx);
                return true;
            }
            return tr_rx_who1_who2_arg(arg, where, bus_sfx, out_own, out_cap);
        }
    }

    /* Extended thermoregulation answer/command (WHO=4, SYS=0x03) */
    if ((des1 == 0xD1 || des1 == 0xD2) && (des3 & 0x0F) == 0x03 && (loc1 == 0x34 || loc1 == 0x02 || loc1 == 0x04)) {
        const char *dim_pfx = (loc1 == 0x02) ? "#" : "";
        if (loc2 == 0x16 && (des2 & 0x80) && (des3 >> 4) >= 1 && (des3 >> 4) <= 9) {
            /* Split Control DIM=22: D1/D2 (0x80|Z) (N3) <02|34> 16 <swing|vel> <mod> <sp/5> */
            char m_str[8] = "", s_str[12] = "", v_str[8] = "", w_str[8] = "";
            if (cmd != 0xFF) snprintf(m_str, sizeof(m_str), "%u", (unsigned)cmd);
            if (arg != 0xFF) snprintf(s_str, sizeof(s_str), "%04u", (unsigned)arg * 5u);
            uint8_t vel = (uint8_t)(loc3 & 0x0F);
            uint8_t sw  = (uint8_t)((loc3 >> 4) & 0x0F);
            if (vel != 0x0F) snprintf(v_str, sizeof(v_str), "%u", (unsigned)vel);
            if (sw == 0x00) snprintf(w_str, sizeof(w_str), "1");
            else if (sw == 0x01) snprintf(w_str, sizeof(w_str), "0");
            snprintf(out_own, out_cap, "*#4*3#%u#%u*%s22*%s*%s*%s*%s##",
                     (unsigned)(des2 & 0x7F), (unsigned)(des3 >> 4), dim_pfx,
                     m_str, s_str, v_str, w_str);
            return true;
        }
        if (loc2 == 0xC3) {
            char w_hol[16];
            if (des1 == 0xD1 && des2 > 0) snprintf(w_hol, sizeof(w_hol), "%u", (unsigned)des2);
            else snprintf(w_hol, sizeof(w_hol), "#0");
            snprintf(out_own, out_cap, "*#4*%s*%s30*%02u*%02u*%04u##",
                     w_hol, dim_pfx, (unsigned)loc3, (unsigned)cmd, 2000u + (unsigned)arg);
            return true;
        }
        if (loc2 == 0xC4 || loc2 == 0xC5) {
            char w_hol[16];
            if (des1 == 0xD1 && des2 > 0) snprintf(w_hol, sizeof(w_hol), "%u", (unsigned)des2);
            else snprintf(w_hol, sizeof(w_hol), "#0");
            snprintf(out_own, out_cap, "*#4*%s*%s%d*%02u*%02u##",
                     w_hol, dim_pfx, (loc2 == 0xC4) ? 31 : 32, (unsigned)loc3, (unsigned)cmd);
            return true;
        }
        if (loc2 == 0xF0 && loc3 == 0xFF && cmd == 0xFF) {
            snprintf(out_own, out_cap, "*4*45*%u##", (unsigned)des2);
            return true;
        }
        if (loc2 == 0x14 && (des2 & 0x80) && (des3 >> 4) >= 1) {
            snprintf(out_own, out_cap, "*#4*%u#%u*%s17*%u*%u*%04u##",
                     (unsigned)(des2 & 0x7F), (unsigned)(des3 >> 4), dim_pfx,
                     (unsigned)loc3, (unsigned)cmd, (unsigned)arg * 5u);
            return true;
        }
        if ((loc2 == 0x17 || loc2 == 0x19) && (des2 & 0x80) && (des3 >> 4) >= 1) {
            snprintf(out_own, out_cap, "*#4*%u#%u*%s%d*%u*%u*%u##",
                     (unsigned)(des2 & 0x7F), (unsigned)(des3 >> 4), dim_pfx,
                     (loc2 == 0x17) ? 21 : 29,
                     (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
            return true;
        }
        if (loc1 == 0x34 || loc1 == 0x04) {
            if (loc2 == 0x01 || loc2 == 0x02 || loc2 == 0x03) {
                uint8_t v = (loc1 == 0x04) ? loc3 : cmd;
                snprintf(out_own, out_cap, "*#4*%u*%d*%u##",
                         (unsigned)des2, 3 + (int)loc2, (unsigned)v);
                return true;
            }
            if (loc2 == 0x05) {
                snprintf(out_own, out_cap, "*#4*%u*7*%u*%u##",
                         (unsigned)des2, (unsigned)cmd, (unsigned)arg);
                return true;
            }
            if (loc2 == 0x04) {
                snprintf(out_own, out_cap, "*#4*%u*8#%u*%04d##",
                         (unsigned)des2, (unsigned)(loc3 + 1), (int)cmd * 5);
                return true;
            }
            if (loc2 == 0x08 && (loc1 == 0x04 || loc1 == 0x34)) {
                snprintf(out_own, out_cap, "*#4*%u*60*%u##", (unsigned)des2, (unsigned)arg);
                return true;
            }
            if (loc2 == 0x0B) {
                snprintf(out_own, out_cap, "*#4*%u*11*%u##", (unsigned)des2, (unsigned)loc3);
                return true;
            }
            if (loc2 == 0x0D) {
                const char *ol = NULL;
                switch (loc3) {
                    case 0x00: ol = "00"; break;
                    case 0x0A: ol = "01"; break;
                    case 0x14: ol = "02"; break;
                    case 0x1E: ol = "03"; break;
                    case 0xF6: ol = "11"; break;
                    case 0xEC: ol = "12"; break;
                    case 0xE2: ol = "13"; break;
                    case 0x80: ol = "4";  break;
                    case 0x81: ol = "5";  break;
                    case 0x86: ol = "6";  break;
                    case 0x82: ol = "7";  break;
                    case 0x85: ol = "8";  break;
                    default: break;
                }
                if (ol) {
                    snprintf(out_own, out_cap, "*#4*%u*13*%s##", (unsigned)des2, ol);
                    return true;
                }
            }
            if ((loc2 == 0x0E || loc2 == 0x0F) && (loc3 >> 4) <= 1) {
                int t = (((int)(loc3 & 0x0F)) << 8) | (int)cmd;
                char sign = ((loc3 >> 4) == 0) ? '0' : '1';
                if (loc2 == 0x0E) {
                    snprintf(out_own, out_cap, "*#4*%u*14*%c%03d*3##", (unsigned)des2, sign, t);
                } else {
                    snprintf(out_own, out_cap, "*#4*%u*3*%c%03d##", (unsigned)des2, sign, t);
                }
                return true;
            }
            if (loc2 == 0x12 && (cmd >> 4) <= 1) {
                int t = (((int)(cmd & 0x0F)) << 8) | (int)arg;
                char sign = ((cmd >> 4) == 0) ? '0' : '1';
                snprintf(out_own, out_cap, "*#4*%u*12*%c%03d*3##", (unsigned)des2, sign, t);
                return true;
            }
            if (loc2 == 0x13) {
                snprintf(out_own, out_cap, "*#4*%u*19*%u*%u##",
                         (unsigned)des2, (unsigned)loc3, (unsigned)cmd);
                return true;
            }
            if (loc2 == 0x21) {
                snprintf(out_own, out_cap, "*#4*%u*15#%u*%u*%u##",
                         (unsigned)des2, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
                return true;
            }
            if (loc2 == 0xCD) {
                snprintf(out_own, out_cap, "*#4*%u*18*%u*%u##",
                         (unsigned)des2, (unsigned)cmd, (unsigned)arg);
                return true;
            }
        }
    }

    /* Extended thermoregulation central unit commands/events: D1/D2 <Z> 03 <02|34> <C0|C1|C2> ... */
    if ((des1 == 0xD1 || des1 == 0xD2) && des3 == 0x03 && (loc1 == 0x02 || loc1 == 0x34) &&
        (loc2 == 0xC1 || loc2 == 0xC2 || loc2 == 0xC0)) {
        char w_str[16];
        if (loc2 == 0xC2) {
            snprintf(w_str, sizeof(w_str), "#%u", (unsigned)loc3);
            if (cmd == 0x12 || cmd == 0x22 || cmd == 0x02) {
                int mode = (cmd == 0x12) ? 1 : (cmd == 0x22 ? 2 : 3);
                snprintf(out_own, out_cap, "*#4*%s*#14*%04u*%d##", w_str, (unsigned)arg * 5u, mode);
                return true;
            }
            int what = -1;
            switch (cmd) {
                case 0x10: what = 111; break;
                case 0x20: what = 211; break;
                case 0x00: what = 311; break;
                case 0x17: what = 102; break;
                case 0x27: what = 202; break;
                case 0x07: what = 302; break;
                case 0x16: what = 103; break;
                case 0x26: what = 203; break;
                case 0x06: what = 303; break;
                default:   break;
            }
            if (what >= 0) {
                snprintf(out_own, out_cap, "*4*%d*%s##", what, w_str);
                return true;
            }
        } else {
            if (des1 == 0xD2) {
                snprintf(w_str, sizeof(w_str), "0");
            } else if (des2 == 0x00) {
                snprintf(w_str, sizeof(w_str), "#0");
            } else {
                snprintf(w_str, sizeof(w_str), "#0#%u", (unsigned)des2);
            }
            char what_str[24] = "";
            uint8_t grp = (uint8_t)(loc3 & 0xF0);
            uint8_t sub = (uint8_t)(loc3 & 0x0F);
            int mode_base = (grp == 0x10) ? 1000 : (grp == 0x20 ? 2000 : (grp == 0x00 ? 3000 : -1));
            if (loc3 == 0xF0) snprintf(what_str, sizeof(what_str), "1");
            else if (loc3 == 0xF1) snprintf(what_str, sizeof(what_str), "0");
            else if (loc3 == 0xF2) snprintf(what_str, sizeof(what_str), "102");
            else if (loc3 == 0xF3) snprintf(what_str, sizeof(what_str), "202");
            else if (loc3 == 0xFF) snprintf(what_str, sizeof(what_str), "303");
            else if (loc3 == 0x00) snprintf(what_str, sizeof(what_str), "311");
            else if (loc3 == 0x10) snprintf(what_str, sizeof(what_str), "111");
            else if (loc3 == 0x20) snprintf(what_str, sizeof(what_str), "211");
            else if (loc3 == 0x1B) snprintf(what_str, sizeof(what_str), "408");
            else if (loc3 == 0x1C) snprintf(what_str, sizeof(what_str), "407");
            else if (loc3 == 0x1D) snprintf(what_str, sizeof(what_str), "402");
            else if (loc3 == 0x1E) snprintf(what_str, sizeof(what_str), "410");
            else if (loc3 == 0x1F) snprintf(what_str, sizeof(what_str), "508");
            else if (loc3 == 0x06 || loc3 == 0x16 || loc3 == 0x26) {
                snprintf(what_str, sizeof(what_str), "%d", (loc3 == 0x16) ? 103 : (loc3 == 0x26 ? 203 : 303));
            } else if (loc3 == 0x07 || loc3 == 0x17 || loc3 == 0x27) {
                snprintf(what_str, sizeof(what_str), "%d", (loc3 == 0x17) ? 102 : (loc3 == 0x27 ? 202 : 302));
            } else if (loc3 == 0x12 || loc3 == 0x22 || loc3 == 0x02) {
                int mode = (loc3 == 0x12) ? 1 : (loc3 == 0x22 ? 2 : 3);
                snprintf(out_own, out_cap, "*#4*%s*#14*%04u*%d##", w_str, (unsigned)cmd * 5u, mode);
                return true;
            } else if (mode_base > 0 && sub == 0x01) {
                if (cmd == 0xFF && mode_base == 3000) snprintf(what_str, sizeof(what_str), "3100");
                else snprintf(what_str, sizeof(what_str), "%d", mode_base + 100 + ((des2 != 0 && cmd > 0) ? (int)cmd : (int)cmd + 1));
            } else if (mode_base > 0 && sub == 0x03) {
                if (cmd == 0xFF && mode_base == 3000) snprintf(what_str, sizeof(what_str), "3200");
                else snprintf(what_str, sizeof(what_str), "%d", mode_base + 200 + (int)cmd + 1);
            } else if (mode_base > 0 && sub == 0x04) {
                snprintf(what_str, sizeof(what_str), "%d#%d", (grp == 0x10) ? 115 : (grp == 0x20 ? 215 : 315),
                         mode_base + 100 + (int)cmd + 1);
            } else if (mode_base > 0 && sub == 0x05) {
                if (cmd == 0) {
                    if (arg == 0 && mode_base == 3000) snprintf(what_str, sizeof(what_str), "3000");
                    else snprintf(what_str, sizeof(what_str), "3000#%d", mode_base + 100 + (int)arg);
                } else {
                    snprintf(what_str, sizeof(what_str), "%d#%d", (mode_base * 10) + 3000 + (int)cmd,
                             mode_base + 100 + (int)arg + 1);
                }
            } else if (mode_base > 0 && sub == 0x09) {
                snprintf(what_str, sizeof(what_str), "%d#%04u#%02u", (grp == 0x10) ? 112 : (grp == 0x20 ? 212 : 312),
                         (unsigned)cmd * 5u, (unsigned)arg);
            }
            if (what_str[0] != '\0') {
                snprintf(out_own, out_cap, "*4*%s*%s##", what_str, w_str);
                return true;
            }
        }
    }

    /* Energy Management WHO=18 answers, commands, requests, and monitor events */
    if ((des1 == 0xD1 || des1 == 0xD2) && (des3 & 0x0F) == 0x02 && loc1 == 0x33) {
        char where[16];
        format_energy_where(des2, des3, where, sizeof(where));
        if (loc2 == 0x00 && loc3 == 0x1D) {
            snprintf(out_own, out_cap, "*#18*%s*113##", where);
            return true;
        }
        if (loc2 == 0x50 && loc3 >= 0x10 && loc3 <= 0x14) {
            static const int hdim_map[5] = {52, 53, 54, 55, 56};
            snprintf(out_own, out_cap, "*#18*%s*%d##", where, hdim_map[loc3 - 0x10]);
            return true;
        }
        if (loc2 == 0x50 && loc3 >= 0x15 && loc3 <= 0x1C) {
            snprintf(out_own, out_cap, "*#18*%s*%d##", where, 51 + (int)(loc3 - 0x15));
            return true;
        }
        if (loc2 == 0x50 && loc3 == 0x1D) {
            snprintf(out_own, out_cap, "*#18*%s*514##", where);
            return true;
        }
    }
    if ((des1 == 0xD1 || des1 == 0xD2) && (des3 & 0x0F) == 0x02 &&
        (loc1 == 0x34 || loc1 == 0x35 || loc1 == 0x32)) {
        char where[16];
        format_energy_where(des2, des3, where, sizeof(where));
        uint32_t val16 = ((uint32_t)cmd << 8) | arg;
        if (loc1 == 0x32 && loc2 == 0x00 && loc3 == 0x02 &&
            (cmd == 0x1D || cmd == 0x82 || cmd == 0x84 || cmd == 0x86)) {
            int type = (cmd == 0x1D) ? 1 : (cmd == 0x82 ? 2 : (cmd == 0x84 ? 3 : 4));
            snprintf(out_own, out_cap, "*#18*%s*1200#%d*%u##", where, type, (unsigned)arg);
            return true;
        }
        if (loc2 == 0x10 && loc3 == 0x01) {
            int what = -1;
            if (cmd == 0x01 && arg == 0x00) what = 22;
            else if (cmd == 0x02 && arg == 0x00) what = 21;
            else if (cmd == 0x03 && arg == 0x00) what = 25;
            else if (cmd == 0x04 && arg == 0x01) what = 26;
            else if (cmd == 0x04 && arg == 0x00) what = 27;
            else if (cmd == 0x05 && arg == 0x01) what = 28;
            else if (cmd == 0x05 && arg == 0x00) what = 29;
            else if (cmd == 0x06 && arg == 0x01) what = 23;
            else if (cmd == 0x06 && arg == 0x00) what = 24;
            else if (cmd == 0x07 && arg == 0x00) what = 210;
            if (what > 0) {
                snprintf(out_own, out_cap, "*18*%d*%s##", what, where);
                return true;
            }
        }
        if (loc2 == 0x10 && loc3 == 0x10) {
            char bits[14];
            for (int b = 0; b < 13; ++b) {
                bits[b] = ((val16 >> (12 - b)) & 1u) ? '1' : '0';
            }
            bits[13] = '\0';
            snprintf(out_own, out_cap, "*#18*%s*250*%s##", where, bits);
            return true;
        }
        if (loc2 == 0x10 && loc3 == 0x22) {
            char bits[10];
            for (int b = 0; b < 9; ++b) {
                bits[b] = ((val16 >> (8 - b)) & 1u) ? '1' : '0';
            }
            bits[9] = '\0';
            snprintf(out_own, out_cap, "*#18*%s*270*%s##", where, bits);
            return true;
        }
        if (loc2 == 0x10 && loc3 == 0x07) {
            snprintf(out_own, out_cap, "*#18*%s*210*%u##", where, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x10 && loc3 == 0x1C) {
            snprintf(out_own, out_cap, "*#18*%s*212*%u##", where, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x10 && ((loc3 >= 0x11 && loc3 <= 0x1E) || loc3 == 0x20)) {
            static const int td_map[] = {22, 23, 21, 24, 25, 26, 27, 28, 29, 210, 211, 212, 213, 214};
            int dim = (loc3 == 0x20) ? 215 : td_map[loc3 - 0x11];
            if (loc3 == 0x1B) {
                snprintf(out_own, out_cap, "*#18*%s*211*%u*%u##", where, (unsigned)cmd, (unsigned)arg);
            } else {
                snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val16);
            }
            return true;
        }
        if (loc2 == 0x00 && loc1 == 0x32 && loc3 == 0x01) {
            int what = -1;
            if (cmd == 0x01) what = arg ? 11 : 12;
            else if (cmd == 0x02) what = arg ? 13 : 14;
            if (what > 0) {
                snprintf(out_own, out_cap, "*18*%d*%s##", what, where);
                return true;
            }
        }
        if (loc2 == 0x00 && (loc3 == 0x01 || loc3 == 0x02)) {
            int dim = (loc3 == 0x01) ? 11 : 13;
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x50 && (loc3 == 0x06 || loc3 == 0x07)) {
            snprintf(out_own, out_cap, "*#18*%s*517#%d*%u##", where, (int)(loc3 - 5), (unsigned)val16);
            return true;
        }
        if (loc2 == 0x50 && loc3 >= 0x10 && loc3 <= 0x14) {
            static const int hdim_map[5] = {52, 53, 54, 55, 56};
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, hdim_map[loc3 - 0x10], (unsigned)val16);
            return true;
        }
        if (loc2 == 0x50 && loc3 == 0x1D) {
            snprintf(out_own, out_cap, "*#18*%s*514*%u##", where, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x50 && loc3 >= 0x15 && loc3 <= 0x1C) {
            int dim = 51 + (int)(loc3 - 0x15);
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x70 && loc1 == 0x32) {
            if (loc3 == 0x01 && cmd == 0x00) {
                if (arg == 0x00) snprintf(out_own, out_cap, "*18*71*%s##", where);
                else snprintf(out_own, out_cap, "*18*71#%u#%u*%s##", (unsigned)(arg >> 6), (unsigned)(arg & 0x3F), where);
                return true;
            }
            if (loc3 == 0x01) {
                snprintf(out_own, out_cap, "*18*72#%u*%s##", (unsigned)cmd, where);
                return true;
            }
            if (loc3 == 0x02) {
                if (cmd == 0x00 && arg != 0x00) {
                    snprintf(out_own, out_cap, "*18*74#%u#%u*%s##", (unsigned)(arg >> 6), (unsigned)(arg & 0x3F), where);
                } else if (cmd == 0x00) {
                    snprintf(out_own, out_cap, "*18*74*%s##", where);
                } else if (cmd == 0xFF) {
                    snprintf(out_own, out_cap, "*18*73*%s##", where);
                } else {
                    snprintf(out_own, out_cap, "*18*73#%u*%s##", (unsigned)cmd, where);
                }
                return true;
            }
            if (loc3 == 0x04) {
                snprintf(out_own, out_cap, "*18*75#%u*%s##", (unsigned)cmd, where);
                return true;
            }
        }
        if (loc2 == 0x70 && (loc3 == 0x01 || loc3 == 0x02 || loc3 == 0x03 || loc3 == 0x04 || loc3 == 0x05)) {
            if (loc3 == 0x03) {
                snprintf(out_own, out_cap, "*#18*%s*71*%u*%u*%u*%u*%u*%u##", where,
                         (cmd >> 7) & 1, (cmd >> 6) & 1, (cmd >> 5) & 1,
                         (cmd >> 4) & 1, (cmd >> 3) & 1, (cmd >> 2) & 1);
            } else {
                int dim = (loc3 == 0x01) ? 72 : (loc3 == 0x02 ? 74 : (loc3 == 0x04 ? 75 : 73));
                snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)cmd);
            }
            return true;
        }
        if (loc2 == 0x00 && loc3 == 0x1D) {
            snprintf(out_own, out_cap, "*#18*%s*113*%u##", where, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x00 && loc3 >= 0x11 && loc3 <= 0x19) {
            int dim = 11 + (int)(loc3 - 0x11);
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x00 && loc3 >= 0x1A && loc3 <= 0x29) {
            int dim = 110 + (int)(loc3 - 0x1A);
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x00 && (loc3 == 0x30 || loc3 == 0x31)) {
            int dim = (loc3 == 0x30) ? 126 : 127;
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x00 && loc3 >= 0x81 && loc3 <= 0x86) {
            int dim = 1129 + (int)(loc3 - 0x81);
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val16);
            return true;
        }
        if (loc2 == 0x7E && loc3 >= 0x11 && loc3 <= 0x2C) {
            int dim = 401 + (int)(loc3 - 0x11);
            snprintf(out_own, out_cap, "*#18*%s*%d*%u##", where, dim, (unsigned)val16);
            return true;
        }
    }

    /* WHO=1 & WHO=2 Extended commands/dimensions (D1 P2P, D2 General/Status, D5 Area/Group; sys_lo=1 or D5 grp=0) */
    if ((des1 == 0xD1 || des1 == 0xD2 || des1 == 0xD5) &&
        ((des3 & 0x0F) == 0x01 || (des1 == 0xD5 && (des3 & 0x0F) == 0x00)) &&
        (loc1 == 0x32 || loc1 == 0x34 || loc1 == 0x42 || loc1 == 0x43 || loc1 == 0x44)) {
        char where[24];
        if (des1 == 0xD2 && des2 == 0x00) {
            snprintf(where, sizeof(where), "0");
        } else if (des1 == 0xD5 && (des3 & 0x0F) == 0x00) {
            snprintf(where, sizeof(where), "#%u", (unsigned)des2);
        } else if (des1 == 0xD5) {
            if (des2 == 0x00) snprintf(where, sizeof(where), "00");
            else if (des2 == 0x0A) snprintf(where, sizeof(where), "100");
            else snprintf(where, sizeof(where), "%u", (unsigned)des2);
        } else {
            tr_format_scs_addr(des2, where, sizeof(where));
        }
        uint8_t ext_bus = (uint8_t)(des3 >> 4);
        if (ext_bus != 0) {
            size_t wl = strlen(where);
            snprintf(where + wl, sizeof(where) - wl, "#4#%02u", (unsigned)ext_bus);
        }

        if (loc2 == 0x14 && loc1 == 0x42) {
            snprintf(out_own, out_cap, "*1*1000#33#%d*%s##", (arg == 0x00) ? 1 : 0, where);
            return true;
        }
        if (loc2 == 0x14 && (loc1 == 0x34 || loc1 == 0x44)) {
            snprintf(out_own, out_cap, "*#1*%s*14*%d##", where, (arg != 0x00) ? 1 : 0);
            return true;
        }
        if (loc2 == 0x0D) {
            if (loc1 == 0x43) {
                snprintf(out_own, out_cap, "*#1*%s*1##", where);
                return true;
            }
            if (loc1 == 0x34 || loc1 == 0x42 || loc1 == 0x44) {
                if (loc1 == 0x42 && loc3 == 0x00) {
                    snprintf(out_own, out_cap, "*1*1#%u*%s##", (unsigned)arg, where);
                } else if (loc1 == 0x42 && loc3 == 0x01) {
                    snprintf(out_own, out_cap, "*1*0#%u*%s##", (unsigned)arg, where);
                } else if (loc1 == 0x42 && (loc3 == 0x03 || loc3 == 0x04)) {
                    snprintf(out_own, out_cap, "*1*%d#%u#%u*%s##",
                             (loc3 == 0x03) ? 30 : 31, (unsigned)cmd, (unsigned)arg, where);
                } else {
                    unsigned lvl = (cmd <= 100u) ? ((unsigned)cmd + 100u) : (unsigned)cmd;
                    snprintf(out_own, out_cap, "*#1*%s*1*%u*%u##", where, lvl, (unsigned)arg);
                }
                return true;
            }
        }
        if (loc2 == 0x06 && (loc1 == 0x42 || loc1 == 0x44)) {
            snprintf(out_own, out_cap, "*#1*%s*2*%u*%u*%u##",
                     where, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
            return true;
        }
        if (loc2 == 0x07 && (loc1 == 0x42 || loc1 == 0x44)) {
            uint16_t hrs = (uint16_t)(((uint16_t)cmd << 8) | arg);
            int dim = (loc1 == 0x42) ? 9 : 8;
            snprintf(out_own, out_cap, "*#1*%s*%d*%u##", where, dim, (unsigned)hrs);
            return true;
        }
        if (loc2 == 0x0B && (loc1 == 0x42 || loc1 == 0x44)) {
            /* F461 bt_luci Tunable White (Color Temperature): 20B%04X00 / 40B%04X00 */
            uint16_t tc = (uint16_t)(((uint16_t)loc3 << 8) | cmd);
            snprintf(out_own, out_cap, (loc1 == 0x44) ? "*#1*%s*14*%u##" : "*#1*%s*#14*%u##",
                     where, (unsigned)tc);
            return true;
        }
        if (loc2 == 0x0C && (loc1 == 0x42 || loc1 == 0x44)) {
            int hue = (cmd >= 0x80) ? ((int)loc3 + 256) : (int)loc3;
            int sat = (cmd >= 0x80) ? ((int)cmd - 0x80) : (int)cmd;
            int val = (int)arg;
            snprintf(out_own, out_cap, "*#1*%s*12*%d*%d*%d##", where, hue, sat, val);
            return true;
        }
        if ((loc2 == 0x10 || loc2 == 0x15 || loc2 == 0x16 || loc2 == 0x17) &&
            (loc1 == 0x42 || loc1 == 0x44)) {
            int dim = (loc2 == 0x15) ? 5 : ((loc2 == 0x10) ? 6 : ((loc2 == 0x16) ? 7 : 8));
            const char *pfx = (loc1 == 0x42) ? "#" : "";
            if (dim == 7) {
                snprintf(out_own, out_cap, "*#1*%s*%s7*%u*%u*%u##",
                         where, pfx, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
            } else {
                uint32_t v = ((uint32_t)loc3 << 16) | ((uint32_t)cmd << 8) | arg;
                snprintf(out_own, out_cap, "*#1*%s*%s%d*%u##", where, pfx, dim, (unsigned)v);
            }
            return true;
        }
        if (loc2 == 0x09) {
            if (loc1 == 0x44) {
                static const int st_map[6] = {10, 11, 12, 10, 14, 13};
                uint8_t hi = (uint8_t)(loc3 >> 4);
                int status = (hi < 6) ? st_map[hi] : 10;
                int p1 = (loc3 >> 2) & 1;
                int p2 = (loc3 >> 1) & 1;
                int p3 = loc3 & 1;
                int dim = ((arg & 0x0F) == 1) ? 20 : 10;
                int info = (int)(arg >> 4);
                snprintf(out_own, out_cap, "*#2*%s*%d*%d*%u*%d%d%d*%d##",
                         where, dim, status, (unsigned)cmd, p1, p2, p3, info);
                return true;
            }
            if (loc1 == 0x43) {
                int dim = ((arg & 0x0F) == 1) ? 20 : 10;
                snprintf(out_own, out_cap, "*#2*%s*%d##", where, dim);
                return true;
            }
            if (loc1 == 0x42) {
                uint8_t op_hi = (uint8_t)(loc3 >> 4);
                uint8_t pri = (uint8_t)(loc3 & 0x0F);
                int p1 = (pri >> 2) & 1, p2 = (pri >> 1) & 1, p3 = pri & 1, tp = (pri >> 3) & 1;
                if (op_hi == 0 && cmd == 0x00 && arg == 0x00) {
                    snprintf(out_own, out_cap, "*2*1000#10#%d%d%d#%d*%s##", p1, p2, p3, tp, where);
                    return true;
                }
                if ((op_hi == 1 || op_hi == 2) && arg == 0x00) {
                    snprintf(out_own, out_cap, "*2*1000#%d#%u#%d%d%d#%d*%s##",
                             (op_hi == 1) ? 11 : 12, (unsigned)cmd, p1, p2, p3, tp, where);
                    return true;
                }
                if (op_hi == 3 && arg == 0x00) {
                    if (cmd >= 0x65 && cmd <= 0x6E) {
                        snprintf(out_own, out_cap, "*2*1000#15#%u#%d%d%d#%d*%s##",
                                 (unsigned)(cmd - 0x64), p1, p2, p3, tp, where);
                        return true;
                    }
                    if (cmd >= 0x6F && cmd <= 0x78) {
                        snprintf(out_own, out_cap, "*#2*%s*#12#%d%d%d*%u*%d##",
                                 where, p1, p2, p3, (unsigned)(cmd - 0x6E), tp);
                        return true;
                    }
                }
                if (op_hi == 4 && cmd == 0x00 && arg == 0x00) {
                    snprintf(out_own, out_cap, "*2*1000#14#%d%d%d#%d*%s##", p1, p2, p3, tp, where);
                    return true;
                }
                if (op_hi == 5 && cmd == 0x00 && arg == 0x00) {
                    snprintf(out_own, out_cap, "*2*1000#13#%d%d%d#%d*%s##", p1, p2, p3, tp, where);
                    return true;
                }
                if (op_hi == 0x0F && cmd == 0x00 && arg == 0x00) {
                    snprintf(out_own, out_cap, "*#2*%s*#13#%d*%d%d%d##", where, tp, p1, p2, p3);
                    return true;
                }
            }
            snprintf(out_own, out_cap, "*#2*%s*10*%u*%u*%u##",
                     where, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
            return true;
        }
    }

    /* WHO=8 Video Door Entry Call RX (MH202 bt_vct: D2 <plant> 0F 34 <01|02> <calling> <kind> <pe>) */
    if (des1 == 0xD2 && des2 >= 0x01 && des3 == 0x0F && loc1 == 0x34 && (loc2 == 0x01 || loc2 == 0x02)) {
        if (loc2 == 0x02) {
            snprintf(out_own, out_cap, "*8*1#%u#%u#2%u#2*1%u##",
                     (unsigned)loc3, (unsigned)cmd, (unsigned)arg, (unsigned)des2);
        } else if (des2 == 0x01) {
            snprintf(out_own, out_cap, "*8*1#%u#%u#2%u*10##",
                     (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
        } else {
            snprintf(out_own, out_cap, "*8*1#%u#%u#2%u*1%u##",
                     (unsigned)loc3, (unsigned)cmd, (unsigned)arg, (unsigned)des2);
        }
        return true;
    }

    /* WHO=13 Date & Time broadcast (D2 00 09 06|07 <b0> <b1> <b2> <b3>) */
    if (des1 == 0xD2 && des2 == 0x00 && des3 == 0x09 && (loc1 == 0x06 || loc1 == 0x07)) {
        if (loc1 == 0x06) {
            unsigned hh = ((unsigned)(loc2 >> 4) * 10u) + (unsigned)(loc2 & 0x0F);
            unsigned mm = ((unsigned)(loc3 >> 4) * 10u) + (unsigned)(loc3 & 0x0F);
            unsigned ss = ((unsigned)(cmd >> 4) * 10u) + (unsigned)(cmd & 0x0F);
            if (arg == 0xFF || ((arg & 0x1F) == 0x1F)) {
                snprintf(out_own, out_cap, "*#13**#0*%02u*%02u*%02u*##", hh, mm, ss);
            } else {
                snprintf(out_own, out_cap, "*#13**#0*%02u*%02u*%02u*%u%02u##",
                         hh, mm, ss, (unsigned)((arg >> 4) & 1u), (unsigned)(arg & 0x0F));
            }
            return true;
        }
        unsigned dow = (unsigned)(loc3 >> 4);
        if (dow == 0x0F) dow = 0;
        unsigned day = ((unsigned)((loc2 >> 4) & 3u) * 10u) + (unsigned)(loc2 & 0x0F);
        unsigned mon = (unsigned)(loc3 & 0x0F);
        unsigned cen = ((unsigned)(cmd >> 4) * 10u) + (unsigned)(cmd & 0x0F);
        unsigned yr  = ((unsigned)(arg >> 4) * 10u) + (unsigned)(arg & 0x0F);
        snprintf(out_own, out_cap, "*#13**#1*%02u*%02u*%02u*%02u%02u##", dow, day, mon, cen, yr);
        return true;
    }

    /* OPN_OpenScsDiagIdTr RX & TX (D0 <addr> <SYS> 04 | F2..FE <b0..b3>) */
    if (des1 == 0xD0 && (des3 >> 4) <= 9 && ((loc1 & 0xF0) == 0xF0 || loc1 == 0x04)) {
        int who10xx = 1000;
        switch (des3 & 0x0F) {
            case 0x01: who10xx = 1001; break;
            case 0x02: who10xx = 1018; break;
            case 0x03: who10xx = 1004; break;
            case 0x04: who10xx = 1005; break;
            case 0x05: who10xx = 1027; break;
            case 0x06: who10xx = 1008; break;
            case 0x08: who10xx = 1022; break;
            case 0x0F: who10xx = 1013; break;
            default:   who10xx = 1000 + (des3 & 0x0F); break;
        }
        char where[20];
        if ((des3 >> 4) != 0 && (des2 & 0x80) != 0) {
            snprintf(where, sizeof(where), "%u#%u", (unsigned)(des2 & 0x7F), (unsigned)(des3 >> 4));
        } else {
            if (des2 == 0x00) {
                snprintf(where, sizeof(where), "0");
            } else if (who10xx == 1004 && des2 >= 1 && des2 <= 15) {
                snprintf(where, sizeof(where), "%u", (unsigned)des2);
            } else if (who10xx == 1018 && des2 >= 0x80 && des2 <= 0xAF) {
                unsigned prefix = (des2 < 0x90) ? 3U : ((des2 < 0xA0) ? 4U : 5U);
                snprintf(where, sizeof(where), "%u%u", prefix, (unsigned)(des2 & 0x0F));
            } else {
                tr_format_scs_addr(des2, where, sizeof(where));
            }
            if ((des3 >> 4) != 0) {
                size_t wl = strlen(where);
                snprintf(where + wl, sizeof(where) - wl, "#4#%02u", (unsigned)(des3 >> 4));
            }
        }
        uint32_t id = ((uint32_t)loc2 << 24) | ((uint32_t)loc3 << 16) |
                      ((uint32_t)cmd << 8) | (uint32_t)arg;
        uint8_t lo = (uint8_t)(loc1 & 0x0F);
        if (lo == 0x04 || lo == 0x0E) {
            snprintf(out_own, out_cap, "*#%d*%s*%d*%u##",
                     who10xx, where, (lo == 0x04) ? 13 : 15, (unsigned)id);
            return true;
        }
        if (lo == 0x03) {
            snprintf(out_own, out_cap, "*#%d*%s*13##", who10xx, where);
            return true;
        }
        if (lo == 0x02) {
            snprintf(out_own, out_cap, "*#%d*%s*#13*%u##", who10xx, where, (unsigned)id);
            return true;
        }
        if (lo == 0x05) {
            snprintf(out_own, out_cap, "*#%d*%s*#14*%u##", who10xx, where, (unsigned)id);
            return true;
        }
        if (lo == 0x06 || lo == 0x07 || lo == 0x0A) {
            int w = (lo == 0x06) ? 9 : ((lo == 0x07) ? 10 : 11);
            snprintf(out_own, out_cap, "*%d*%d#%u*%s##", who10xx, w, (unsigned)id, where);
            return true;
        }
        if (lo == 0x08 || lo == 0x09) {
            snprintf(out_own, out_cap, "*%d*13#%u*%s##", who10xx, (unsigned)(lo - 0x08), where);
            return true;
        }
        if (lo == 0x0B) {
            snprintf(out_own, out_cap, "*%d*12*%s##", who10xx, where);
            return true;
        }
        return false;
    }

    /* OPN_OpenScsPptTr RX (D2S9102..D2S9802): D2 <addr> <SYS> 91..98(not 97) 02 <sce> <arg> <val> */
    if (des1 == 0xD2 && des3 <= 0x0F && loc1 >= 0x91 && loc1 <= 0x98 && loc1 != 0x97 && loc2 == 0x02) {
        int who10xx = 1000;
        switch (des3) {
            case 0x01: who10xx = 1001; break;
            case 0x02: who10xx = 1018; break;
            case 0x03: who10xx = 1004; break;
            case 0x04: who10xx = 1005; break;
            case 0x05: who10xx = 1027; break;
            case 0x06: who10xx = 1008; break;
            case 0x08: who10xx = 1022; break;
            case 0x0F: who10xx = 1013; break;
            default:   who10xx = 1000 + (des3 & 0x0F); break;
        }
        char where[12];
        tr_format_scs_addr(des2, where, sizeof(where));
        snprintf(out_own, out_cap, "*#%d*%s*40#1%02u*%u##",
                 who10xx, where, (unsigned)loc3, (unsigned)arg);
        return true;
    }

    /* Extended diagnostic/config response: D1|D2|D5|D8|DC <WHERE> <SYS> 32|33|34|42|4C <subcmd> <b1> <b2> <b3> */
    if ((des1 == 0xD1 || des1 == 0xD2 || des1 == 0xD5 || des1 == 0xD8 || des1 == 0xDC) &&
        (des3 >> 4) <= 9 &&
        (loc1 == 0x0F || loc1 == 0x32 || loc1 == 0x33 || loc1 == 0x34 || loc1 == 0x3F ||
         loc1 == 0x42 || loc1 == 0x4C || loc1 == 0x4F) &&
        ((loc2 >= 0x80 && loc2 <= 0x8F) || loc2 == 0x01 || loc2 == 0x02 ||
         loc2 == 0x03 || loc2 == 0x04 || loc2 == 0x05 || loc2 == 0xB0 ||
         loc2 == 0xFE || loc2 == 0xFF)) {
        int who10xx = 1000;
        switch (des3 & 0x0F) {
            case 0x01: who10xx = 1001; break;
            case 0x02: who10xx = 1018; break;
            case 0x03: who10xx = 1004; break;
            case 0x04: who10xx = 1005; break;
            case 0x05: who10xx = 1027; break;
            case 0x06: who10xx = 1008; break;
            case 0x08: who10xx = 1022; break;
            case 0x0F: who10xx = 1013; break;
            default:   who10xx = 1000 + (des3 & 0x0F); break;
        }
        char where[20];
        if ((des3 >> 4) != 0 && (des2 & 0x80) != 0) {
            snprintf(where, sizeof(where), "%u#%u", (unsigned)(des2 & 0x7F), (unsigned)(des3 >> 4));
        } else {
            if (des2 == 0x00 && who10xx == 1004 && loc2 != 0x8C) {
                snprintf(where, sizeof(where), "#0");
            } else if (des2 == 0x00) {
                snprintf(where, sizeof(where), "0");
            } else if (who10xx == 1004 && des2 >= 1 && des2 <= 15) {
                snprintf(where, sizeof(where), "%u", (unsigned)des2);
            } else if (who10xx == 1018 && des2 >= 0x80 && des2 <= 0xAF) {
                unsigned prefix = (des2 < 0x90) ? 3U : ((des2 < 0xA0) ? 4U : 5U);
                snprintf(where, sizeof(where), "%u%u", prefix, (unsigned)(des2 & 0x0F));
            } else {
                tr_format_scs_addr(des2, where, sizeof(where));
            }
            if ((des3 >> 4) != 0) {
                size_t wl = strlen(where);
                snprintf(where + wl, sizeof(where) - wl, "#4#%02u", (unsigned)(des3 >> 4));
            }
        }
        if (loc1 == 0x33) {
            int req_dim = -1;
            switch (loc2) {
                case 0x80: req_dim = 1; break;
                case 0x81: req_dim = 2; break;
                case 0x82: req_dim = 3; break;
                case 0x83: req_dim = 4; break;
                case 0x84: req_dim = 5; break;
                case 0x85: req_dim = 6; break;
                case 0x86: req_dim = 7; break;
                case 0x87: req_dim = 8; break;
                case 0x88: req_dim = 9; break;
                case 0x89: req_dim = 11; break;
                case 0x8A: req_dim = 12; break;
                case 0x8B: req_dim = 30; break;
                case 0x8C: req_dim = 0; break;
                case 0x8D: req_dim = 35; break;
                case 0x8E: req_dim = 10; break;
                case 0x8F: req_dim = (who10xx == 1004) ? 20 : 11; break;
                default: break;
            }
            if (req_dim >= 0) {
                snprintf(out_own, out_cap, "*#%d*%s*%d##", who10xx, where, req_dim);
                return true;
            }
            return false;
        }
        switch (loc2) {
            case 0x80:
                snprintf(out_own, out_cap, "*#%d*%s*1*%u*%u*%u*%u##",
                         who10xx, where, (unsigned)arg, (unsigned)loc3,
                         (unsigned)(cmd >> 4), (unsigned)(cmd & 0x0F));
                return true;
            case 0x81:
                snprintf(out_own, out_cap, "*#%d*%s*2*%u*%u*%u##",
                         who10xx, where, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
                return true;
            case 0x82:
                snprintf(out_own, out_cap, "*#%d*%s*3*%u*%u*%u##",
                         who10xx, where, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
                return true;
            case 0x83:
            case 0x84:
                snprintf(out_own, out_cap, "*#%d*%s*%d*%u*%u*%u*%u*%u*%u##",
                         who10xx, where, (loc2 == 0x83) ? 4 : 5,
                         (unsigned)(loc3 >> 4), (unsigned)(loc3 & 0x0F),
                         (unsigned)(cmd >> 4), (unsigned)(cmd & 0x0F),
                         (unsigned)(arg >> 4), (unsigned)(arg & 0x0F));
                return true;
            case 0x85:
                snprintf(out_own, out_cap, "*#%d*%s*6*%u*%u*%u##",
                         who10xx, where, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
                return true;
            case 0x86:
            case 0x87:
            case 0x88:
            case 0x89:
            case 0x8A: {
                if (loc2 == 0x88) {
                    snprintf(out_own, out_cap, "*#%d*%s*9*%u*%u##",
                             who10xx, where, (unsigned)cmd, (unsigned)arg);
                    return true;
                }
                int dim = (loc2 == 0x86) ? 7 : ((loc2 == 0x87) ? 8 : ((loc2 == 0x89) ? 11 : 12));
                uint32_t bits24 = ((uint32_t)loc3 << 16) | ((uint32_t)cmd << 8) | arg;
                char bitstr[25];
                for (int b = 0; b < 24; ++b) {
                    bitstr[b] = ((bits24 >> (23 - b)) & 1u) ? '1' : '0';
                }
                bitstr[24] = '\0';
                snprintf(out_own, out_cap, "*#%d*%s*%d*%s##", who10xx, where, dim, bitstr);
                return true;
            }
            case 0x8B: {
                if (loc3 == 0x00 && (arg & 0x80) != 0 && cmd == 0x00) {
                    snprintf(out_own, out_cap, "*%d*14#%u*%s##", who10xx, (unsigned)(arg & 0x7F), where);
                    return true;
                }
                if (loc3 == 0xFF) {
                    snprintf(out_own, out_cap, "*#%d*%s*31*%u*%u*%u##",
                             who10xx, where, (unsigned)(arg & 0x7F), (unsigned)cmd,
                             (unsigned)((arg & 0x80) ? 1 : 0));
                    return true;
                }
                uint16_t keyo = (uint16_t)(((uint16_t)loc3 << 8) | cmd);
                snprintf(out_own, out_cap, "*#%d*%s*30*%u*%u*%u##",
                         who10xx, where, (unsigned)(arg & 0x7F), (unsigned)keyo,
                         (unsigned)((arg & 0x80) ? 1 : 0));
                return true;
            }
            case 0x8C: {
                if (cmd == 0x0F) {
                    uint8_t bus = (uint8_t)(loc3 >> 4);
                    uint8_t op = (uint8_t)(loc3 & 0x0F);
                    if (op == 0x00 || op == 0x01) {
                        if (arg == 0xFF) {
                            snprintf(out_own, out_cap, "*%d*104#%u*0##", who10xx, (unsigned)bus);
                            return true;
                        }
                        if (arg >= 1 && arg <= 64) {
                            snprintf(out_own, out_cap, "*%d*103#%u#%u*0##", who10xx, (unsigned)bus, (unsigned)arg);
                            return true;
                        }
                        snprintf(out_own, out_cap, "*%d*%d#%u*0##", who10xx, (op == 0) ? 100 : 101, (unsigned)bus);
                        return true;
                    }
                    if (op == 0x02) {
                        snprintf(out_own, out_cap, "*%d*102#%u#%u*0##", who10xx, (unsigned)bus, (unsigned)arg);
                        return true;
                    }
                }
                if (cmd == 0x0D) {
                    snprintf(out_own, out_cap, "*#%d*%s*90*%u*%u##",
                             who10xx, where, (unsigned)arg, (unsigned)loc3);
                    return true;
                }
                if (cmd == 0x01 && arg == 0x00) {
                    snprintf(out_own, out_cap, "*#%d*%s*0##", who10xx, where);
                    return true;
                }
                int what = -1;
                if (cmd == 0x01 && arg == 0xFF) what = 6;
                else if (cmd == 0x0C && (arg == 0x00 || arg == 0x03)) what = 80;
                else if (cmd == 0x00 && arg == 0x00) what = 1;
                else if (cmd == 0x00 && arg == 0xFF) what = 2;
                else if (cmd == 0x00 && arg == 0xFA) what = 3;
                else if (cmd == 0x00 && arg == 0xAA) what = 4;
                else if (cmd == 0x00 && arg == 0xAB) what = 52;
                else if (cmd == 0x00 && arg == 0xAC) what = 20;
                else if (cmd == 0x00 && arg == 0xEE) what = 51;
                else if (cmd == 0x00 && arg == 0xF0) what = 7;
                if (what > 0) {
                    const char *w = (what == 3 || what == 4 || what == 20 || what == 51 || what == 52) ? "0" : where;
                    snprintf(out_own, out_cap, "*%d*%d*%s##", who10xx, what, w);
                    return true;
                }
                return false;
            }
            case 0x8D: {
                if ((arg & 0x80) != 0) {
                    if (loc3 == 0xFF && (cmd == 0xFF || cmd == 0xFE)) {
                        snprintf(out_own, out_cap, "*#%d*%s*34*%u*1##",
                                 who10xx, where, (unsigned)(arg & 0x7F));
                        return true;
                    }
                    char tgt_w[12];
                    if (cmd == 0x00) {
                        snprintf(tgt_w, sizeof(tgt_w), "0");
                    } else if ((cmd & 0x80) != 0) {
                        snprintf(tgt_w, sizeof(tgt_w), "%u#%u", (unsigned)(cmd & 0x0F), (unsigned)(loc3 & 0x0F));
                    } else {
                        tr_format_scs_addr(cmd, tgt_w, sizeof(tgt_w));
                    }
                    uint8_t tgt_sys = (uint8_t)((loc3 >> 4) & 0x0F);
                    int tgt_who = (int)tgt_sys;
                    switch (tgt_sys) {
                        case 0x01: tgt_who = 1;  break;
                        case 0x02: tgt_who = (who10xx == 1018 || cmd >= 0x80) ? 18 : 3; break;
                        case 0x03: tgt_who = 4;  break;
                        case 0x04: tgt_who = 5;  break;
                        case 0x05: tgt_who = 27; break;
                        case 0x06: tgt_who = 8;  break;
                        case 0x08: tgt_who = 22; break;
                        case 0x09: tgt_who = 9;  break;
                        case 0x0F: tgt_who = 13; break;
                        default: break;
                    }
                    if (tgt_who == 18 && cmd != 0x00 && (cmd & 0x80) != 0 && cmd <= 0xAF) {
                        unsigned prefix = (cmd < 0x90) ? 3U : ((cmd < 0xA0) ? 4U : 5U);
                        snprintf(tgt_w, sizeof(tgt_w), "%u%u", prefix, (unsigned)(cmd & 0x0F));
                    }
                    snprintf(out_own, out_cap, "*#%d*%s*32#%u*%d*%s##",
                             who10xx, where, (unsigned)(arg & 0x7F),
                             tgt_who, tgt_w);
                    return true;
                }
                int dim = (cmd == 0xFF && arg == 0xFF) ? 39 : 35;
                snprintf(out_own, out_cap, "*#%d*%s*%d#%u#%u*%u##",
                         who10xx, where, dim, (unsigned)cmd, (unsigned)arg, (unsigned)loc3);
                return true;
            }
            case 0x8E:
                snprintf(out_own, out_cap, "*#%d*%s*10*%u*%u*%u##",
                         who10xx, where, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
                return true;
            case 0x8F: {
                if (who10xx == 1004) {
                    if (loc3 == 0x64) {
                        snprintf(out_own, out_cap, "*#1004*%s*23*%u*%u##",
                                 (des2 == 0) ? "#0" : where, (unsigned)cmd, (unsigned)arg);
                        return true;
                    }
                    int dim = (loc3 > 0x7F) ? 22 : 21;
                    int z = (int)(loc3 & 0x7F);
                    if (z < 0 || z > 99 || (dim == 21 && z == 0)) return false;
                    uint16_t bits16 = (uint16_t)(((uint16_t)cmd << 8) | arg);
                    char bitstr[17];
                    for (int b = 0; b < 16; ++b) {
                        bitstr[b] = ((bits16 >> (15 - b)) & 1u) ? '1' : '0';
                    }
                    bitstr[16] = '\0';
                    snprintf(out_own, out_cap, "*#1004*#%d*%d*%s##", z, dim, bitstr);
                    return true;
                }
                snprintf(out_own, out_cap, "*#%d*%s*11*%u*%u*%u##",
                         who10xx, where, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
                return true;
            }
            case 0xB0:
                if (loc3 == 0x00 && cmd == 0x99 && (arg == 0x00 || arg == 0x0F)) {
                    snprintf(out_own, out_cap, "*%d*%d*%s##", who10xx, (arg == 0x00) ? 1000 : 1001, where);
                    return true;
                }
                return false;
            case 0x01:
            case 0x02:
            case 0x05: {
                int what = (loc2 == 0x01) ? 60 : ((loc2 == 0x02) ? 61 : 63);
                snprintf(out_own, out_cap, "*%d*%d#%u*%s##", who10xx, what, (unsigned)loc3, where);
                return true;
            }
            case 0x03:
            case 0x04:
                snprintf(out_own, out_cap, "*#%d*%s*62*%u*%u##",
                         who10xx, where, (unsigned)loc3, (unsigned)cmd);
                return true;
            case 0xFE:
            case 0xFF:
                snprintf(out_own, out_cap, "*#%d*%s*64*%u*%u*%u##",
                         who10xx, where, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
                return true;
            default:
                break;
        }
    }

    /* WHO=10xx WHAT=4: D1 00 <SYS> 32 8C 00 00 AA */
    if (des1 == 0xD1 && loc1 == 0x32 && loc2 == 0x8C && arg == 0xAA) {
        int who10xx = 1000;
        switch (des3) {
            case 0x01: who10xx = 1001; break;
            case 0x02: who10xx = 1018; break;
            case 0x03: who10xx = 1004; break;
            case 0x04: who10xx = 1005; break;
            case 0x05: who10xx = 1027; break;
            case 0x06: who10xx = 1008; break;
            case 0x08: who10xx = 1022; break;
            case 0x0F: who10xx = 1013; break;
            default:   who10xx = 1000 + (des3 & 0x0F); break;
        }
        snprintf(out_own, out_cap, "*%d*4*0##", who10xx);
        return true;
    }

    /* Sound Diffusion WHO=22 Extended: RDS (31/32), Preset (55..59), Tones/Balance/3D/Loudness (0x34 07/08/0C) */
    if ((des1 == 0xD2 || des1 == 0xD5) && (des3 & 0xF0) == 0x80) {
        uint8_t r = (uint8_t)(des3 & 0x0F);
        uint8_t tp = (des1 == 0xD2) ? 0x0B : ((r == 0x01) ? 0x0A : 0x09);
        char s_where[24];
        if (format_who22_where(tp, des2, r, s_where, sizeof(s_where))) {
            if (loc1 == 0x35 && loc2 == 0x01 && (loc3 == 0x41 || loc3 == 0x42)) {
                snprintf(out_own, out_cap, "*22*%d*%s##", (loc3 == 0x41) ? 31 : 32, s_where);
                return true;
            }
            if ((loc1 == 0x32 || loc1 == 0x34) && loc2 == 0x02) {
                int raw = ((int)cmd << 8) | arg;
                if (raw >= 0x1B30) {
                    int freq = 87000 + ((raw - 0x1B30) * 50) / 4;
                    if (loc3 == 0x0F) {
                        snprintf(out_own, out_cap, "*#22*%s*5*1*%d##", s_where, freq);
                        return true;
                    }
                    if (loc3 <= 0x0E) {
                        snprintf(out_own, out_cap, "*#22*%s*11*1*%d*%u##",
                                 s_where, freq, (unsigned)(loc3 + 1));
                        return true;
                    }
                }
            }
            if ((loc1 == 0x32 || loc1 == 0x34) && (loc2 == 0x09 || loc2 == 0x0A || loc2 == 0x0B)) {
                int eq = (int)(loc2 - 0x08);
                if (loc2 == 0x08 && (loc1 == 0x04 || loc1 == 0x34)) {
                snprintf(out_own, out_cap, "*#4*%u*60*%u##", (unsigned)des2, (unsigned)arg);
                return true;
            }
            if (loc2 == 0x0B) {
                    snprintf(out_own, out_cap, "*#22*%s*21#3*%u*%u##",
                             s_where, (unsigned)loc3, (unsigned)cmd);
                } else {
                    snprintf(out_own, out_cap, "*#22*%s*21#%d*%u*%u*%u##",
                             s_where, eq, (unsigned)loc3, (unsigned)cmd, (unsigned)arg);
                }
                return true;
            }
            if ((loc1 == 0x32 || loc1 == 0x34) && loc2 == 0x07) {
                if (loc3 != 0xC0) {
                    if (loc1 == 0x32 && (loc3 & 0xC0)) {
                        snprintf(out_own, out_cap, "*22*%d#%u*%s##",
                                 (loc3 & 0x80) ? 41 : 40, (unsigned)(loc3 & 0x3F), s_where);
                    } else {
                        snprintf(out_own, out_cap, "*#22*%s*2*%u##", s_where, (unsigned)loc3);
                    }
                    return true;
                }
                if (cmd != 0xC0) {
                    if (loc1 == 0x32 && (cmd & 0xC0)) {
                        snprintf(out_own, out_cap, "*22*%d#%u*%s##",
                                 (cmd & 0x80) ? 39 : 38, (unsigned)(cmd & 0x3F), s_where);
                    } else {
                        snprintf(out_own, out_cap, "*#22*%s*3*%u##", s_where, (unsigned)cmd);
                    }
                    return true;
                }
                if (arg != 0xC0) {
                    if (loc1 == 0x32 && (arg & 0xC0)) {
                        snprintf(out_own, out_cap, "*22*%d#%u*%s##",
                                 (arg & 0x80) ? 37 : 36, (unsigned)(arg & 0x3F), s_where);
                    } else {
                        snprintf(out_own, out_cap, "*#22*%s*4*%u##", s_where, (unsigned)arg);
                    }
                    return true;
                }
            }
            if ((loc1 == 0x32 || loc1 == 0x34) && loc2 == 0x08) {
                if (loc1 == 0x32 && (loc3 & 0xC0)) {
                    snprintf(out_own, out_cap, "*22*%d#%u*%s##",
                             (loc3 & 0x80) ? 43 : 42, (unsigned)(loc3 & 0x3F), s_where);
                } else {
                    snprintf(out_own, out_cap, "*#22*%s*17*%u##", s_where, (unsigned)loc3);
                }
                return true;
            }
            if ((loc1 == 0x32 || loc1 == 0x34) && loc2 == 0x0C) {
                if (loc3 == 0x33 && loc1 == 0x32) {
                    if (arg == 0xC1 || arg == 0xC2 || arg == 0xC3 || arg == 0xC4) {
                        int w = (arg == 0xC1) ? 55 : (arg == 0xC2 ? 56 : (arg == 0xC3 ? 58 : 59));
                        snprintf(out_own, out_cap, "*22*%d*%s##", w, s_where);
                        return true;
                    }
                    snprintf(out_own, out_cap, "*22*57#%u*%s##", (unsigned)arg, s_where);
                    return true;
                }
                if (loc3 == 0x33 && loc1 == 0x34) {
                    snprintf(out_own, out_cap, "*#22*%s*19*%u##", s_where, (unsigned)arg);
                    return true;
                }
                if ((loc3 & 0xF0) == 0x30 && arg == 0x80) {
                    snprintf(out_own, out_cap, "*#22*%s*20*%u##", s_where, (unsigned)(loc3 & 0x0F));
                    return true;
                }
                if (loc3 == 0x35) {
                    snprintf(out_own, out_cap, "*#22*%s*18*%u##", s_where, (unsigned)cmd);
                    return true;
                }
            }
        }
    }

    /* Sound Diffusion WHO=16 Extended (MH202 bt_difson: D1 <S> F8 ...) */
    if (des1 == 0xD1 && des3 == 0xF8) {
        if (loc1 == 0x35 && loc2 == 0x01 && (loc3 == 0x41 || loc3 == 0x42)) {
            snprintf(out_own, out_cap, "*16*%d*11%u##", (loc3 == 0x41) ? 101 : 102, (unsigned)des2);
            return true;
        }
        if (loc1 == 0x34 && loc2 == 0x02) {
            int raw = ((int)cmd << 8) | arg;
            if (raw >= 0x1B30) {
                int freq = 87000 + ((raw - 0x1B30) * 50) / 4;
                if (loc3 == 0x0F) {
                    snprintf(out_own, out_cap, "*#16*11%u*6*%d##", (unsigned)des2, freq);
                    return true;
                }
                if (loc3 <= 0x04) {
                    snprintf(out_own, out_cap, "*#16*11%u*9*%d*%u##", (unsigned)des2, freq, (unsigned)(loc3 + 1));
                    return true;
                }
            }
        }
        if (loc1 == 0x34 && loc2 == 0x03 && loc3 == 0x01) {
            uint32_t v = ((uint32_t)cmd << 8) | arg;
            snprintf(out_own, out_cap, "*#16*1000*11*%u##", (unsigned)v);
            return true;
        }
    }

    return false;
}
