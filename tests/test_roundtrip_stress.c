#include "own_protocol.h"
#include "scs_translator.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rng_state = 0x12345678u;
static uint32_t next_u32(void) {
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

static void check_roundtrip(const char *own_in, const char *expected_out_or_null) {
    own_frame_t f1;
    assert(own_parse_frame(own_in, &f1));
    own_to_scs_result_t res;
    assert(own_to_scs(&f1, &res));
    if (res.handled_locally) {
        assert(res.local_reply[0] != '\0');
        return;
    }
    assert(res.frame_count >= 1);
    char out_own[OWN_MAX_FRAME_LEN];
    if (!scs_to_own(&res.frames[0], out_own, sizeof(out_own))) {
        fprintf(stderr, "ROUNDTRIP RX FAIL: in=%s\n", own_in);
        assert(0);
    }
    const char *exp = expected_out_or_null ? expected_out_or_null : own_in;
    if (strcmp(out_own, exp) != 0) {
        fprintf(stderr, "ROUNDTRIP MISMATCH: in=%s expected=%s got=%s\n", own_in, exp, out_own);
        assert(0);
    }
    own_frame_t f2;
    assert(own_parse_frame(out_own, &f2));
}

static void test_who0_stress(void) {
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int a = 1 + (int)(next_u32() % 9);
        int pl = 1 + (int)(next_u32() % 9);
        char wbuf[16];
        snprintf(wbuf, sizeof(wbuf), "%d%d", a, pl);
        int kind = (int)(next_u32() % 6);
        if (kind == 0) {
            snprintf(buf, sizeof(buf), "*0*42*%s##", wbuf);
        } else if (kind == 1) {
            snprintf(buf, sizeof(buf), "*0*43*%s##", wbuf);
        } else if (kind == 2) {
            snprintf(buf, sizeof(buf), "*0*44*%s##", wbuf);
        } else {
            int base = (kind == 3) ? 40 : (kind == 4 ? 41 : 42);
            int sub = 1 + (int)(next_u32() % 31);
            snprintf(buf, sizeof(buf), "*0*%d#%d*%s##", base, sub, wbuf);
        }
        check_roundtrip(buf, NULL);
    }
}

static void test_who1_who2_stress(void) {
    char buf[64], exp[64];
    for (int i = 0; i < 1000; ++i) {
        int a = 1 + (int)(next_u32() % 15);
        int pl = (int)(next_u32() % 16);
        if ((a == 9 && pl == 11) || (a == 11 && (pl == 1 || pl == 3 || pl == 5 || pl == 8))) {
            a = 1; pl = 1; /* Avoid SCS reserved DES bytes 0x9B/0xB1/0xB3/0xB5/0xB8 */
        }
        char wbuf[16];
        if (a < 10 && pl < 10) snprintf(wbuf, sizeof(wbuf), "%d%d", a, pl);
        else snprintf(wbuf, sizeof(wbuf), "%02d%02d", a, pl);

        int mode = (int)(next_u32() % 4);
        if (mode == 0) {
            int what = (int)(next_u32() % 2);
            snprintf(buf, sizeof(buf), "*1*%d*%s##", what, wbuf);
            snprintf(exp, sizeof(exp), "*1*1000#%d*%s##", what, wbuf);
            check_roundtrip(buf, exp);
        } else if (mode == 1) {
            int what = 2 + (int)(next_u32() % 9);
            snprintf(buf, sizeof(buf), "*1*%d*%s##", what, wbuf);
            snprintf(exp, sizeof(exp), "*1*1000#%d*%s##", what, wbuf);
            check_roundtrip(buf, exp);
        } else if (mode == 2) {
            int what = 11 + (int)(next_u32() % 8);
            snprintf(buf, sizeof(buf), "*1*%d*%s##", what, wbuf);
            snprintf(exp, sizeof(exp), "*1*1000#%d*%s##", what, wbuf);
            check_roundtrip(buf, exp);
        } else {
            int pos = (int)(next_u32() % 101);
            int slat = (int)(next_u32() % 101);
            int m = 1 + (int)(next_u32() % 3);
            snprintf(buf, sizeof(buf), "*#2*%s*#11*%d*%d*%d##", wbuf, pos, slat, m);
            snprintf(exp, sizeof(exp), "*#2*%s*10*%d*%d*%d##", wbuf, pos, slat, m);
            check_roundtrip(buf, exp);
        }
    }
}

static void test_who3_stress(void) {
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int what = (int)(next_u32() % 4);
        int where = (int)(next_u32() % 256);
        snprintf(buf, sizeof(buf), "*3*%d*%d##", what, where);
        check_roundtrip(buf, NULL);
    }
}

