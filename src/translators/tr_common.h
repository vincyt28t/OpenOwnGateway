#ifndef TR_COMMON_H
#define TR_COMMON_H

#include "scs_translator.h"

typedef struct {
    uint8_t what;
    uint8_t cmd;
    uint8_t sub;
} aux_map_t;

extern const aux_map_t k_aux_map[11];

bool tr_parse_int_range(const char *s, int min_v, int max_v, int *out);
bool tr_parse_two_ints(const char *s, char sep, int min_a, int max_a,
                       int min_b, int max_b, int *out_a, int *out_b);
bool tr_parse_three_ints(const char *s, char sep, int min_a, int max_a,
                         int min_b, int max_b, int min_c, int max_c,
                         int *out_a, int *out_b, int *out_c);
bool tr_parse_scs_addr(const char *where, uint8_t *addr_out, bool *is_group,
                       bool *is_area, bool *is_gen);
bool tr_parse_where_with_bus(const char *where, uint8_t *addr_out, bool *is_group,
                             bool *is_area, bool *is_gen, uint8_t *bus_out, bool *has_bus);
void tr_format_scs_addr(uint8_t b, char *out, size_t cap);

bool translate_who0_who15(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who1_who2(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who3(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who4(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who5(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who6(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who8(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who9(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who13_local(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who14(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who16(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who17(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who18(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who22(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who25(const own_frame_t *in, own_to_scs_result_t *out);
bool translate_who_10xx(const own_frame_t *in, own_to_scs_result_t *out);

void format_energy_where(uint8_t des2, uint8_t des3, char *out, size_t cap);
bool tr_rx_who1_who2_arg(uint8_t arg, const char *where, const char *bus_sfx,
                         char *out_own, size_t out_cap);
bool scs_std_to_own(const scs_frame_t *in, char *out_own, size_t out_cap);
bool scs_ext_to_own(const scs_frame_t *in, char *out_own, size_t out_cap);

#endif /* TR_COMMON_H */
