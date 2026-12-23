#include "own_protocol.h"
#include "own_hmac.h"
#include "scs_translator.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static void assert_std_frame(const scs_frame_t *f, uint8_t des, uint8_t loc, uint8_t cmd, uint8_t arg) {
    assert(f->len == SCS_STD_LEN);
    assert(f->bytes[0] == 0xA8);
    assert(f->bytes[1] == des);
    assert(f->bytes[2] == loc);
    assert(f->bytes[3] == cmd);
    assert(f->bytes[4] == arg);
    assert(f->bytes[5] == (uint8_t)(des ^ loc ^ cmd ^ arg));
    assert(f->bytes[6] == 0xA3);
}

static void assert_ext_frame(const scs_frame_t *f, uint8_t b1, uint8_t b2, uint8_t b3, uint8_t b4,
                             uint8_t b5, uint8_t b6, uint8_t b7, uint8_t b8) {
    assert(f->len == SCS_EXT_LEN);
    assert(f->bytes[0] == 0xA8);
    assert(f->bytes[1] == b1);
    assert(f->bytes[2] == b2);
    assert(f->bytes[3] == b3);
    assert(f->bytes[4] == b4);
    assert(f->bytes[5] == b5);
    assert(f->bytes[6] == b6);
    assert(f->bytes[7] == b7);
    assert(f->bytes[8] == b8);
    assert(f->bytes[9] == scs_checksum(f->bytes, SCS_EXT_LEN));
    assert(f->bytes[10] == 0xA3);
}