static void test_who4_stress(void) {
    char buf[64];
    char exp[64];
    static const int whats[] = {0, 1, 39, 40, 41, 42, 43, 44, 102, 103, 202, 203, 302, 303};
    for (int i = 0; i < 1000; ++i) {
        int z = 1 + (int)(next_u32() % 99);
        int kind = (int)(next_u32() % 3);
        if (kind == 0) {
            int w = whats[next_u32() % (sizeof(whats) / sizeof(whats[0]))];
            snprintf(buf, sizeof(buf), "*4*%d*%d##", w, z);
            /* Individual zone SCS 93 <z> 30 0F is shared for Thermal Protection (103/203/303 -> 303). */
            if (w == 103 || w == 203) {
                snprintf(exp, sizeof(exp), "*4*303*%d##", z);
                check_roundtrip(buf, exp);
            } else {
                check_roundtrip(buf, NULL);
            }
        } else if (kind == 1) {
            int tenths = 50 + (int)(next_u32() % 70) * 5;
            int mode = 1 + (int)(next_u32() % 3);
            snprintf(buf, sizeof(buf), "*#4*%d*#14*%04d*%d##", z, tenths, mode);
            check_roundtrip(buf, NULL);
        } else {
            int scen = 4001 + (int)(next_u32() % 2);
            int sub = 1 + (int)(next_u32() % 99);
            int zb = 1 + (int)(next_u32() % 9);
            snprintf(buf, sizeof(buf), "*4*%d#%d*%d#%d##", scen, sub, z, zb);
            check_roundtrip(buf, NULL);
        }
    }
}

static void test_who5_stress(void) {
    static const int w5_valid[] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,26,27,31};
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int what = w5_valid[next_u32() % (sizeof(w5_valid) / sizeof(w5_valid[0]))];
        int z = 1 + (int)(next_u32() % 99);
        snprintf(buf, sizeof(buf), "*5*%d*#%d##", what, z);
        check_roundtrip(buf, NULL);
    }
}

static void test_who6_who8_stress(void) {
    char buf[64];
    static const int w6[] = {9, 10, 11, 12, 23};
    for (int i = 0; i < 1000; ++i) {
        int w = w6[next_u32() % (sizeof(w6) / sizeof(w6[0]))];
        int pe = (int)(next_u32() % 256);
        snprintf(buf, sizeof(buf), "*6*%d*%d##", w, pe);
        check_roundtrip(buf, NULL);
    }
    for (int i = 0; i < 1000; ++i) {
        int pe = (int)(next_u32() % 256);
        snprintf(buf, sizeof(buf), "*8*9*%d##", pe);
        own_frame_t f;
        assert(own_parse_frame(buf, &f));
        own_to_scs_result_t res;
        assert(own_to_scs(&f, &res));
        assert(res.frame_count == 1);
    }
}

static void test_who9_stress(void) {
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int what = (int)(next_u32() % 11);
        int where = (int)(next_u32() % 16);
        snprintf(buf, sizeof(buf), "*9*%d*%d##", what, where);
        check_roundtrip(buf, NULL);
    }
}

static void test_who13_who14_who17_stress(void) {
    char buf[64];
    static const int d13[] = {0, 1, 12, 15, 16, 17, 22};
    for (int i = 0; i < 1000; ++i) {
        int d = d13[next_u32() % (sizeof(d13) / sizeof(d13[0]))];
        snprintf(buf, sizeof(buf), "*#13**%d##", d);
        check_roundtrip(buf, NULL);

        int a = 1 + (int)(next_u32() % 15);
        int pl = (int)(next_u32() % 16);
        if ((a == 9 && pl == 11) || (a == 11 && (pl == 1 || pl == 3 || pl == 5 || pl == 8))) {
            a = 1; pl = 1; /* Avoid SCS reserved DES bytes 0x9B/0xB1/0xB3/0xB5/0xB8 */
        }
        char wbuf[16];
        if (a < 10 && pl < 10) snprintf(wbuf, sizeof(wbuf), "%d%d", a, pl);
        else snprintf(wbuf, sizeof(wbuf), "%02d%02d", a, pl);
        int lock_v = (int)(next_u32() % 2);
        snprintf(buf, sizeof(buf), "*14*%d*%s##", lock_v, wbuf);
        check_roundtrip(buf, NULL);

        int id = 1 + (int)(next_u32() % 300);
        int w17 = (int)(next_u32() % 2) ? 1 : 2;
        snprintf(buf, sizeof(buf), "*17*3*%d##", id);
        check_roundtrip(buf, NULL);
        snprintf(buf, sizeof(buf), "*17*%d*%d##", w17, id);
        check_roundtrip(buf, NULL);
    }
}