static void test_who1_lights(void) {
    own_frame_t own;
    own_to_scs_result_t res;

    assert(own_parse_frame("*1*1*32##", &own));
    assert(own_to_scs(&own, &res));
    assert(res.frame_count == 1);
    assert_std_frame(&res.frames[0], 0x32, 0x00, 0x12, 0x00);

    assert(own_parse_frame("*1*0*32##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x32, 0x00, 0x12, 0x01);

    /* Dimmer 80% (WHAT=9 -> 0x8D) */
    assert(own_parse_frame("*1*9*21##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x21, 0x00, 0x12, 0x8D);

    /* Broadcast off */
    assert(own_parse_frame("*1*0*0##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB1, 0x00, 0x12, 0x01);

    /* Area 1 */
    assert(own_parse_frame("*1*1*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB3, 0x01, 0x12, 0x00);

    /* Status request */
    assert(own_parse_frame("*#1*32##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x32, 0x00, 0x15, 0x00);

    /* Group 4 ON / OFF (verified against F461 QEMU: @W4B5041200 / @W4B5041201) */
    assert(own_parse_frame("*1*1*#4##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB5, 0x04, 0x12, 0x00);

    assert(own_parse_frame("*1*0*#4##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB5, 0x04, 0x12, 0x01);
}

static void test_who2_shutters(void) {
    own_frame_t own;
    own_to_scs_result_t res;

    assert(own_parse_frame("*2*1*91##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x91, 0x00, 0x12, 0x08);

    assert(own_parse_frame("*2*2*91##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x91, 0x00, 0x12, 0x09);

    assert(own_parse_frame("*2*0*91##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x91, 0x00, 0x12, 0x0A);
}

static void test_who4_thermo(void) {
    own_frame_t own;
    own_to_scs_result_t res;

    /* Queries */
    assert(own_parse_frame("*#4*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x01, 0x30, 0x00);

    assert(own_parse_frame("*#4*1*11##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x01, 0x30, 0x0B);

    assert(own_parse_frame("*#4*1*12##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x01, 0x30, 0x12);

    assert(own_parse_frame("*#4*1*14##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x01, 0x30, 0x0E);

    assert(own_parse_frame("*#4*2*19##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x02, 0x30, 0x13);

    assert(own_parse_frame("*#4*1*20##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xA9, 0x01, 0x30, 0x10);

    /* Mode commands (verified against F461 QEMU) */
    assert(own_parse_frame("*4*1*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x93, 0x01, 0x30, 0x00);

    assert(own_parse_frame("*4*0*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x93, 0x01, 0x30, 0x01);

    assert(own_parse_frame("*4*202*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x93, 0x01, 0x30, 0x03);

    assert(own_parse_frame("*4*103*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x93, 0x01, 0x30, 0x0F);

    assert(own_parse_frame("*4*303*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x93, 0x01, 0x30, 0x0F);

    /* Setpoint writes (*#4*Z*#14*TTTT*M##) */
    assert(own_parse_frame("*#4*1*#14*0215*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x90, 0x01, 0x30, 0x2B);

    assert(own_parse_frame("*#4*1*#14*0215*2##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x91, 0x01, 0x30, 0x2B);

    assert(own_parse_frame("*#4*1*#14*0195*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x90, 0x01, 0x30, 0x27);

    /* Non-0.5C step (21.1C = 211) MUST be rejected instead of silently rounding */
    assert(own_parse_frame("*#4*1*#14*0211*1##", &own));
    assert(!own_to_scs(&own, &res));

    /* Global / central unit */
    assert(own_parse_frame("*4*1*0##", &own));
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD2, 0x00, 0x03, 0x02, 0xC1, 0xF0, 0x00, 0x00);
}

static void test_who9_aux(void) {
    own_frame_t own;
    own_to_scs_result_t res;

    assert(own_parse_frame("*9*1*2##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB0, 0x00, 0x9A, 0x24);
}

static void test_who13_and_10xx(void) {
    own_frame_t own;
    own_to_scs_result_t res;

    /* F461 real gateway identification: WHO=13 dim 15 = 200, WHO=1013 dim 1 = 134*15*5*0 */
    assert(own_parse_frame("*#13**15##", &own));
    assert(own_to_scs(&own, &res));
    assert(res.handled_locally);
    assert(strstr(res.local_reply, "*#13**15*250##") != NULL);

    assert(own_parse_frame("*#1013**1##", &own));
    assert(own_to_scs(&own, &res));
    assert(res.handled_locally);
    assert(strstr(res.local_reply, "*#1013**1*134*15*5*0##") != NULL);

    assert(own_parse_frame("*#1013*0*1##", &own));
    assert(own_to_scs(&own, &res));
    assert(res.handled_locally);
    assert(strstr(res.local_reply, "*#1013**1*134*15*5*0##") != NULL);

    /* Config WHO bitmask */
    assert(own_is_config_who(1000));
    assert(own_is_config_who(1001));
    assert(own_is_config_who(1004));
    assert(own_is_config_who(1005));
    assert(own_is_config_who(1008));
    assert(own_is_config_who(1013));
    assert(own_is_config_who(1018));
    assert(own_is_config_who(1022));
    assert(own_is_config_who(1027));
    assert(!own_is_config_who(1002));

    /* Extended 8-byte payload frames for 10xx (verified against F461 QEMU) */
    assert(own_parse_frame("*#1001*11*0##", &own));
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x01, 0x00);

    assert(own_parse_frame("*#1001*11*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x80, 0x00, 0x00, 0x00);

    assert(own_parse_frame("*#1001*11*2##", &own));
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x81, 0x00, 0x00, 0x00);

    assert(own_parse_frame("*#1001*11*5##", &own));
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x84, 0x00, 0x00, 0x00);

    assert(own_parse_frame("*#1013*0*0##", &own));
    assert(own_to_scs(&own, &res));
    assert(res.handled_locally);

    assert(own_parse_frame("*1001*1*11##", &own));
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x00, 0x00);

    assert(own_parse_frame("*1001*2*11##", &own));
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x00, 0xFF);

    assert(own_parse_frame("*1001*3*11##", &own));
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x00, 0xFA);

    /* WHO=0 Scenario & WHO=15 CEN */
    assert(own_parse_frame("*0*1*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x01, 0x00, 0x14, 0x01);

    assert(own_parse_frame("*15*01*1##", &own));
    assert(own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xCD, 0x01, 0x14, 0x01);
}

static void test_hostile_parser_and_hmac(void) {
    own_frame_t own;

    /* Overlong WHAT (33+ chars ending in '1') MUST be rejected, never truncated to 0 */
    assert(!own_parse_frame("*1*0000000000000000000000000000000001*11##", &own));
    /* Overlong WHERE (>63 chars) MUST be rejected */
    assert(!own_parse_frame("*1*1*00000000000000000000000000000000000000000000000000000000000000001##", &own));
    /* Excess tokens (>24) or excess dimension values (>16) MUST be rejected */
    assert(!own_parse_frame("*#1*1*1*2*3*4*5*6*7*8*9*10*11*12*13*14*15*16*17*18##", &own));
    /* 4-field *WHO*WHAT*WHERE*WHEN## parsing, and translator rejects unscheduled WHEN safely */
    assert(own_parse_frame("*1*1*11*05##", &own));
    assert(strcmp(own.when, "05") == 0);
    own_to_scs_result_t res;
    assert(!own_to_scs(&own, &res));

    /* SHA-256 test vector ("abc") */
    char sha[65];
    own_sha256_hex((const uint8_t *)"abc", 3, sha);
    assert(strcmp(sha, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    /* Real BTicino F461_020011 live-captured *98*2## vector (verified against openserver) */
    const char *f461_pwd = "TestHmacF461";
    const char *f461_ra = "bec89e559120f97f07c174513cf86b3b0049dd7f3819cee4fc37e86dde089c21";
    const char *f461_rb = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    char rb_dig[129], c_dig_dig[129], c_frame[300], s_frame[140], srv_hex[65];
    assert(own_hex_to_digits(f461_rb, rb_dig, sizeof(rb_dig)));
    assert(own_hex_to_digits("37cce50a36f695345924136eba759fc2060458661a39f07ef0b16e2cdb6788a4",
                             c_dig_dig, sizeof(c_dig_dig)));
    snprintf(c_frame, sizeof(c_frame), "*#%s*%s##", rb_dig, c_dig_dig);
    assert(own_hmac_verify_and_prove(f461_pwd, f461_ra, c_frame, s_frame, sizeof(s_frame)));
    assert(strlen(s_frame) == 132 && strncmp(s_frame, "*#", 2) == 0);
    assert(own_digits_to_hex(s_frame + 2, srv_hex, sizeof(srv_hex)) == false); /* trailing ## */
    char s_digits[129];
    memcpy(s_digits, s_frame + 2, 128);
    s_digits[128] = '\0';
    assert(own_digits_to_hex(s_digits, srv_hex, sizeof(srv_hex)));
    assert(strcmp(srv_hex, "fb3e5ec4dacee86b7eabf21cc5d864798dfe7e05c2f6966efda0ff12d952a718") == 0);
    assert(!own_hmac_verify_and_prove("wrong", f461_ra, c_frame, s_frame, sizeof(s_frame)));
}

static void test_scs_to_own(void) {
    scs_frame_t scs;
    char own_buf[128];

    scs_build_std(&scs, 0xB8, 0x32, 0x12, 0x00);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*1*1*32##") == 0);

    scs_build_std(&scs, 0xB4, 0x01, 0x30, 0xF4);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#4*1*0*0244##") == 0);

    scs_build_std(&scs, 0xB5, 0x01, 0x30, 0x43);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#4*1*0*0323##") == 0);

    scs_build_std(&scs, 0xB4, 0xC1, 0x49, 0x00);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*5*5*##") == 0);

    scs_build_ext(&scs, 0xD2, 0x01, 0x03, 0x34, 0x13, 0x01, 0x01, 0x00);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#4*1*19*0*0##") == 0);

    scs_build_std(&scs, 0xB8, 0x01, 0x17, 0x04);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*0*4*01##") == 0);

    scs_build_std(&scs, 0xCD, 0x02, 0x14, 0x05);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*15*05*02##") == 0);

    scs_build_std(&scs, 0xB0, 0x00, 0x9A, 0x24);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*9*1*2##") == 0);

    scs_build_std(&scs, 0xB7, 0x01, 0x30, 0x00);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*1*20*1##") == 0);
    scs_build_std(&scs, 0xB7, 0x01, 0x30, 0xF0);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*4*1*1##") == 0);

    scs_build_ext(&scs, 0xEC, 0x01, 0x00, 0x00, 0x11, 0x00, 0x12, 0x00);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*1*1000#1*11#4#01##") == 0);

    scs_build_ext(&scs, 0xD2, 0x01, 0x03, 0x34, 0x04, 0x02, 0x01, 0x00);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#4*1*8#3*0005##") == 0);

    scs_build_ext(&scs, 0xD1, 0x11, 0x01, 0x42, 0x81, 0x02, 0x00, 0x0B);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#1001*11*2*2*0*11##") == 0);
}

static void test_all_extended_whos(void) {
    own_frame_t own;
    own_to_scs_result_t res;
    scs_frame_t scs;
    char own_buf[128];

    /* WHO=0 Scenarios */
    assert(own_parse_frame("*0*40#1*1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x01, 0x00, 0x1C, 0x41);
    assert(own_parse_frame("*0*42*1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x01, 0x00, 0x1C, 0x00);

    /* WHO=1 F422 bus + blink + dim req */
    assert(own_parse_frame("*1*1*11#4#01##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x01, 0x00, 0x00, 0x11, 0x00, 0x12, 0x00);
    assert(own_parse_frame("*1*30*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x11, 0x00, 0x12, 0x03);
    assert(own_parse_frame("*#2*21*10##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x43, 0x09, 0x00, 0x00, 0x00);

    /* WHO=3 Load Control & WHO=5 Alarm */
    assert(own_parse_frame("*3*0*10##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x9B, 0x0A, 0x12, 0x01);
    assert(own_parse_frame("*5*1*0##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 0xC1, 0x49, 0x00);

    /* WHO=4 extra dims, weekly programs, scenarios, and sub-dimension parsing */
    assert(own_parse_frame("*#4*1*8#3##", &own) && own.has_dim_sub && own.dim == 8 && own.dim_sub == 3);
    assert(own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x01, 0x03, 0x03, 0x04, 0x02, 0x00, 0x00);
    assert(own_parse_frame("*4*1101*#0##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC1, 0x11, 0x00, 0x00);
    assert(own_parse_frame("*4*4001#1*0#1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x9D, 0x80, 0x31, 0x01);
    assert(own_parse_frame("*#4*1*#14*0215*1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x90, 0x01, 0x30, 0x2B);

    /* WHO=13 MAC & combined date/time */
    assert(own_parse_frame("*#13**12##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(strstr(res.local_reply, "*#13**12*") != NULL);
    assert(own_parse_frame("*#13**22##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(strstr(res.local_reply, "*#13**22*") != NULL);

    /* WHO=15 CEN & WHO=25 CEN+ */
    assert(own_parse_frame("*15*01#3*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xCD, 0x11, 0x10, 0x61);
    assert(own_parse_frame("*25*21#5*211##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB2, 0x0B, 0x90, 0x05);

    /* WHO=18 Energy & WHO=22 Sound & WHO=1001 write */
    assert(own_parse_frame("*#18*51*113##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xA1, 0x02, 0x33, 0x00, 0x1D, 0x00, 0x00);
    /* F422 4-digit A/PL round-trip (0311#4#01 -> EC0100003B001200 -> *1*1000#1*0311#4#01##) */
    assert(own_parse_frame("*1*1*0311#4#01##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x01, 0x00, 0x00, 0x3B, 0x00, 0x12, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*1*1000#1*0311#4#01##") == 0);

    /* WHO=15 CEN 4-digit A/PL (0512 -> 0x5C) TX + RX */
    assert(own_parse_frame("*15*02#1*0512##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xCD, 0x5C, 0x10, 0x22);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*15*02#1*0512##") == 0);

    /* WHO=18 Energy 74#0 + RX response */
    assert(own_parse_frame("*#18*74#0*113##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xB4, 0x12, 0x33, 0x00, 0x1D, 0x00, 0x00);
    assert(own_parse_frame("*#18*74#0*71##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xB4, 0x12, 0x33, 0x70, 0x03, 0x00, 0x00);
    scs_build_ext(&scs, 0xD1, 0xA1, 0x02, 0x34, 0x50, 0x15, 0x04, 0xD2);
    assert(scs_to_own(&scs, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#18*51*51*1234##") == 0);

    /* WHO=22 Sound Diffusion addressing (2#S, 4#A, 3#A#P, 5#2#S) + RX */
    assert(own_parse_frame("*22*1#1*4#1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xA1, 0x01, 0x81, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*1*4#1##") == 0);
    assert(own_parse_frame("*22*0#2*2#2##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x91, 0x02, 0x8F, 0x11);
    assert(own_parse_frame("*22*3#2*3#1#4##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x94, 0x01, 0x84, 0x02);
    assert(own_parse_frame("*22*31*4#1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD5, 0x01, 0x81, 0x35, 0x01, 0x41, 0x04, 0x00);
    assert(own_parse_frame("*22*55*4#1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD5, 0x01, 0x81, 0x32, 0x0C, 0x33, 0x00, 0xC1);

    /* WHO=25 CEN+ & Scenario Plus (all distinct F461 QEMU-verified frames) */
    assert(own_parse_frame("*25*11#0*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB1, 0x01, 0x93, 0x00);
    assert(own_parse_frame("*25*12*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB1, 0x01, 0x94, 0x00);
    assert(own_parse_frame("*25*13#0#5*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB1, 0x01, 0x95, 0x40);
    assert(own_parse_frame("*25*15*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB1, 0x01, 0x97, 0x00);
    assert(own_parse_frame("*25*21#1*21##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB2, 0x01, 0x90, 0x01);
    assert(own_parse_frame("*25*22#1*21##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB2, 0x01, 0x91, 0x01);
    assert(own_parse_frame("*25*23#1*21##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB2, 0x01, 0x92, 0x01);
    assert(own_parse_frame("*25*24#1*21##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB2, 0x01, 0x93, 0x01);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*25*24#1*21##") == 0);

    assert(own_parse_frame("*#1001*11*#4*1*2*3*4*5*6##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x83, 0x12, 0x34, 0x56);
    assert(own_parse_frame("*1001*5*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x01, 0x00);
    assert(own_parse_frame("*1001*6*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x01, 0xFF);
    assert(own_parse_frame("*1001*7*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x00, 0xF0);
    assert(own_parse_frame("*#1004*#0*20##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x43, 0x8F, 0x00, 0xFF, 0x00);

    /* F461 bt_termo WHO=4 central (#0#Z) & setpoint */
    assert(own_parse_frame("*4*302*#0#2##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC2, 0x02, 0x07, 0x00);
    assert(own_parse_frame("*#4*#0#2*#14*0205*3##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC2, 0x02, 0x02, 0x29);

    /* --- Regression tests for 7th review fixes --- */
    /* WHO=0 strict WHAT validation: reject 255 and invalid 43#5, verify 42#5 (bt_luci 0x20+5) */
    assert(own_parse_frame("*0*255*1##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*0*43#5*1##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*0*42#5*1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x01, 0x00, 0x1C, 0x25);

    /* F422 Multi-bus RX: area (5#4#01), group (#3#4#01), general (0#4#01) */
    assert(own_parse_frame("*1*1*5#4#01##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x01, 0x00, 0x00, 0xB3, 0x05, 0x12, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*1*1*5#4#01##") == 0);

    assert(own_parse_frame("*1*1*#3#4#01##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x01, 0x00, 0x00, 0xB5, 0x03, 0x12, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*1*1*#3#4#01##") == 0);

    assert(own_parse_frame("*1*1*0#4#01##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x01, 0x00, 0x00, 0xB1, 0x00, 0x12, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*1*1*0#4#01##") == 0);

    /* WHO=22 0xB1 RX (5#2#S, 5#4#A, 5#3#A#P) and out-of-range WHAT sub rejection */
    scs_build_std(&res.frames[0], 0xB1, 0x01, 0x8F, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*1*5#2#1##") == 0);
    scs_build_std(&res.frames[0], 0xB1, 0x02, 0x81, 0x11);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*0*5#4#2##") == 0);
    scs_build_std(&res.frames[0], 0xB1, 0x02, 0x84, 0x01);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*1*5#3#2#4##") == 0);
    assert(own_parse_frame("*22*3#17*2#1##", &own) && !own_to_scs(&own, &res));

    /* WHO=4 scenario TX+RX preserving scenario ID & mode (#1 vs #3) */
    assert(own_parse_frame("*4*4001#5*2#1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x9D, 0x82, 0x31, 0x05);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*4*4001#5*2#1##") == 0);
    assert(own_parse_frame("*4*4002#5*2#3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x9E, 0x82, 0x33, 0x05);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*4*4002#5*2#3##") == 0);

    /* WHO=18 91xx TX+RX & 72/74/75 RX */
    assert(own_parse_frame("*#18*9112*113##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x3B, 0x32, 0x33, 0x00, 0x1D, 0x00, 0x00);
    scs_build_ext(&res.frames[0], 0xD1, 0x3B, 0x32, 0x34, 0x00, 0x1D, 0x01, 0xF4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#18*9112*113*500##") == 0);

    scs_build_ext(&res.frames[0], 0xD1, 0x01, 0x02, 0x34, 0x70, 0x01, 0x05, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#18*1*72*5##") == 0);
    scs_build_ext(&res.frames[0], 0xD1, 0x01, 0x02, 0x34, 0x70, 0x02, 0x00, 0x07);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#18*1*74*7##") == 0);
    scs_build_ext(&res.frames[0], 0xD1, 0x01, 0x02, 0x34, 0x70, 0x04, 0x09, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#18*1*75*9##") == 0);

    /* --- Regression tests for 8th review fixes --- */
    /* WHO=3: reject unknown arg (> 0x03) instead of mapping to WHAT 3 */
    scs_build_std(&res.frames[0], 0x9B, 0x0A, 0x12, 0x04);
    assert(!scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    scs_build_std(&res.frames[0], 0x9B, 0x0A, 0x12, 0x03);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*3*3*10##") == 0);

    /* WHO=18: 70..79 round-trip & 401..428 respecting WHERE */
    assert(own_parse_frame("*#18*74*113##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xE4, 0x02, 0x33, 0x00, 0x1D, 0x00, 0x00);
    scs_build_ext(&res.frames[0], 0xD1, 0xE4, 0x02, 0x34, 0x00, 0x1D, 0x01, 0x2C);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#18*74*113*300##") == 0);

    assert(own_parse_frame("*#18*51*401##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xA1, 0x02, 0x33, 0x7E, 0x11, 0x00, 0x00);

    /* WHO=1 & WHO=2 multi-bus STATUS_REQ (0xEC) */
    assert(own_parse_frame("*#1*11#4#01##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x01, 0x00, 0x00, 0x11, 0x00, 0x15, 0x00);
    assert(own_parse_frame("*#2*#3#4#02##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x02, 0x00, 0x00, 0xB5, 0x03, 0x15, 0x00);

    /* WHO=22 full RX: source select, vol/track, standby/pause/play, RDS, preset */
    assert(own_parse_frame("*22*2#6*4#1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*2#6*4#1##") == 0);
    assert(own_parse_frame("*22*3#4*2#2##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*3#4*2#2##") == 0);
    assert(own_parse_frame("*22*14*4#1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*14*4#1##") == 0);
    assert(own_parse_frame("*22*17#5*4#1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*17#5*4#1##") == 0);
    assert(own_parse_frame("*22*31*4#1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*31*4#1##") == 0);
    assert(own_parse_frame("*22*55*4#1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*22*55*4#1##") == 0);

    /* WHO=5 zone TX+RX & WHO=0 programming RX */
    assert(own_parse_frame("*5*15*#3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 0x03, 0x49, 0x0F);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*5*15*#3##") == 0);
    assert(own_parse_frame("*#5*#3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 0x03, 0x43, 0x03);

    assert(own_parse_frame("*0*40#3*1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*0*40#3*01##") == 0);
    assert(own_parse_frame("*0*42*1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*0*42*01##") == 0);

    /* WHO=10xx: 1027 (0x05) & 1022 (0x08) RX */
    scs_build_ext(&res.frames[0], 0xD1, 0x11, 0x05, 0x42, 0x80, 0x01, 0x02, 0x03);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#1027*11*1*3*1*0*2##") == 0);
    scs_build_ext(&res.frames[0], 0xD1, 0x11, 0x08, 0x42, 0x81, 0x01, 0x02, 0x03);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#1022*11*2*1*2*3##") == 0);

    /* --- MH202 integration tests: WHO=3 (bt_energia), WHO=6 (bt_vct), WHO=16 (bt_difson) --- */
    assert(own_parse_frame("*3*2*#3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB7, 0x03, 0x13, 0x00);
    assert(own_parse_frame("*#3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xAA, 0x00, 0x16, 0x14);
    assert(own_parse_frame("*#3*10*0##", &own) && own_to_scs(&own, &res));
    assert(res.frame_count == 8);
    assert_std_frame(&res.frames[0], 0xAA, 0x00, 0x16, 0x13);
    assert_std_frame(&res.frames[7], 0xAA, 0x00, 0x16, 0x09);
    scs_build_std(&res.frames[0], 0xB7, 0x03, 0x13, 0x04);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*3*1*#3##") == 0);

    /* WHO=6 bt_vct TX+RX */
    assert(own_parse_frame("*6*10*40##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x96, 40, 0x60, 0xA4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*10*40##") == 0);
    assert(own_parse_frame("*6*12*40##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xBD, 40, 0x60, 0xA4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*12*40##") == 0);
    assert(own_parse_frame("*6*9*40##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB5, 40, 0x60, 0x88);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*9*40##") == 0);
    assert(own_parse_frame("*6*0*40##", &own) && own_to_scs(&own, &res));
    assert(res.frame_count == 2);
    assert_std_frame(&res.frames[0], 0x98, 40, 0x60, 0xA0);
    assert_std_frame(&res.frames[1], 0xA0, 40, 0x60, 0x01);

    /* WHO=16 bt_difson TX+RX */
    assert(own_parse_frame("*16*3*21##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x91, 0x01, 0x82, 0x03);
    assert(own_parse_frame("*16*30*0##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB7, 0x00, 0x80, 0x10);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*16*30*0##") == 0);
    assert(own_parse_frame("*16*1005*#2##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xA4, 0x02, 0x81, 0x05);
    assert(own_parse_frame("*16*101*111##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x01, 0xF8, 0x35, 0x01, 0x41, 0x04, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*16*101*111##") == 0);
    assert(own_parse_frame("*#16*111*#6*102500##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x01, 0xF8, 0x32, 0x02, 0x0F, 0x20, 0x08);
    scs_build_std(&res.frames[0], 0x96, 0x01, 0x82, 0x14);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#16*21*1*20##") == 0);

    /* WHO=14 & WHO=1 DIM=14 Actuator Lock/Unlock TX+RX */
    assert(own_parse_frame("*14*1*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x11, 0x00, 0x10, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*14*1*11##") == 0);
    assert(own_parse_frame("*14*0*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x11, 0x00, 0x11, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*14*0*11##") == 0);
    assert(own_parse_frame("*#14*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x14, 0x00, 0x00, 0x00);
    /* WHO=1 DIM=14 Tunable White (Color Temperature) & DIM=6 Lux (F461 bt_luci) */
    assert(own_parse_frame("*#1*11*14##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x0B, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*#1*11*#14*4000##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0B, 0x0F, 0xA0, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) &&
           strcmp(own_buf, "*#1*11*#14*4000##") == 0);
    scs_frame_t rx_ct;
    scs_build_ext(&rx_ct, 0xD1, 0x11, 0x01, 0x44, 0x0B, 0x0F, 0xA0, 0x00);
    assert(scs_to_own(&rx_ct, own_buf, sizeof(own_buf)) &&
           strcmp(own_buf, "*#1*11*14*4000##") == 0);
    assert(own_parse_frame("*#1*11*6##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x10, 0x00, 0x00, 0x00);

    /* WHO=2 Dim 11 write & position RX feedback */
    assert(own_parse_frame("*#2*21*#11*50*25*0##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x42, 0x09, 50, 25, 0);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#2*21*10*50*25*0##") == 0);

    /* WHO=25 strict DES/WHAT validation: reject 21..28 on 1x and 11..15 on 2x */
    assert(own_parse_frame("*25*21#1*11##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*25*11#1*21##", &own) && !own_to_scs(&own, &res));

    /* WHO=1 timed lights 11..18 RX */
    assert(own_parse_frame("*1*11*11##", &own) && own_to_scs(&own, &res));
    scs_build_std(&res.frames[0], 0xB8, 0x11, 0x12, 0x16);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*1*1000#11*11##") == 0);
    scs_build_std(&res.frames[0], 0xB8, 0x11, 0x12, 0x86);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*1*1000#18*11##") == 0);

    /* WHO=3 0xAA 1A RX, WHO=6 0xB6 RX, WHO=8 TX+RX, WHO=17 local */
    scs_build_std(&res.frames[0], 0xAA, 0x00, 0x1A, 42);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*#3*10*1*42##") == 0);

    scs_build_std(&res.frames[0], 0xB6, 40, 0x60, 0x01);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*22*40##") == 0);

    assert(own_parse_frame("*8*9*40##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB5, 40, 0x60, 0x88);
    scs_build_ext(&res.frames[0], 0xD2, 0x01, 0x0F, 0x34, 0x01, 2, 1, 40);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*8*1#2#1#240*11##") == 0);
    /* C300X / 3488 VCT RX: D2..34 80, 0xE3 riser, 0xB2 RING_ON, 0xB4 PI activation */
    scs_build_ext(&res.frames[0], 0xD2, 0x01, 0x0F, 0x34, 0x80, 2, 1, 40);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*8*1#2#1#240*11##") == 0);
    scs_build_ext(&res.frames[0], 0xE3, 0x00, 0x00, 0x00, 0x96, 40, 0x60, 0xA4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*10*40##") == 0);
    scs_build_ext(&res.frames[0], 0xE3, 0x00, 0x02, 0x00, 0x98, 40, 0x60, 0xA4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*1*40#4#02##") == 0);
    scs_build_std(&res.frames[0], 0xB2, 40, 0x60, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*8*1*40##") == 0);
    scs_build_std(&res.frames[0], 0xB4, 2, 0x60, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*8*1*12##") == 0);

    /* 12-bit VCT TX+RX (3488/C300X PE 4000=0xFA0, 4001=0xFA1, 4011=0xFAB & real log flows) */
    assert(own_parse_frame("*6*10*4000##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x96, 0xA0, 0x6F, 0xA4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*10*4000##") == 0);
    assert(own_parse_frame("*6*23*4000##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x96, 0xA0, 0x6F, 0xA0);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*23*4000##") == 0);
    assert(own_parse_frame("*6*10*4001##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x96, 0xA1, 0x6F, 0xA4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*10*4001##") == 0);
    assert(own_parse_frame("*6*9*4011##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB5, 0xAB, 0x6F, 0x88);
    scs_build_std(&res.frames[0], 0xB5, 0xAB, 0x6F, 0x08);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*9*4011##") == 0);
    /* Intercom CALL_END (arg=0x0C) */
    scs_build_std(&res.frames[0], 0xB5, 0x02, 0x60, 0x0C);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*6*9*2##") == 0);
    /* Stateful WHO=6/8 sequences: autoswitching 98+A0, B0+91 call pairing, B3/B4, retry dedup */
    {
        scs_tx_ctx_t vctx;
        scs_tx_ctx_init(&vctx);
        /* Autoswitching: 98 A0 6F A4 + A0 A0 6F 02 */
        scs_build_std(&res.frames[0], 0x98, 0xA0, 0x6F, 0xA4);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*6*1*4000##") == 0);
        scs_build_std(&res.frames[0], 0xA0, 0xA0, 0x6F, 0x02);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(own_buf[0] == '\0');
        /* Incoming call PE 11 (4011) -> PI 1 (1) */
        scs_build_std(&res.frames[0], 0xB0, 0xAB, 0x6F, 0x08);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(own_buf[0] == '\0');
        scs_build_std(&res.frames[0], 0x91, 0x01, 0x60, 0x08);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*8*1#4011*1##") == 0);
        /* Intercom PI 2 -> PI 3 */
        scs_build_std(&res.frames[0], 0xB0, 0x02, 0x60, 0x0C);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(own_buf[0] == '\0');
        scs_build_std(&res.frames[0], 0x91, 0x03, 0x60, 0x0C);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*8*1#2*3##") == 0);
        /* Answer B3 + PE activation B4 + duplicate suppression */
        scs_build_std(&res.frames[0], 0xB3, 0x02, 0x60, 0x88);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*8*1*12##") == 0);
        scs_build_std(&res.frames[0], 0xB4, 0xA0, 0x6F, 0x88);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*8*1*14000##") == 0);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(own_buf[0] == '\0');
        /* Lock press + rapid duplicate retry absorbed */
        scs_build_std(&res.frames[0], 0x96, 0xA0, 0x6F, 0xA4);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*6*10*4000##") == 0);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(own_buf[0] == '\0');
        /* Camera cycling (98 A7/A3 + A0 absorbed, 9E, 95) */
        scs_build_std(&res.frames[0], 0x98, 0xA0, 0x6F, 0xA7);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*6*31*4000##") == 0);
        scs_build_std(&res.frames[0], 0xA0, 0xA0, 0x6F, 0x02);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(own_buf[0] == '\0');
        scs_build_std(&res.frames[0], 0x98, 0xA0, 0x6F, 0xA3);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*6*32*4000##") == 0);
        scs_build_std(&res.frames[0], 0xA0, 0xA0, 0x6F, 0x02);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(own_buf[0] == '\0');
        scs_build_std(&res.frames[0], 0x9E, 0xA1, 0x6F, 0x98);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*8*1*4001##") == 0);
        scs_build_std(&res.frames[0], 0x95, 0xA0, 0x6F, 0x98);
        assert(scs_to_own_ctx(&vctx, &res.frames[0], own_buf, sizeof(own_buf)));
        assert(strcmp(own_buf, "*6*0*4000##") == 0);
    }
}

static void test_mission_complete_regressions(void) {
    own_frame_t own;
    own_to_scs_result_t res;
    scs_frame_t rx;
    char own_buf[256];
    scs_tx_ctx_t ctx;
    scs_tx_ctx_init(&ctx);

    /* WHO 0: exhaustive 0..31, 40#1..31, 41#1..31, 42, 42#1..31, 43, 44, B8/17 (incl 45/46), #4#bus, status req, negatives */
    for (int s = 0; s <= 31; ++s) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "*0*%d*12##", s);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, cmd) == 0);

        const int progs[3] = {40, 41, 42};
        for (size_t pi = 0; pi < 3; ++pi) {
            if (s < 1 || s > 31) continue;
            snprintf(cmd, sizeof(cmd), "*0*%d#%d*12##", progs[pi], s);
            assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
            uint8_t exp_arg = (uint8_t)((progs[pi] == 40 ? 0x40 : (progs[pi] == 41 ? 0x60 : 0x20)) + s);
            assert_std_frame(&res.frames[0], 0x12, 0x00, 0x1C, exp_arg);
            assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, cmd) == 0);
        }
    }
    assert(own_parse_frame("*0*42*12##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x12, 0x00, 0x1C, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*0*42*12##") == 0);
    assert(own_parse_frame("*0*43*12##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x12, 0x00, 0x1C, 0xFF);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*0*43*12##") == 0);
    assert(own_parse_frame("*0*44*12##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x12, 0x00, 0x1C, 0xE0);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*0*44*12##") == 0);
    assert(own_parse_frame("*0*1*12#4#02##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x02, 0x00, 0x00, 0x12, 0x00, 0x14, 0x01);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*0*1*12#4#02##") == 0);
    assert(own_parse_frame("*#0*12##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x12, 0x00, 0x1C, 0x80);
    assert(own_parse_frame("*#0*12#4#02##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x02, 0x00, 0x00, 0x12, 0x00, 0x1C, 0x80);
    scs_tx_ctx_record(&ctx, &own, &res);
    assert(scs_to_own_ctx(&ctx, &res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#0*12#4#02##") == 0);
    scs_build_std(&rx, 0xB8, 0x12, 0x17, 5);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*0*5*12##") == 0);
    scs_build_std(&rx, 0xB8, 0x12, 0x17, 45);
    assert(!scs_to_own(&rx, own_buf, sizeof(own_buf)));
    scs_build_ext(&rx, 0xEC, 0x02, 0x00, 0x00, 0xB8, 0x12, 0x1C, 0xA0);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*0*46*12#4#02##") == 0);
    /* Negatives */
    assert(own_parse_frame("*0*0*12##", &own) && own_to_scs(&own, &res));
    assert(own_parse_frame("*0*32*12##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*0*42#0*12##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*0*42#32*12##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*0*43#1*12##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*0*40#0*12##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*0*40#32*12##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*0*1*256##", &own) && !own_to_scs(&own, &res));

    /* WHO 1: exhaustive WHATs (0,1,2..10,11..18,20..29,30,31,0#,1#,30#x#y,31#x#y,50#N), addressing, DIM 1/2/3/8/9/12/14, F422 E4 */
    const int w1_whats[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
                            20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
    for (size_t wi = 0; wi < sizeof(w1_whats) / sizeof(w1_whats[0]); ++wi) {
        char cmd[32], exp_rx[32];
        snprintf(cmd, sizeof(cmd), "*1*%d*11##", w1_whats[wi]);
        if (w1_whats[wi] == 30 || w1_whats[wi] == 31) {
            snprintf(exp_rx, sizeof(exp_rx), "*1*1000#255*11##");
        } else {
            snprintf(exp_rx, sizeof(exp_rx), "*1*1000#%d*11##", w1_whats[wi]);
        }
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, exp_rx) == 0);
    }
    assert(own_parse_frame("*1*50#12*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x11, 0x00, 0x12, 0xC6);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*1000#50#12*11##") == 0);
    assert(own_parse_frame("*1*0#5*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0D, 0x01, 0x00, 0x05);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*0#5*11##") == 0);
    assert(own_parse_frame("*1*1#5*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0D, 0x00, 0x00, 0x05);
    scs_tx_ctx_record(&ctx, &own, &res);
    assert(scs_to_own_ctx(&ctx, &res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*1#5*11##") == 0);
    assert(own_parse_frame("*1*30#3#10*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0D, 0x03, 0x03, 0x0A);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*30#3#10*11##") == 0);
    assert(own_parse_frame("*1*31#2#4*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0D, 0x04, 0x02, 0x04);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*31#2#4*11##") == 0);
    /* Independent bt_luci F461 vectors: 20D0D (44 0D reply), E4000000B1001500, 30D000000 (DIM=3), 40700 (DIM 8/9), 20C/40C (DIM 12 HSV) */
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x44, 0x0D, 0x0D, 75, 2);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11*1*175*2##") == 0);
    scs_build_ext(&rx, 0xE4, 0x00, 0x00, 0x00, 0xB1, 0x00, 0x15, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*0##") == 0);
    assert(own_parse_frame("*#1*11*3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x11, 0x00, 0x1B, 0x00);
    assert(own_parse_frame("*#1*11*8##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x17, 0x00, 0x00, 0x00);
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x44, 0x07, 0x00, 0x04, 0xD2);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11*8*1234##") == 0);
    assert(own_parse_frame("*#1*11*9##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11*9*1234##") == 0);
    assert(own_parse_frame("*#1*11*#9*2500##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x07, 0x00, 0x09, 0xC4);
    assert(own_parse_frame("*#1*11*#12*300*80*60##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0C, 44, (uint8_t)(80 + 0x80), 60);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11*#12*300*80*60##") == 0);
    assert(own_parse_frame("*#1*11*12##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x0C, 0x00, 0x00, 0x00);
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x44, 0x0C, 120, 90, 50);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11*12*120*90*50##") == 0);
    const char *w1_wheres[] = {"0", "5", "#12", "11", "0512", "11#4#02"};
    for (size_t i = 0; i < sizeof(w1_wheres) / sizeof(w1_wheres[0]); ++i) {
        char cmd[48], exp_rx[48];
        snprintf(cmd, sizeof(cmd), "*1*1*%s##", w1_wheres[i]);
        if (i < 3) {
            snprintf(exp_rx, sizeof(exp_rx), "*1*1*%s##", w1_wheres[i]);
        } else {
            snprintf(exp_rx, sizeof(exp_rx), "*1*1000#1*%s##", w1_wheres[i]);
        }
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, exp_rx) == 0);

        snprintf(cmd, sizeof(cmd), "*#1*%s##", w1_wheres[i]);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, cmd) == 0);
    }
    assert(own_parse_frame("*#1*11*#1*175*2##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11*#1*175*2##") == 0);
    assert(own_parse_frame("*#1*11*#2*10*20*30##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11*#2*10*20*30##") == 0);
    assert(own_parse_frame("*#1*11*#14*4000##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0B, 0x0F, 0xA0, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11*#14*4000##") == 0);
    /* Negatives */
    assert(own_parse_frame("*1*99*11##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*1*19*11##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#1*11*#1*99*0##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#1*11*#1*201*0##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#1*11*#12*360*50*50##", &own) && !own_to_scs(&own, &res));

    /* WHO 2: WHAT 0/1/2 + advanced 10/11/12, DIM 10/20 req + 409 reply, DIM 11 & DIM 11#pri & DIM 21, addressing + F422 */
    const int w2_whats[] = {0, 1, 2};
    for (size_t wi = 0; wi < sizeof(w2_whats) / sizeof(w2_whats[0]); ++wi) {
        char cmd[32], exp_rx[32];
        snprintf(cmd, sizeof(cmd), "*2*%d*11##", w2_whats[wi]);
        snprintf(exp_rx, sizeof(exp_rx), "*2*1000#%d*11##", w2_whats[wi]);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, exp_rx) == 0);
    }
    assert(own_parse_frame("*2*10#100#1*21##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x42, 0x09, 0x0C, 0x00, 0x00);
    scs_tx_ctx_record(&ctx, &own, &res);
    assert(scs_to_own_ctx(&ctx, &res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*2*1000#10#100#1*21##") == 0);
    assert(own_parse_frame("*2*11#40#101#0*21##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x42, 0x09, 0x15, 40, 0x00);
    scs_tx_ctx_record(&ctx, &own, &res);
    assert(scs_to_own_ctx(&ctx, &res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*2*1000#11#40#101#0*21##") == 0);
    assert(own_parse_frame("*2*12#25#001*21##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x42, 0x09, 0x29, 25, 0x00);
    assert(own_parse_frame("*#2*21*#11#100*75##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x42, 0x09, 0x3C, 75, 0x00);
    scs_tx_ctx_record(&ctx, &own, &res);
    assert(scs_to_own_ctx(&ctx, &res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#2*21*11#100*75*1##") == 0);
    assert(own_parse_frame("*#2*21*#21#001*40*1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x42, 0x09, 0x39, 40, 0x01);
    /* Independent F461 libplug_automation_tr 409 status replies */
    scs_build_ext(&rx, 0xD1, 0x21, 0x01, 0x44, 0x09, 0x14, 65, 0xF0);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#2*21*10*11*65*100*15##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x01, 0x44, 0x09, 0x22, 30, 0x01);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#2*0*20*12*30*010*0##") == 0);
    const char *w2_wheres[] = {"0", "5", "#12", "11", "0512", "11#4#02"};
    for (size_t i = 0; i < sizeof(w2_wheres) / sizeof(w2_wheres[0]); ++i) {
        char cmd[48], exp_rx[48];
        snprintf(cmd, sizeof(cmd), "*2*1*%s##", w2_wheres[i]);
        if (i < 3) {
            snprintf(exp_rx, sizeof(exp_rx), "*2*1*%s##", w2_wheres[i]);
        } else {
            snprintf(exp_rx, sizeof(exp_rx), "*2*1000#1*%s##", w2_wheres[i]);
        }
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, exp_rx) == 0);
    }
    assert(own_parse_frame("*#2*11*10##", &own) && own_to_scs(&own, &res));
    assert(res.frames[0].bytes[4] == 0x43 && res.frames[0].bytes[5] == 0x09 && res.frames[0].bytes[8] == 0x00);
    assert(own_parse_frame("*#2*11*20##", &own) && own_to_scs(&own, &res));
    assert(res.frames[0].bytes[4] == 0x43 && res.frames[0].bytes[5] == 0x09 && res.frames[0].bytes[8] == 0x01);
    assert(own_parse_frame("*#2*11*#10*50*0*0##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#2*11*#11*75*40*1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#2*11*10*75*40*1##") == 0);
    /* Negatives */
    assert(own_parse_frame("*2*3*11##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*2*10#102#1*21##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#2*11*#11*101*0*0##", &own) && !own_to_scs(&own, &res));

    /* WHO 3: #N preserves N in loc, 0xAA 0x18..0x1B RX, multi-frame DIM 0/3/4, zones #1..#8, WHAT 0..3 */
    for (int w = 0; w <= 3; ++w) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "*3*%d*12##", w);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, cmd) == 0);
    }
    for (int n = 1; n <= 8; ++n) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "*#3*#%d##", n);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert_std_frame(&res.frames[0], 0xAA, 0x00, 0x16, 0x14);
        scs_tx_ctx_record(&ctx, &own, &res);
        scs_build_std(&rx, 0xAA, 0x00, 0x19, 0x14);
        assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
        scs_build_std(&rx, 0xAA, 0x00, 0x1A, 0x05); /* #1=1, #2=0, #3=1 */
        char exp[32];
        snprintf(exp, sizeof(exp), "*3*%d*#%d##", (n == 1 || n == 3) ? 1 : 0, n);
        assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, exp) == 0);
    }
    assert(own_parse_frame("*#3*10*0##", &own) && own_to_scs(&own, &res) && res.frame_count == 8);
    assert(own_parse_frame("*#3*10*3##", &own) && own_to_scs(&own, &res) && res.frame_count == 2);
    assert(own_parse_frame("*#3*10*4##", &own) && own_to_scs(&own, &res) && res.frame_count == 4);
    for (size_t fi = 0; fi < res.frame_count; ++fi) {
        assert(res.frames[fi].bytes[1] == 0xAA && res.frames[fi].bytes[3] == 0x16);
        assert(res.frames[fi].bytes[4] == (uint8_t)(0x06 + fi));
    }
    scs_build_std(&rx, 0xAA, 0x00, 0x19, 42);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#3*10*2*42##") == 0);
    scs_build_std(&rx, 0xAA, 0x00, 0x18, 84);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#3*10*3*84##") == 0);
    scs_build_std(&rx, 0xAA, 0x00, 0x1B, 99);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#3*10*4*99##") == 0);
    /* Negatives */
    assert(own_parse_frame("*#3*#0##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#3*#9##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*3*4*12##", &own) && !own_to_scs(&own, &res));

    /* WHO 4: D2 <Z> 03 34 RX for DIM 4..19, all DIM_REQ, setpoint, central, probes, negatives */
    const int w4_dims[] = {0, 2, 3, 4, 5, 6, 7, 8, 11, 12, 13, 14, 15, 17, 18, 19, 20, 27, 28, 30, 31, 32};
    for (size_t di = 0; di < sizeof(w4_dims) / sizeof(w4_dims[0]); ++di) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "*#4*2*%d##", w4_dims[di]);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
    }
    assert(own_parse_frame("*#4*2*#14*0215*1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*2*#14*0215*1##") == 0);
    /* WHO=4 DIM=60 & DIM=13 loc3 0x80/81/82/85/86 (F461 bt_termo) */
    assert(own_parse_frame("*#4*1*60##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x01, 0x03, 0x03, 0x08, 0x00, 0x00, 0x00);
    const uint8_t d13_loc3[] = {0x80, 0x81, 0x86, 0x82, 0x85};
    const char *d13_str[] = {"4", "5", "6", "7", "8"};
    for (size_t i = 0; i < 5; ++i) {
        char exp_d13[32];
        scs_frame_t rx_d13;
        scs_build_ext(&rx_d13, 0xD1, 0x02, 0x03, 0x34, 0x0D, d13_loc3[i], 0x00, 0x00);
        snprintf(exp_d13, sizeof(exp_d13), "*#4*2*13*%s##", d13_str[i]);
        assert(scs_to_own(&rx_d13, own_buf, sizeof(own_buf)) && strcmp(own_buf, exp_d13) == 0);
    }
    assert(own_parse_frame("*4*4001#5*2#3##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*4001#5*2#3##") == 0);
    scs_build_ext(&rx, 0xD2, 0x02, 0x03, 0x34, 0x01, 0x0A, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*2*4*10##") == 0);
    scs_build_ext(&rx, 0xD2, 0x02, 0x03, 0x34, 0x0B, 0x07, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*2*11*7##") == 0);
    scs_build_ext(&rx, 0xD2, 0x02, 0x03, 0x34, 0x21, 0x01, 0x04, 0x05);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*2*15#1*0*1029*0*0*0*0##") == 0);
    scs_build_ext(&rx, 0xD2, 0x02, 0x03, 0x34, 0xCD, 0x00, 0x12, 0x34);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*2*18*18*52##") == 0);
    scs_build_std(&rx, 0xB5, 2, 0x31, 4); /* 256 + 4 = 260 tenths, probe 1 */
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*102*0*0260##") == 0);
    /* Negatives */
    assert(own_parse_frame("*#4*2*#14*0213*1##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#4*100*0##", &own) && !own_to_scs(&own, &res));

    /* WHO 5: central & zone arm/disarm, status req, tamper/fault/alarm events, negatives */
    const char *w5_cmds[] = {"*5*0*0##", "*5*1*0##", "*5*2*#3##", "*5*1*#5##"};
    for (size_t i = 0; i < sizeof(w5_cmds) / sizeof(w5_cmds[0]); ++i) {
        assert(own_parse_frame(w5_cmds[i], &own) && own_to_scs(&own, &res));
        if (i >= 2) {
            assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, w5_cmds[i]) == 0);
        }
    }
    assert(own_parse_frame("*#5*0##", &own) && own_to_scs(&own, &res));
    assert(res.frame_count == 2);
    assert_ext_frame(&res.frames[0], 0xD1, 0xC1, 0x04, 0x03, 0xBB, 0x00, 0x00, 0x00);
    assert_ext_frame(&res.frames[1], 0xD1, 0xC1, 0x04, 0x03, 0xDD, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*#5*#3##", &own) && own_to_scs(&own, &res));
    assert(res.frames[0].bytes[1] == 0xB4 && res.frames[0].bytes[2] == 3 && res.frames[0].bytes[3] == 0x43);
    scs_build_std(&rx, 0xB4, 0xC1, 0x41, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*4*0##") == 0);
    scs_build_std(&rx, 0xB4, 3, 0x42, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*12*#3##") == 0);
    scs_build_std(&rx, 0xB4, 3, 0x4A, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*11*#3##") == 0);
    scs_build_std(&rx, 0xB4, 0xC1, 0x44, 0x05);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*15*#0##*5*16*#0##") == 0);
    /* Negatives */
    assert(own_parse_frame("*5*32*0##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#5*#100##", &own) && !own_to_scs(&own, &res));
    scs_build_std(&rx, 0x98, 0x10, 0x60, 0xA0);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*6*0*16##") == 0);

    /* WHO 14 vs WHO 1 DIM 14 context correlation */
    assert(own_parse_frame("*14*1*11##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_std(&rx, 0x11, 0x00, 0x10, 0x00);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*14*1*11##") == 0);

    /* WHO 18: DIM 210 RX & DIM 15..19 TX */
    assert(own_parse_frame("*#18*51*15##", &own) && own_to_scs(&own, &res));
    scs_build_ext(&rx, 0xD1, 0xA1, 0x02, 0x34, 0x10, 0x07, 0x01, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*51*210*256##") == 0);

    /* WHO 22: all 10 sources 1-to-1 + WHERE 3 vs 6 + 1#1 vs 2#0 */
    for (int src = 1; src <= 10; ++src) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "*22*2#%d*4#2##", src);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, cmd) == 0);
    }
    assert(own_parse_frame("*22*2#1*3##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*2#1*3##") == 0);
    assert(own_parse_frame("*22*2#1*1#1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*2#1*1#1##") == 0);

    /* WHO 10xx: 0x8E -> 10, WHO 1004 0x8F -> 21/22/23, 1000 vs 1001 context */
    scs_build_ext(&rx, 0xD1, 0x11, 0x03, 0x42, 0x8E, 0x01, 0x02, 0x03);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1004*11*10*1*2*3##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x42, 0x8F, 0x01, 0xFF, 0xDF);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1004*#1*21*1111111111011111##") == 0);
    scs_build_ext(&rx, 0xD1, 0x00, 0x03, 0x4C, 0x8F, 0x82, 0xFF, 0xFE);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1004*#2*22*1111111111111110##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x42, 0x8F, 0x64, 0x02, 0x01);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1004*#0*23*2*1##") == 0);
    assert(own_parse_frame("*#1000*11*1##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x42, 0x80, 0x01, 0x02, 0x03);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1000*11*1*3*1*0*2##") == 0);
    /* Second spontaneous frame for same addr after consumption must NOT be rewritten to 1000 */
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*11*1*3*1*0*2##") == 0);

    /* WHO 22: all WHERE variants reversible without collision */
    const char *w22_vars[] = {"3", "6", "1#1", "2#5", "3#2#4", "4#2", "5#1", "5#2#3", "5#3#2#4", "5#4#3", "2", "15"};
    for (size_t i = 0; i < sizeof(w22_vars) / sizeof(w22_vars[0]); ++i) {
        char cmd[48];
        snprintf(cmd, sizeof(cmd), "*22*2#3*%s##", w22_vars[i]);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, cmd) == 0);
    }

    /* WHO 18: DIM 11..19 distinct TX->RX */
    for (int d = 11; d <= 19; ++d) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "*#18*51*%d##", d);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        scs_build_ext(&rx, 0xD1, res.frames[0].bytes[2], 0x02, 0x34, 0x00, res.frames[0].bytes[6], 0x00, 0x64);
        char exp[48];
        snprintf(exp, sizeof(exp), "*#18*51*%d*100##", d);
        assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, exp) == 0);
    }

    /* WHO 10xx: WHAT 1..3, 6, 7, 80, DIM 60..64, DIM 90 RX/TX across 10xx + WHO 1013 local dims */
    const int w10xx[] = {1001, 1004, 1005, 1008, 1018, 1022, 1027};
    for (size_t wi = 0; wi < sizeof(w10xx) / sizeof(w10xx[0]); ++wi) {
        const int whats[] = {1, 2, 3, 6, 7, 80};
        for (size_t k = 0; k < sizeof(whats) / sizeof(whats[0]); ++k) {
            char cmd[32], exp_rx[32];
            snprintf(cmd, sizeof(cmd), "*%d*%d*11##", w10xx[wi], whats[k]);
            snprintf(exp_rx, sizeof(exp_rx), "*%d*%d*%s##", w10xx[wi], whats[k],
                     (whats[k] == 3) ? "0" : "11");
            assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
            assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, exp_rx) == 0);
        }
    }
    assert(own_parse_frame("*#1001*11*#90*5*1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x01, 0x0D, 0x05);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*11*90*5*1##") == 0);
    /* F461 libdiag KeyObjTr R30P2 (#30#<0|1>#<slot>), PptTr 40#101, DALI 103/104, DiagIdTr #14 */
    assert(own_parse_frame("*#1001*11*30#1#5##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x8B, 0x02, 0x00, 0x05);
    scs_build_ext(&rx, 0xD2, 0x11, 0x01, 0x91, 0x02, 0x01, 0x00, 0x07);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*11*40#101*7##") == 0);
    scs_build_ext(&rx, 0xD0, 0x00, 0x01, 0xF5, 0x00, 0x01, 0x00, 0x02);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*0*#14*65538##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x01, 0x32, 0x8C, 0x20, 0x0F, 0xFF);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1001*104#2*0##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x01, 0x32, 0x8C, 0x20, 0x0F, 0x05);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1001*103#2#5*0##") == 0);
    /* F461 bt_luci / bt_termo / bt_supervisione / bt_multi fixes */
    scs_build_std(&rx, 0xB8, 0x12, 0x1C, 0x80);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*0*41*12##*0*44*12##") == 0);
    assert(own_parse_frame("*0*40*12##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x12, 0x00, 0x1C, 0x40);
    assert(own_parse_frame("*0*41*12##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x12, 0x00, 0x1C, 0x60);
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x42, 0x0D, 0x00, 0x00, 0x03);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*1#3*11##") == 0);
    scs_build_ext(&rx, 0xD2, 0x01, 0x03, 0x34, 0x08, 0x00, 0x00, 0x02);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*1*60*2##") == 0);
    scs_build_ext(&rx, 0xD1, 0xA1, 0x02, 0x33, 0x00, 0x1D, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*51*113##") == 0);
    assert(own_parse_frame("*22*0*6##", &own) && own_to_scs(&own, &res));
    assert(res.frames[0].bytes[2] == 0xF0);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*0*6##") == 0);
    /* WHO=1 33#0/1, Illuminotecnica RX; WHO=2 13/14/15; WHO=9/14 #4#bus; WHO=1013 DIM 11; WHO=4 C1 */
    assert(own_parse_frame("*1*1000#33#1*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x14, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*1*1000#33#0*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x14, 0x00, 0x00, 0xFF);
    assert(own_parse_frame("*2*13*21##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x42, 0x09, 0x59, 0x00, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*2*1000#13#001#1*21##") == 0);
    assert(own_parse_frame("*2*15#3*21##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x21, 0x01, 0x42, 0x09, 0x39, 0x67, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*2*1000#15#3#001#1*21##") == 0);
    assert(own_parse_frame("*9*1*2#4#03##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x03, 0x00, 0x00, 0xB0, 0x00, 0x9A, 0x24);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*9*1*2#4#03##") == 0);
    assert(own_parse_frame("*14*1*11#4#02##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x02, 0x00, 0x00, 0x11, 0x00, 0x10, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*14*1*11#4#02##") == 0);
    assert(own_parse_frame("*#1013**11##", &own) && own_to_scs(&own, &res));
    assert(res.handled_locally && strcmp(res.local_reply, "*#1013**11*0000##*#*1##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x34, 0xC1, 0x1B, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*408*0##") == 0);
    assert(own_parse_frame("*#1001*11*#90*5*128##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#1001*11*#60*2*1*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x4F, 0x01, 0x02, 0x10, 0x11);
    assert(own_parse_frame("*#1001*11*62##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x4F, 0x04, 0xFF, 0xFF, 0x00);
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x4C, 0x04, 0x02, 0x07, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*11*62*2*7##") == 0);
    assert(own_parse_frame("*#1001*11*64##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x4F, 0xFE, 0x00, 0x00, 0x00);
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x4C, 0xFE, 0x01, 0x02, 0x03);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*11*64*1*2*3##") == 0);
    assert(own_parse_frame("*#1013**4##", &own) && own_to_scs(&own, &res));
    assert(res.handled_locally && strcmp(res.local_reply, "*#1013**4*0*0*0*0*0*0##*#*1##") == 0);
    assert(own_parse_frame("*#1013**6##", &own) && own_to_scs(&own, &res));
    assert(res.handled_locally && strcmp(res.local_reply, "*#1013**6*134##*#*1##") == 0);
    assert(own_parse_frame("*#1013**7##", &own) && own_to_scs(&own, &res));
    assert(res.handled_locally && strstr(res.local_reply, "*#1013**7*111111101111111111111111##") != NULL);
    assert(own_parse_frame("*#1013**30##", &own) && own_to_scs(&own, &res));
    assert(res.handled_locally && strcmp(res.local_reply, "*#1013**30*0*0*0##*#*1##") == 0);
}

static void test_who_disambiguation_and_gaps(void) {
    own_frame_t own;
    own_to_scs_result_t res;
    scs_tx_ctx_t ctx;
    scs_frame_t rx;
    char own_buf[256];

    scs_tx_ctx_init(&ctx);

    /* WHO=0: request + independent bus response (B8 05 17 03) + echo disambiguation vs spontaneous WHO=1 */
    assert(own_parse_frame("*#0*5##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x05, 0x00, 0x1C, 0x80);
    scs_build_std(&rx, 0xB8, 0x05, 0x17, 0x03); /* Independent scenario status answer */
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*0*3*05##") == 0);
    scs_build_std(&rx, 0xB8, 0x05, 0x15, 0x00);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*05##") == 0);

    /* WHO=2: request + independent bus responses (B8 11 12 08 & D1 11 01 42 09 ...) + ctx disambiguation */
    assert(own_parse_frame("*#2*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x11, 0x00, 0x15, 0x00);
    scs_build_std(&rx, 0xB8, 0x11, 0x12, 0x08); /* Independent Up status */
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*2*1*11##") == 0);
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x42, 0x09, 0x32, 0x19, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#2*11*10*50*25*0##") == 0);
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_std(&rx, 0x11, 0x00, 0x15, 0x00);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#2*11##") == 0);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*11##") == 0);

    /* WHO=3: #N all what 0..3 + 0xB2 status independent RX */
    for (int w = 0; w <= 3; ++w) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "*3*%d*#1##", w);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res));
        assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, cmd) == 0);
    }
    assert(own_parse_frame("*#3*10##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB2, 0x0A, 0x15, 0x00);
    scs_build_std(&rx, 0xB2, 0x0A, 0x15, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#3*10##") == 0);

    /* WHO=4: bt_termo 4-frame status, slave probes (001..099, 101..899), actuators Z#N DIM 20, central RX */
    assert(own_parse_frame("*#4*1##", &own) && own_to_scs(&own, &res));
    assert(res.frame_count == 4);
    assert_std_frame(&res.frames[0], 0x99, 0x01, 0x30, 0x00);
    assert_std_frame(&res.frames[1], 0x99, 0x01, 0x30, 0x12);
    assert_std_frame(&res.frames[2], 0x99, 0x01, 0x30, 0x0E);
    assert_std_frame(&res.frames[3], 0x99, 0x01, 0x30, 0x0D);
    assert(own_parse_frame("*#4*301*0##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x01, 0x33, 0x00);
    scs_build_std(&rx, 0xB4, 0x01, 0x33, 0xE1); /* Independent 22.5C on probe 3 zone 1 */
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*301*0*0225##") == 0);
    assert(own_parse_frame("*#4*001*0##", &own) && own_to_scs(&own, &res));
    assert(res.frame_count == 8);
    assert_std_frame(&res.frames[0], 0x99, 0x01, 0x31, 0x00);
    assert_std_frame(&res.frames[7], 0x99, 0x01, 0x38, 0x00);
    assert(own_parse_frame("*#4*1#2*20##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x81, 0x32, 0x10);
    assert(own_parse_frame("*#4*1#2*#20*1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x96, 0x81, 0x32, 0x00);
    scs_build_std(&rx, 0x96, 0x81, 0x32, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*1#2*20*1##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x02, 0xC1, 0xF0, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*1*0##") == 0);
    scs_build_ext(&rx, 0xD1, 0x02, 0x03, 0x02, 0xC1, 0x21, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*2101*#0#2##") == 0);

    /* WHO=4 complete coverage: 102/203/302/45, Split DIM=22, Holiday DIM=30/31/32, Central C1/C2 */
    assert(own_parse_frame("*4*102*3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x93, 0x03, 0x30, 0x02);
    assert(own_parse_frame("*4*203*3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x93, 0x03, 0x30, 0x0F);
    assert(own_parse_frame("*4*302*3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x93, 0x03, 0x30, 0x04);
    assert(own_parse_frame("*4*45*3##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x03, 0x03, 0x02, 0xF0, 0xFF, 0xFF, 0x00);
    scs_build_std(&rx, 0x93, 0x03, 0x30, 0x02);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*102*3##") == 0);
    scs_build_std(&rx, 0x93, 0x03, 0x30, 0x04);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*302*3##") == 0);
    scs_build_ext(&rx, 0xD2, 0x03, 0x03, 0x02, 0xF0, 0xFF, 0xFF, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*45*3##") == 0);

    /* Split Control DIM=22 on 3#Z#N (with NULL fields) */
    assert(own_parse_frame("*#4*3#1#2*22##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x81, 0x23, 0x03, 0x16, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*#4*3#1#2*#22*1*0215*2*1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x81, 0x23, 0x02, 0x16, 0x02, 0x01, 0x2B);
    assert(own_parse_frame("*#4*3#1#2*#22**0200**0##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x81, 0x23, 0x02, 0x16, 0x1F, 0xFF, 0x28);
    scs_build_ext(&rx, 0xD2, 0x81, 0x23, 0x34, 0x16, 0x1F, 0xFF, 0x28);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*3#1#2*22**0200**0##") == 0);

    /* Holiday deadline DIM=30, 31, 32 + leap-year calendar validation */
    assert(own_parse_frame("*#4*#0*30##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x00, 0x30, 0xC3);
    assert(own_parse_frame("*#4*#0*#30*29*02*2024##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC3, 29, 2, 24);
    assert(own_parse_frame("*#4*#0*#30*29*02*2025##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#4*#0*#30*31*04*2025##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#4*#0*#31*08*59##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC4, 8, 59, 0);
    assert(own_parse_frame("*#4*#0*#32*24*00##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC5, 24, 0, 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x34, 0xC3, 12, 6, 5);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*#0*30*12*06*2005##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x34, 0xC4, 8, 59, 0);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*#0*31*08*59##") == 0);

    /* Central Unit status, modes, programs & vacation scenarios */
    assert(own_parse_frame("*#4*#0##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x99, 0x00, 0x30, 0xC0);
    assert(own_parse_frame("*4*311*#5##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC2, 0x05, 0x00, 0x00);
    assert(own_parse_frame("*4*115#3102*#0##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC1, 0x14, 0x01, 0x00);
    assert(own_parse_frame("*4*13002#3103*#0##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC1, 0x15, 0x02, 0x02);
    assert(own_parse_frame("*4*3000#3102*#0##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC1, 0x05, 0x00, 0x01);
    assert(own_parse_frame("*4*3100*#0##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC1, 0x01, 0xFF, 0x00);
    assert(own_parse_frame("*4*3200*#0##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC1, 0x03, 0xFF, 0x00);
    scs_build_ext(&rx, 0xD1, 0x00, 0x03, 0x02, 0xC2, 0x05, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*311*#5##") == 0);
    scs_build_ext(&rx, 0xD1, 0x00, 0x03, 0x02, 0xC1, 0x15, 0x02, 0x02);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*13002#1103*#0##") == 0);

    /* Actuator/slave DIM=16, 17, 21, 29 */
    assert(own_parse_frame("*#4*2#1*17##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x82, 0x13, 0x03, 0x14, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*#4*2#1*#17*1*2*0215##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x82, 0x13, 0x02, 0x14, 0x01, 0x02, 0x2B);
    scs_build_ext(&rx, 0xD2, 0x82, 0x13, 0x34, 0x14, 0x01, 0x02, 0x2B);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*2#1*17*1*2*0215##") == 0);

    /* WHO=5: semantic 0x44 (delay end, silent/disact, intrusion zone Z), 0x43 engaged/disengaged, #0 */
    assert(own_parse_frame("*#5*#0##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 0x00, 0x43, 0x00);
    scs_build_std(&rx, 0xB4, 0xC1, 0x44, 0x10);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*3*##") == 0);
    scs_build_std(&rx, 0xB4, 0xC1, 0x44, 0x20);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*2*0##") == 0);
    scs_build_std(&rx, 0xB4, 0xC1, 0x44, 0x31);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*15*#3##") == 0);
    scs_build_std(&rx, 0xB4, 0xC1, 0x43, 0x0A);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) &&
           strcmp(own_buf, "*5*1*0##*5*8*0##*5*11*#1##*5*11*#2##*5*11*#3##*5*11*#4##") == 0);
    scs_build_std(&rx, 0xB4, 0xC1, 0x43, 0x10);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) &&
           strcmp(own_buf, "*5*18*#1##*5*11*#2##*5*11*#3##*5*11*#4##") == 0);

    /* WHO=6: WHAT 1, 22, 24 TX+RX */
    assert(own_parse_frame("*6*1*40##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x98, 40, 0x60, 0xA4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*6*1*40##") == 0);
    assert(own_parse_frame("*6*22*40##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB6, 40, 0x60, 0x01);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*6*22*40##") == 0);
    assert(own_parse_frame("*6*24*40##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB6, 40, 0x60, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*6*24*40##") == 0);

    /* WHO=13: all 11 dimensions + time/date/datetime writes + negative bounds */
    const int w13_dims[] = {0, 1, 10, 11, 12, 15, 16, 17, 19, 22, 23, 24};
    for (size_t i = 0; i < sizeof(w13_dims) / sizeof(w13_dims[0]); ++i) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "*#13**%d##", w13_dims[i]);
        assert(own_parse_frame(cmd, &own) && own_to_scs(&own, &res) && res.handled_locally);
    }
    assert(own_parse_frame("*#13**#0*12*30*00*001##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(own_parse_frame("*#13**#1*05*11*12*2026##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(own_parse_frame("*#13**#22*12*30*00*001*05*11*12*2026##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(own_parse_frame("*#13**#0*24*00*00*001##", &own) && !own_to_scs(&own, &res));

    /* WHO=16: des_lo=0x02/0x03 RX, freq+station RX, matrix DIM 11 RX, RDS multi-frame RX, ctx vs WHO=22 */
    scs_build_std(&rx, 0x93, 0x01, 0x82, 0x14);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#16*21*1*20##") == 0);
    scs_build_std(&rx, 0xA2, 0x00, 0x8F, 0x23);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*16*3*102##") == 0);
    scs_build_ext(&rx, 0xD1, 0x01, 0xF8, 0x34, 0x02, 0x01, 0x20, 0x08);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#16*101*6*0*102500##*#16*101*7*0*2##") == 0);
    scs_build_ext(&rx, 0xDC, 0x00, 0xF8, 0x34, 0x12, 0x48, 0x12, 0x48);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#16*1000*11*1*2*3*4*1*2*3*4##") == 0);
    scs_build_ext(&rx, 0xD1, 0x01, 0xF8, 0x35, 0x01, 0xC0, 0x02, 0x52); /* 'R' */
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_ext(&rx, 0xD1, 0x01, 0xF8, 0x35, 0x41, 0x44, 0x49, 0x04); /* 'A','D','I',0x04 */
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#16*101*8*82*65*68*73##") == 0);
    assert(own_parse_frame("*16*1005*#2##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_std(&rx, 0xA4, 0x02, 0x81, 0x05);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*16*1005*#2##") == 0);

    /* WHO=22: bt_multi DIM_REQ/DIM_WRITE (1,2,3,4,5,6,11,12,17,18,19,20), WHAT 33, 36..43 & RX */
    assert(own_parse_frame("*22*33#5*4#1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xA3, 0x01, 0x81, 0xD5);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*33#5*4#1##") == 0);
    assert(own_parse_frame("*22*33#0*4#1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xA3, 0x01, 0x81, 0xD0);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*33#0*4#1##") == 0);
    assert(own_parse_frame("*22*36#10*4#1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD5, 0x01, 0x81, 0x32, 0x07, 0xC0, 0xC0, 0x4A);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*36#10*4#1##") == 0);
    assert(own_parse_frame("*#22*4#1*17##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD5, 0x01, 0x81, 0x33, 0x08, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*#22*4#1*#19*5##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD5, 0x01, 0x81, 0x32, 0x0C, 0x33, 0x00, 0x05);
    scs_build_ext(&rx, 0xD5, 0x01, 0x81, 0x34, 0x07, 0x10, 0xC0, 0xC0);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#22*4#1*2*16##") == 0);
    scs_build_ext(&rx, 0xD5, 0x01, 0x81, 0x34, 0x08, 0x20, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#22*4#1*17*32##") == 0);
    scs_build_ext(&rx, 0xD5, 0x01, 0x81, 0x34, 0x0C, 0x33, 0x00, 0x05);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#22*4#1*19*5##") == 0);
    scs_build_ext(&rx, 0xD5, 0x01, 0x81, 0x34, 0x0C, 0x31, 0x00, 0x80);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#22*4#1*20*1##") == 0);

    /* WHO=10xx: DIM=0 RX & WHAT=4 RX */
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x01, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*11*0##") == 0);
    scs_build_ext(&rx, 0xD1, 0x00, 0x03, 0x32, 0x8C, 0x00, 0x00, 0xAA);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1004*4*0##") == 0);

    /* WHO=18: complete WHERE families, Stop&Go 26/27, WHAT 51..510/71..75, DIMs, DIM=1200 scheduler */
    assert(own_parse_frame("*18*26*763#3##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xAF, 0x22, 0x32, 0x10, 0x01, 0x04, 0x01);
    assert(own_parse_frame("*18*27*763#3##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xAF, 0x22, 0x32, 0x10, 0x01, 0x04, 0x00);
    scs_build_ext(&rx, 0xD1, 0xAF, 0x22, 0x35, 0x10, 0x01, 0x04, 0x01);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*18*26*763#3##") == 0);
    scs_build_ext(&rx, 0xD1, 0xAA, 0x02, 0x34, 0x00, 0x02, 0x1D, 0x05);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*510*13*7429##") == 0); /* not 1200#1! */
    assert(own_parse_frame("*#18*510*113##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xAA, 0x02, 0x33, 0x00, 0x1D, 0x00, 0x00);
    scs_build_ext(&rx, 0xD1, 0xAA, 0x02, 0x34, 0x00, 0x1D, 0x01, 0xF4);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*510*113*500##") == 0);
    assert(own_parse_frame("*18*57#3#15*510##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xAA, 0x02, 0x33, 0x50, 0x1A, 0x03, 0x0F);
    assert(own_parse_frame("*18*71#2#5*71##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xE1, 0x02, 0x32, 0x70, 0x01, 0x00, 0x85);
    scs_build_ext(&rx, 0xD1, 0xE1, 0x02, 0x32, 0x70, 0x01, 0x00, 0x85);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*18*71#2#5*71##") == 0);
    assert(own_parse_frame("*18*73*71##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xE1, 0x02, 0x32, 0x70, 0x02, 0xFF, 0x00);
    scs_build_ext(&rx, 0xD1, 0xE1, 0x02, 0x34, 0x70, 0x03, 0xA8, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*71*71*1*0*1*0*1*0##") == 0);
    assert(own_parse_frame("*18*75#2*71##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xE1, 0x02, 0x32, 0x70, 0x04, 0x02, 0x00);
    assert(own_parse_frame("*18*75#3*71##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*18*73#255*71##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*#18*810*250##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x3A, 0x42, 0x33, 0x10, 0x10, 0x00, 0x00);
    scs_build_ext(&rx, 0xD1, 0x3A, 0x42, 0x34, 0x10, 0x10, 0x12, 0xA5);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strncmp(own_buf, "*#18*810*250*1001010100101##", 28) == 0);
    assert(own_parse_frame("*#18*9105*#517#2*1234##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x34, 0x32, 0x32, 0x50, 0x07, 0x04, 0xD2);
    assert(own_parse_frame("*#18*510*513#4##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xAA, 0x02, 0x33, 0x50, 0x1C, 0x04, 0x00);
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_ext(&rx, 0xD1, 0xAA, 0x02, 0x34, 0x50, 0x1C, 0x01, 0x02);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*510*513*258##") == 0);
    assert(own_parse_frame("*#18*510*#1200#2*5##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xAA, 0x02, 0x32, 0x00, 0x02, 0x82, 0x05);
    assert(who18_autoupdate_get("510", 2) == 5);
    {
        scs_frame_t poll[4];
        size_t n_due = who18_autoupdate_tick(4102444800LL, poll, 4);
        assert(n_due == 1);
        assert_ext_frame(&poll[0], 0xD1, 0xAA, 0x02, 0x33, 0x00, 0x82, 0x00, 0x00);
    }
    assert(own_parse_frame("*#18*510*#1200#2*0##", &own) && own_to_scs(&own, &res));
    assert(who18_autoupdate_get("510", 2) == 0);
    assert(own_parse_frame("*#18*510*#1200#5*5##", &own) && !own_to_scs(&own, &res));
    /* F521 back-to-back 0x15 (DIM=51) followed by 0xA0 for 0x17 (DIM=53) */
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0x81, 0x50, 0x15, 0x00);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0xA0, 0xF2, 0x8E, 0x2C);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*52*51*15896108##") == 0);
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0xA0, 0x07, 0x33, 0xC7);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*52*53*472007##") == 0);

    /* WHO=1004 DIM 7, 11, 20, 21, 22, 23 + WHO=10xx extended diagnostics */
    assert(own_parse_frame("*#1004*#0*7##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x43, 0x86, 0x00, 0x00, 0x00);
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x42, 0x86, 0xFF, 0xFB, 0xFF);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) &&
           strcmp(own_buf, "*#1004*#0*7*111111111111101111111111##") == 0);
    assert(own_parse_frame("*#1004*#0*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x43, 0x89, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*#1004*#5*21##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x43, 0x8F, 0x00, 0x05, 0x00);
    assert(own_parse_frame("*#1004*#0*21##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x43, 0x8F, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*#1004*#0*23##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x43, 0x8F, 0x00, 0x64, 0x00);
    assert(own_parse_frame("*#1004*5*20##", &own) && !own_to_scs(&own, &res)); /* DIM 20 only on #0 */
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x42, 0x8F, 0x00, 0x00, 0x00);
    assert(!scs_to_own(&rx, own_buf, sizeof(own_buf))); /* zone 0 end-of-scan invalid */
    assert(own_parse_frame("*#1001*0*#32#1*1*0015##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD2, 0x00, 0x01, 0x42, 0x8D, 0x10, 0x0F, 0x81);
    assert(own_parse_frame("*#1018*0*#32#1*18*52##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD2, 0x00, 0x02, 0x32, 0x8D, 0x20, 0xA2, 0x81);
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x34, 0x8D, 0x20, 0xA2, 0x81);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1018*52*32#1*18*52##") == 0);
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x34, 0x8D, 0xFE, 0xFF, 0x81);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1018*52*34*1*1##") == 0);
    scs_build_ext(&rx, 0xD2, 0x0F, 0x01, 0x34, 0x8C, 0x00, 0x00, 0xAB);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1001*52*0##") == 0);
    scs_build_ext(&rx, 0xD2, 0x0F, 0x01, 0x34, 0x8C, 0x00, 0x00, 0xAC);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1001*20*0##") == 0);
    scs_build_ext(&rx, 0xD2, 0x0F, 0x01, 0x34, 0x8C, 0x00, 0x00, 0xEE);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1001*51*0##") == 0);
    assert(own_parse_frame("*1001*5*11##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_ext(&rx, 0xD2, 0x11, 0x01, 0x42, 0x8C, 0x00, 0x01, 0x00);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1001*5*11##") == 0);
    assert(own_parse_frame("*1008*1000*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x06, 0x42, 0xB0, 0x00, 0x99, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1008*1000*11##") == 0);
    assert(own_parse_frame("*1008*60#2*11##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x06, 0x4F, 0x01, 0x02, 0x00, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1008*60#2*11##") == 0);
    assert(own_parse_frame("*#1008*11*62##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x06, 0x4F, 0x04, 0xFF, 0xFF, 0x00);

    /* WHO=3: F521 0x19+0x1A multi-frame registers (DIM 3 16-bit, DIM 4 32-bit, DIM 0 aggregate, #N bitmap, 0xAA 0x16 RX) */
    scs_build_std(&rx, 0xAA, 0x00, 0x16, 0x14);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#3##") == 0);
    scs_build_std(&rx, 0xAA, 0x03, 0x16, 0x14);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#3*#3##") == 0);
    scs_build_std(&rx, 0xAA, 0x00, 0x16, 0x07);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#3*10*4##") == 0);

    assert(own_parse_frame("*#3##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_std(&rx, 0xAA, 0x00, 0x19, 0x14);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_std(&rx, 0xAA, 0x00, 0x1A, 0x05); /* loads #1=1, #2=0, #3=1, #4..#8=0 */
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)));
    assert(strcmp(own_buf, "*3*1*#1##*3*0*#2##*3*1*#3##*3*0*#4##*3*0*#5##*3*0*#6##*3*0*#7##*3*0*#8##") == 0);

    assert(own_parse_frame("*#3*10*3##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_std(&rx, 0xAA, 0x00, 0x19, 0x10);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_std(&rx, 0xAA, 0x00, 0x1A, 0x34);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_std(&rx, 0xAA, 0x00, 0x19, 0x11);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_std(&rx, 0xAA, 0x00, 0x1A, 0x12);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#3*10*3*4660##") == 0); /* 0x1234 */

    assert(own_parse_frame("*#3*10*0##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    const uint8_t d0_regs[8] = {0x13, 0x12, 0x10, 0x11, 0x06, 0x07, 0x08, 0x09};
    const uint8_t d0_vals[8] = {30, 15, 0x20, 0x01, 0x40, 0xE2, 0x01, 0x00}; /* 30, 15, 0x0120=288, 0x0001E240=123456 */
    for (int i = 0; i < 8; ++i) {
        scs_build_std(&rx, 0xAA, 0x00, 0x19, d0_regs[i]);
        assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
        scs_build_std(&rx, 0xAA, 0x00, 0x1A, d0_vals[i]);
        assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)));
        if (i < 7) assert(own_buf[0] == '\0');
    }
    assert(strcmp(own_buf, "*#3*10*0*30*15*288*123456##") == 0);

    /* WHO=13: real host net/OS queries, TZ preservation, calendar/leap-year & TZ validation */
    assert(own_parse_frame("*#13**#0*14*25*10*002##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(own_parse_frame("*#13**0##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(strstr(res.local_reply, "*#13**0*14*25*") != NULL && strstr(res.local_reply, "*002##") != NULL);
    assert(own_parse_frame("*#13**#22*08*15*00*105*04*29*02*2024##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(own_parse_frame("*#13**22##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(strstr(res.local_reply, "*#13**22*08*15*") != NULL && strstr(res.local_reply, "*105*04*29*02*2024##") != NULL);
    assert(own_parse_frame("*#13**#1*06*29*02*2025##", &own) && !own_to_scs(&own, &res)); /* 2025 not leap */
    assert(own_parse_frame("*#13**#0*10*00*00*120##", &own) && !own_to_scs(&own, &res));  /* invalid TZ */
    assert(own_parse_frame("*#13**12##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(strstr(res.local_reply, "*#13**12*0*3*80*70*70*97##") == NULL); /* not fake static BTicino MAC */
    assert(own_parse_frame("*#13**23##", &own) && own_to_scs(&own, &res) && res.handled_locally);
    assert(strstr(res.local_reply, "*#13**23*4*19*0##") == NULL); /* not fake static 4.19.0 kernel */

    /* WHO=5 valid/invalid WHAT validation & zone/panel addressing */
    assert(own_parse_frame("*5*26*0##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 0xC1, 0x49, 26);
    assert(own_parse_frame("*5*31*#12##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 12, 0x49, 31);
    assert(own_parse_frame("*5*20*0##", &own) && !own_to_scs(&own, &res));  /* gap WHAT=20 invalid */

    /* WHO=6 & WHO=8 riser bus (#2 / #4#02 / 40xx), compound WHAT, and D2 RX */
    assert(own_parse_frame("*6*0*4005##", &own) && own_to_scs(&own, &res) && res.frame_count == 2);
    assert_std_frame(&res.frames[0], 0x98, 0xA5, 0x6F, 0xA0);
    assert_std_frame(&res.frames[1], 0xA0, 0xA5, 0x6F, 0x01);
    assert(own_parse_frame("*6*10*40#4#02##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x02, 0x00, 0x00, 0x96, 40, 0x60, 0xA4);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*6*10*40#4#02##") == 0);
    assert(own_parse_frame("*8*1#2#1#240*10##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x98, 10, 0x60, 0xA0);
    assert(own_parse_frame("*8*10*40#2##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x02, 0x00, 0x00, 0x96, 40, 0x60, 0xA4);
    scs_build_ext(&rx, 0xD2, 0x02, 0x0F, 0x34, 0x02, 3, 1, 41);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*8*1#3#1#241#2*12##") == 0);

    /* WHO=9 all WHAT 0..10 + negative, WHO=15 multi-bus #4#XX + 1001 + negative */
    assert(own_parse_frame("*9*10*5##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB0, 0x00, 0x9B, 0x5C);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*9*10*5##") == 0);
    assert(own_parse_frame("*9*11*1##", &own) && !own_to_scs(&own, &res));
    assert(own_parse_frame("*15*06*36#4#01##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 0x01, 0x00, 0x00, 0xCD, 0x36, 0x14, 0x06);
    assert(own_parse_frame("*15*03#1*0112#4#12##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xEC, 12, 0x00, 0x00, 0xCD, 0x1C, 0x10, 0x23);
    scs_build_ext(&rx, 0xEC, 12, 0x00, 0x00, 0xCD, 0x1C, 0x10, 0x23);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*15*03#1*0112#4#12##") == 0);
    assert(own_parse_frame("*15*20#2*1001##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xCD, 0xA1, 0x10, 0x54);
    assert(own_parse_frame("*15*32*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xCD, 0x11, 0x14, 32);
    assert(own_parse_frame("*15*01#4*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xCD, 0x11, 0x11, 0x21);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*15*01#4*11##") == 0);
    assert(own_parse_frame("*15*01#8*11##", &own) && !own_to_scs(&own, &res));

    /* WHO=16 native Freq/Station +/- & OFF (13/23), WHO=22 multi-param WHAT / 34 / 35 / 37..43 / DIM 11..12 */
    assert(own_parse_frame("*16*13*0##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB1, 0x00, 0x80, 0x03);
    assert(own_parse_frame("*16*5003*111##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x94, 0x01, 0x8F, 0xA2);
    scs_tx_ctx_record(&ctx, &own, &res);
    assert(scs_to_own_ctx(&ctx, &res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*16*5003*111##") == 0);
    assert(own_parse_frame("*16*6102*111##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 0x0F, 0x81, 0xD2);

    assert(own_parse_frame("*22*1#4#1*2#1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x91, 0x01, 0x8F, 0x03);
    assert(own_parse_frame("*22*5#*2#1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x94, 0x01, 0x8F, 0x20);
    assert(own_parse_frame("*22*34#4#1*3#1#2##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x91, 0x01, 0x82, 0x03);
    assert(own_parse_frame("*22*35#4#1#2*3#1#2##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x92, 0x01, 0x82, 0x01);
    assert(own_parse_frame("*22*37#8*4#1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD5, 0x01, 0x81, 0x32, 0x07, 0xC0, 0xC0, 0x88);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*37#8*4#1##") == 0);
    assert(own_parse_frame("*22*43#12*4#1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD5, 0x01, 0x81, 0x32, 0x08, 0x8C, 0x00, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*43#12*4#1##") == 0);
    assert(own_parse_frame("*#22*5#2#1*#11*1*102500*2##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD2, 0x01, 0x8F, 0x32, 0x02, 0x01, 0x20, 0x08);
    assert(own_parse_frame("*#22*4#1*#12*1*4##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xA1, 0x01, 0x81, 0x03);
    assert(own_parse_frame("*25*21#1*22048##", &own) && !own_to_scs(&own, &res)); /* CEN+ >255 unimplemented cleanly */

    /* Live SCS bus capture regressions (WHO=1 dimmer 0x34, WHO=4 0xB7, WHO=13 06/07, WHO=18 32-bit F521, WHO=10xx 0x32/0x34) */
    scs_build_ext(&rx, 0xD2, 0x0A, 0x01, 0x34, 0x0D, 0x0D, 0x0A, 0x05);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*0010*1*110*5##") == 0);
    scs_build_std(&rx, 0xB7, 0x80, 0x31, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*0#1*20*1##") == 0);
    scs_build_std(&rx, 0xB7, 0x8C, 0x31, 0x01);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*12#1*20*0##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x09, 0x07, 0x13, 0x0C, 0x20, 0x26);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#13**#1*00*13*12*2026##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x09, 0x06, 0x11, 0x52, 0x05, 0xFF);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#13**#0*11*52*05*##") == 0);
    scs_tx_ctx_init(&ctx);
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0x81, 0x50, 0x15, 0x00);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0xA0, 0xF0, 0x21, 0xB7);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*52*51*15737271##") == 0);
    scs_build_ext(&rx, 0xD2, 0x0C, 0x03, 0x34, 0x86, 0xFF, 0xFF, 0x6F);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1004*12*7*111111111111111101101111##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x01, 0x34, 0x8D, 0x01, 0x11, 0x01);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*0*35#17#1*1##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x01, 0x32, 0x8C, 0x00, 0x01, 0xFF);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1001*6*0##") == 0);
    scs_build_std(&rx, 0xB8, 0x09, 0x12, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*1*09##") == 0);
    scs_build_std(&rx, 0x09, 0x00, 0x12, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*1000#1*09##") == 0);
    scs_build_ext(&rx, 0xD2, 0x80, 0x93, 0x34, 0x8D, 0x39, 0x80, 0x81);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1004*0#9*32#1*4*0#9##") == 0);
    scs_build_ext(&rx, 0xD2, 0x0F, 0x01, 0x34, 0x8C, 0x00, 0x00, 0xAA);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1001*4*0##") == 0);
    scs_build_ext(&rx, 0xD0, 0x00, 0x03, 0xF6, 0x08, 0xC4, 0xDA, 0xD3);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1004*9#147118803*0##") == 0);
    scs_build_std(&rx, 0x19, 0x00, 0x11, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*14*0*19##") == 0);
    scs_build_std(&rx, 0xB8, 0x0B, 0x10, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*14*1*0011##") == 0);

    /* MyHOME_Suite proxy_20000.log + bus capture regressions (#30, #35, DIM 30/31/32, DiagIdTr 0x04 & bus) */
    assert(own_parse_frame("*#1004*0*#30*1*95##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD2, 0x00, 0x03, 0x32, 0x8B, 0x00, 0x5F, 0x01);
    assert(own_parse_frame("*#1004*0*#35#1#1*80##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD2, 0x00, 0x03, 0x32, 0x8D, 0x50, 0x01, 0x01);
    scs_build_ext(&rx, 0xD2, 0x0D, 0x01, 0x34, 0x8B, 0x01, 0x90, 0x03);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*0013*30*3*400*0##") == 0);
    scs_build_ext(&rx, 0xD2, 0x0D, 0x01, 0x34, 0x8B, 0xFF, 0x01, 0x02);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*0013*31*2*1*0##") == 0);
    scs_build_ext(&rx, 0xD2, 0x0D, 0x01, 0x34, 0x8D, 0x10, 0x0D, 0x81);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*0013*32#1*1*0013##") == 0);
    scs_build_ext(&rx, 0xD0, 0x80, 0x93, 0x04, 0x00, 0xED, 0x42, 0xD8);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1004*0#9*13*15549144##") == 0);

    /* WHO=18 32-bit energy (0xD1/0xD2) + suppression of truncated 16-bit fallback once > 65535 */
    scs_tx_ctx_t ectx;
    scs_tx_ctx_init(&ectx);
    scs_build_ext(&rx, 0xD1, 0xA2, 0x02, 0x35, 0x81, 0x50, 0x15, 0x00);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_ext(&rx, 0xD1, 0xA2, 0x02, 0x35, 0xA0, 0x02, 0x36, 0xB0); /* 0x000236B0 = 145072 */
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*52*51*145072##") == 0);
    /* Subsequent 16-bit frame for same counter (145072 & 0xFFFF = 14000) must be suppressed */
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x34, 0x50, 0x15, 0x36, 0xB0);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    /* Different counter without > 65535 32-bit still passes 16-bit */
    scs_build_ext(&rx, 0xD2, 0xA3, 0x02, 0x34, 0x50, 0x18, 0x12, 0x34);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*53*54*4660##") == 0);
    /* F521 history RX: 0x50 0x10..0x14 (16-bit & 32-bit) and 0x50 0x1D (514 32-bit) */
    scs_build_ext(&rx, 0xD1, 0xA2, 0x02, 0x34, 0x50, 0x10, 0x01, 0xF4);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*52*52*500##") == 0);
    scs_build_ext(&rx, 0xD1, 0xA2, 0x02, 0x34, 0x50, 0x14, 0x02, 0x58);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*52*56*600##") == 0);
    /* Real F521 3-frame DIM=52#YY#M (0x82 / 0xA1 / 0xA0) from live capture */
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0x82, 0x50, 0x16, 0x17);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0xA1, 0x06, 0xFF, 0xFF);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0xA0, 0xFF, 0xFF, 0x00);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*52*52#23#6*4294967295##") == 0);
    assert(scs_to_own_ctx(&ectx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0'); /* dup absorbed */

    /* Real F521 multi-frame 514#1 (0x95 -> B4..A0, 15 daily uint32 values) from live capture */
    char big_own[1024];
    const uint8_t f514_hdr[4] = {0x95, 0x50, 0x1D, 0x01};
    const uint8_t f514_cont[21][4] = {
        {0xB4, 0x01, 0x00, 0x00}, {0xB3, 0x4D, 0x0B, 0x00}, {0xB2, 0x00, 0x55, 0xE0},
        {0xB1, 0x00, 0x00, 0x44}, {0xB0, 0x0F, 0x00, 0x00}, {0xAF, 0x5F, 0x5D, 0x00},
        {0xAE, 0x00, 0x35, 0xF6}, {0xAD, 0x00, 0x00, 0x4A}, {0xAC, 0x9B, 0x00, 0x00},
        {0xAB, 0x3D, 0x47, 0x00}, {0xAA, 0x00, 0x2A, 0xE4}, {0xA9, 0x00, 0x00, 0x32},
        {0xA8, 0x8B, 0x00, 0x00}, {0xA7, 0x36, 0xED, 0x00}, {0xA6, 0x00, 0x44, 0x34},
        {0xA5, 0x00, 0x00, 0x74}, {0xA4, 0x05, 0x00, 0x00}, {0xA3, 0x61, 0x65, 0x00},
        {0xA2, 0x00, 0x60, 0xCA}, {0xA1, 0x00, 0x00, 0x76}, {0xA0, 0x47, 0x00, 0x00}
    };
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, f514_hdr[0], f514_hdr[1], f514_hdr[2], f514_hdr[3]);
    assert(scs_to_own_ctx(&ectx, &rx, big_own, sizeof(big_own)) && big_own[0] == '\0');
    for (int i = 0; i < 21; ++i) {
        scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35,
                      f514_cont[i][0], f514_cont[i][1], f514_cont[i][2], f514_cont[i][3]);
        assert(scs_to_own_ctx(&ectx, &rx, big_own, sizeof(big_own)));
        if (i < 20) assert(big_own[0] == '\0');
    }
    assert(strstr(big_own, "*#18*52*514#1*1*19723##") != NULL);
    assert(strstr(big_own, "*#18*52*514#1*2*21984##") != NULL);
    assert(strstr(big_own, "*#18*52*514#1*5*13814##") != NULL);
    assert(strstr(big_own, "*#18*52*514#1*15*30279##") != NULL);

    /* Real F521 multi-frame 511#1#1 (0x92 -> B1..A0? test stream decoding of uint16 hourly values) */
    const uint8_t f511_cont[10][4] = {
        {0xA9, 0x01, 0x06, 0xD1}, {0xA8, 0x01, 0x39, 0x01}, {0xA7, 0x5B, 0x01, 0x00},
        {0xA6, 0x00, 0xE6, 0x05}, {0xA5, 0x34, 0x06, 0xD0}, {0xA4, 0x00, 0xE8, 0x00},
        {0xA3, 0xE4, 0x01, 0x52}, {0xA2, 0x01, 0x45, 0x02}, {0xA1, 0xB0, 0x09, 0x6E},
        {0xA0, 0x0E, 0x56, 0x00}
    };
    scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35, 0x8A, 0x50, 0x1A, 0x01);
    assert(scs_to_own_ctx(&ectx, &rx, big_own, sizeof(big_own)) && big_own[0] == '\0');
    for (int i = 0; i < 10; ++i) {
        scs_build_ext(&rx, 0xD2, 0xA2, 0x02, 0x35,
                      f511_cont[i][0], f511_cont[i][1], f511_cont[i][2], f511_cont[i][3]);
        assert(scs_to_own_ctx(&ectx, &rx, big_own, sizeof(big_own)));
        if (i < 9) assert(big_own[0] == '\0');
    }
    assert(strstr(big_own, "*#18*52*511#1#1*1*1745##") != NULL);
    assert(strstr(big_own, "*#18*52*511#1#1*2*313##") != NULL);
    assert(strstr(big_own, "*#18*52*511#1#1*14*3670##") != NULL);

    /* Client-side HMAC & legacy calcPass helpers for reference BTicino gateway monitor */
    char ra_digits[129], ra_frame[140], cli_frame[300], srv_frame[160];
    assert(own_hex_to_digits("00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff", ra_digits, sizeof(ra_digits)));
    snprintf(ra_frame, sizeof(ra_frame), "*#%s##", ra_digits);
    assert(own_hmac_client_respond("testpass123", ra_frame, cli_frame, sizeof(cli_frame)));
    assert(own_hmac_verify_and_prove("testpass123",
                                     "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff",
                                     cli_frame, srv_frame, sizeof(srv_frame)));
    char calc_out[64];
    assert(own_open_calc_pass("12345", "*#000000000##", calc_out, sizeof(calc_out)) && strcmp(calc_out, "*#0##") == 0);
    assert(own_open_calc_pass("12345", "*#603356072##", calc_out, sizeof(calc_out)) && strncmp(calc_out, "*#", 2) == 0);
}

static void test_mh202_f461_cross_audit_fixes(void) {
    own_frame_t own;
    own_to_scs_result_t res;
    scs_frame_t rx;
    scs_tx_ctx_t ctx;
    scs_tx_ctx_init(&ctx);
    char own_buf[256];

    /* Core WHERE: Area 00 / 100 and explicit local bus #3 */
    assert(own_parse_frame("*1*1*00#3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB3, 0x00, 0x12, 0x00);
    assert(own_parse_frame("*1*1*100#3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB3, 0x0A, 0x12, 0x00);

    /* WHO 0/2 point STATUS_REQ context matching (recorded des instead of loc=0x00) */
    assert(own_parse_frame("*#2*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x11, 0x00, 0x15, 0x00);
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_std(&rx, 0xB8, 0x11, 0x15, 0x00);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#2*11##") == 0);

    /* WHO 1: DIM=3 (B1 00 1B 00), DIM=8 (0x17), DIM=4, DIM=13, WHAT=34/39, 0xEE=WHAT 19 */
    assert(own_parse_frame("*#1*0*3##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB1, 0x00, 0x1B, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1*0*3##") == 0);
    assert(own_parse_frame("*#1*11*8##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x43, 0x17, 0x00, 0x00, 0x00);
    assert(own_parse_frame("*#1*11*#4*150*2##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0D, 0x00, 50, 2);
    assert(own_parse_frame("*#1*11*#13*1*160*3*2##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x0D, 0x21, 60, 3);
    assert(own_parse_frame("*1*34*11##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x11, 0x00, 0x1D, 0x00);
    scs_build_std(&rx, 0xB8, 0x11, 0x12, 0xEE);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*1*19*11##") == 0);

    /* WHO 2: DIM=12 & DIM=13 write + op_hi=3 DIM 11/21 RX */
    assert(own_parse_frame("*#2*11*#12*3##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x09, 0x39, 0x71, 0x00);
    assert(own_parse_frame("*#2*11*#13##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x11, 0x01, 0x42, 0x09, 0xF9, 0x00, 0x00);
    assert(own_parse_frame("*#2*11*#21#001*50*1##", &own) && own_to_scs(&own, &res));
    scs_tx_ctx_record(&ctx, &own, &res);
    assert(scs_to_own_ctx(&ctx, &res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#2*11*21*50*001*1##") == 0);

    /* WHO 4: #Z STATUS_REQ & DIM_WRITE, DIM=18 read (0x03), DIM=20 map, RX DIM 4/7/12/15/16 */
    assert(own_parse_frame("*#4*#2##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x03, 0xC2, 0x02, 0x00, 0x00);
    assert(own_parse_frame("*#4*#2*#14*0210*1##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x00, 0x03, 0x02, 0xC2, 0x02, 0x12, 42);
    assert(own_parse_frame("*#4*1*18#2##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0x01, 0x03, 0x03, 0xCD, 0x02, 0x00, 0x00);
    assert(own_parse_frame("*#4*1*#20*2##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xA6, 0x01, 0x30, 0x10);
    scs_build_ext(&rx, 0xD1, 0x01, 0x03, 0x34, 0x01, 0x02, 0x00, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#4*1*4*2##") == 0);

    /* WHO 5: Extended RX (D1 C1 04 04 B0), 44 80, 42 28, 4E zones 5..8 */
    scs_build_std(&rx, 0xB4, 0xC1, 0x44, 0x80);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*0*0##") == 0);
    scs_build_std(&rx, 0xB4, 0xC1, 0x42, 0x28);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*7*##") == 0);
    scs_build_ext(&rx, 0xD1, 0xC1, 0x04, 0x04, 0xB0, 0x00, 0x01, 0x08);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strstr(own_buf, "*5*1*##") != NULL && strstr(own_buf, "*5*18*#1##") != NULL);

    /* WHO 6/8: B5 0x08 hangup, WHO 8 19/20/21/22, des2==1 -> *11## */
    scs_build_std(&rx, 0xB5, 40, 0x60, 0x08);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*6*9*40##") == 0);
    assert(own_parse_frame("*8*19*40##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0x96, 40, 0x60, 0xA4);
    scs_build_ext(&rx, 0xD2, 0x01, 0x0F, 0x34, 0x01, 2, 3, 40);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*8*1#2#3#240*11##") == 0);

    /* WHO 13: FF FF FF FF rejected, DIM_WRITE emits SCS broadcast */
    scs_build_ext(&rx, 0xD2, 0x00, 0x09, 0x06, 0xFF, 0xFF, 0xFF, 0xFF);
    assert(!scs_to_own(&rx, own_buf, sizeof(own_buf)));
    assert(own_parse_frame("*#13*#0*#0*12*30*00*001##", &own) && own_to_scs(&own, &res));
    assert(res.handled_locally && res.frame_count == 1);
    assert_ext_frame(&res.frames[0], 0xD2, 0x00, 0x09, 0x06, 0x12, 0x30, 0x00, 0x01);

    /* WHO 18: 92 autoupdate uses D2, dim=212 rejects 0, dim=211 unpacks nibbles */
    assert(own_parse_frame("*#18*92*#212*0##", &own) && !own_to_scs(&own, &res));
    scs_build_ext(&rx, 0xD1, 0x10, 0x02, 0x34, 0x10, 0x1B, 0x00, 0x25);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#18*16*211*2*5##") == 0);

    /* WHO 22: 1#1 uses D1 + mp=0xF0, mod band preserved */
    assert(own_parse_frame("*#22*1#1*#5*2*101500##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD1, 0xF0, 0x80, 0x32, 0x02, 0x1F, 0x1F, 0xB8);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#22*1#1*5*2*101500##") == 0);

    /* WHO 25: CEN+ 2047, Dry Contact 3xx, IR 12/15 without arg */
    assert(own_parse_frame("*25*21#5*21500##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*25*21#5*21500##") == 0);
    assert(own_parse_frame("*25*31#1*312##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 0x12, 0x92, 0x00);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*25*31#1*312##") == 0);
    assert(own_parse_frame("*#25*312##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xB4, 0x00, 0x90, 0x12);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#25*312##") == 0);

    /* WHO 10xx: KO dim=34 uses loc3=0xFE and cmd&1 */
    scs_build_ext(&rx, 0xD1, 0x11, 0x01, 0x34, 0x8D, 0xFE, 0xFE, 0x83);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#1001*11*34*3*0##") == 0);

    /* WHO 4 C2 & C0 flags */
    scs_build_ext(&rx, 0xD1, 0x00, 0x03, 0x34, 0xC2, 0x02, 0x19, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*104*#2##") == 0);
    scs_build_ext(&rx, 0xD1, 0x00, 0x03, 0x02, 0xC2, 0x02, 0x11, 0x00);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*4*107*#2##") == 0);
    scs_build_ext(&rx, 0xD2, 0x00, 0x03, 0x34, 0xC0, 0x17, 0x00, 0x03);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)) &&
           strcmp(own_buf, "*4*102*0##*4*21*0##*4*30*0##") == 0);

    /* WHO 5 PIN 36# & 50# + 4C confirm */
    assert(own_parse_frame("*5*36#12345*0##", &own) && own_to_scs(&own, &res) && res.frame_count == 3);
    assert_std_frame(&res.frames[0], 0xC1, 0xCD, 0x4A, 0x12);
    assert_std_frame(&res.frames[1], 0xC1, 0xCD, 0x4B, 0x34);
    assert_std_frame(&res.frames[2], 0xC1, 0xCD, 0x4C, 0xA5);
    scs_tx_ctx_record(&ctx, &own, &res);
    scs_build_std(&rx, 0xB4, 0xC1, 0x4C, 0xA5);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && strcmp(own_buf, "*5*36*0##") == 0);
    assert(own_parse_frame("*5*50#12345#10100100*0##", &own) && own_to_scs(&own, &res) && res.frame_count == 5);
    assert_std_frame(&res.frames[0], 0xC1, 0xCD, 0x42, 0x52);
    assert_std_frame(&res.frames[1], 0xC1, 0xCD, 0x42, 0x2D);

    /* WHO 13 CMD 29/35 & Time-Master frames */
    assert(own_parse_frame("*13*29*##", &own) && own_to_scs(&own, &res));
    assert(res.handled_locally && strcmp(res.local_event, "*13*29*##") == 0);
    assert(own_parse_frame("*13*35*##", &own) && own_to_scs(&own, &res) && res.handled_locally);

    /* WHO 18 95<N> & 250..263 expansion */
    assert(own_parse_frame("*#18*952*113##", &own) && own_to_scs(&own, &res));
    assert_ext_frame(&res.frames[0], 0xD5, 0x02, 0x02, 0x33, 0x00, 0x1D, 0x00, 0x00);
    scs_build_ext(&rx, 0xD1, 0xA1, 0x02, 0x34, 0x10, 0x10, 0x00, 0x05);
    assert(scs_to_own(&rx, own_buf, sizeof(own_buf)));
    assert(strstr(own_buf, "*#18*51*250*0000000000101##") != NULL);
    assert(strstr(own_buf, "*#18*51*251*1##") != NULL && strstr(own_buf, "*#18*51*253*1##") != NULL);

    /* WHO 22 extra WHATs, DIM 8/13, and RDS Continuous Flux */
    assert(own_parse_frame("*22*24#15*4#1##", &own) && own_to_scs(&own, &res));
    assert_std_frame(&res.frames[0], 0xAB, 0x01, 0x81, 0x90);
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*24#15*4#1##") == 0);
    assert(own_parse_frame("*22*26*4#1##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*22*26*4#1##") == 0);
    assert(own_parse_frame("*#22*4#1*8##", &own) && own_to_scs(&own, &res));
    assert(scs_to_own(&res.frames[0], own_buf, sizeof(own_buf)) && strcmp(own_buf, "*#22*4#1*8#0##") == 0);
    scs_build_ext(&rx, 0xD5, 0x01, 0x81, 0x35, 0x01, 0xC0, 0x02, 0x41);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) && own_buf[0] == '\0');
    scs_build_ext(&rx, 0xD5, 0x01, 0x81, 0x35, 0x42, 0x43, 0x44, 0x04);
    assert(scs_to_own_ctx(&ctx, &rx, own_buf, sizeof(own_buf)) &&
           strcmp(own_buf, "*#22*4#1*10*65*66*67*68##") == 0);
}

int main(void) {
    test_who1_lights();
    test_who2_shutters();
    test_who4_thermo();
    test_who9_aux();
    test_who13_and_10xx();
    test_scs_to_own();
    test_all_extended_whos();
    test_hostile_parser_and_hmac();
    test_mission_complete_regressions();
    test_who_disambiguation_and_gaps();
    test_mh202_f461_cross_audit_fixes();
    printf("All OWN<->SCS clean-room unit tests PASSED!\n");
    return 0;
}