static void test_who15_stress(void) {
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int a = 1 + (int)(next_u32() % 15);
        int pl = (int)(next_u32() % 16);
        if ((a == 9 && pl == 11) || (a == 11 && (pl == 1 || pl == 3 || pl == 5 || pl == 8))) {
            a = 1; pl = 1; /* Avoid SCS reserved DES bytes 0x9B/0xB1/0xB3/0xB5/0xB8 */
        }
        char wbuf[16];
        if (a < 10 && pl < 10) snprintf(wbuf, sizeof(wbuf), "%d%d", a, pl);
        else snprintf(wbuf, sizeof(wbuf), "%02d%02d", a, pl);
        int btn = (int)(next_u32() % 32);
        if (next_u32() % 2 == 0) {
            snprintf(buf, sizeof(buf), "*15*%02d*%s##", btn, wbuf);
        } else {
            int mode = 1 + (int)(next_u32() % 3);
            snprintf(buf, sizeof(buf), "*15*%02d#%d*%s##", btn, mode, wbuf);
        }
        check_roundtrip(buf, NULL);
    }
}

static void test_who16_stress(void) {
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int s = 1 + (int)(next_u32() % 9);
        int w = (next_u32() % 2 == 0) ? 101 : 102;
        snprintf(buf, sizeof(buf), "*16*%d*11%d##", w, s);
        check_roundtrip(buf, NULL);
    }
}

static void test_who18_stress(void) {
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int a = 70 + (int)(next_u32() % 10);
        int b = (int)(next_u32() % 4);
        snprintf(buf, sizeof(buf), "*#18*%d#%d*113##", a, b);
        own_frame_t f;
        assert(own_parse_frame(buf, &f));
        own_to_scs_result_t res;
        assert(own_to_scs(&f, &res));
        assert(res.frame_count == 1);
        res.frames[0].bytes[4] = 0x34; /* simulated answer */
        res.frames[0].bytes[7] = 0x01;
        res.frames[0].bytes[8] = 0xF4;
        char out[64];
        assert(scs_to_own(&res.frames[0], out, sizeof(out)));
        char exp[64];
        snprintf(exp, sizeof(exp), "*#18*%d#%d*113*500##", a, b);
        assert(strcmp(out, exp) == 0);
    }
}

static void test_who22_stress(void) {
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int a = 1 + (int)(next_u32() % 9);
        int step = 1 + (int)(next_u32() % 15);
        int kind = (int)(next_u32() % 4);
        if (kind == 0) {
            snprintf(buf, sizeof(buf), "*22*3#%d*4#%d##", step, a);
        } else if (kind == 1) {
            snprintf(buf, sizeof(buf), "*22*17#%d*4#%d##", 1 + (int)(next_u32() % 6), a);
        } else if (kind == 2) {
            snprintf(buf, sizeof(buf), "*22*31*5#2#%d##", a);
        } else {
            snprintf(buf, sizeof(buf), "*22*55*4#%d##", a);
        }
        check_roundtrip(buf, NULL);
    }
}

static void test_who25_stress(void) {
    char buf[64];
    for (int i = 0; i < 1000; ++i) {
        int obj = (int)(next_u32() % 256);
        if (next_u32() % 2 == 0) {
            int btn = (int)(next_u32() % 16);
            int w = 21 + (int)(next_u32() % 8);
            snprintf(buf, sizeof(buf), "*25*%d#%d*2%d##", w, btn, obj);
            check_roundtrip(buf, NULL);
        } else {
            int btn = (int)(next_u32() % 16);
            int step = 1 + (int)(next_u32() % 16);
            int w = (next_u32() % 2 == 0) ? 13 : 14;
            snprintf(buf, sizeof(buf), "*25*%d#%d#%d*1%d##", w, btn, step, obj);
            check_roundtrip(buf, NULL);
        }
    }
}

int main(void) {
    test_who0_stress();
    test_who1_who2_stress();
    test_who3_stress();
    test_who4_stress();
    test_who5_stress();
    test_who6_who8_stress();
    test_who9_stress();
    test_who13_who14_who17_stress();
    test_who15_stress();
    test_who16_stress();
    test_who18_stress();
    test_who22_stress();
    test_who25_stress();
    printf("ALL 1000-CYCLE ROUND-TRIP STRESS TESTS PASSED!\n");
    return 0;
}
