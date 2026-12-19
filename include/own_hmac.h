#ifndef OWN_HMAC_H
#define OWN_HMAC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Computes SHA-256 over `data` (len bytes) and writes 64 lowercase hex chars + NUL to `out_hex`. */
void own_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]);

/* Generates `nbytes` of cryptographically strong random bytes (OS CSPRNG). */
bool own_random_bytes(uint8_t *out, size_t nbytes);

/* Converts hex string (even length) to OpenWebNet 2-digit nibble encoding ("00".."15"). */
bool own_hex_to_digits(const char *hex, char *out_digits, size_t out_cap);

/* Converts OpenWebNet 2-digit nibble string ("00".."15") back to lowercase hex. */
bool own_digits_to_hex(const char *digits, char *out_hex, size_t out_cap);

/* Verifies client HMAC response against F461 openserver SHA-256 challenge:
 *   Kab = SHA256_hex(password)
 *   expected = SHA256_hex(ra_hex || rb_hex || "736F70653E" || "636F70653E" || Kab)
 * If valid, computes server proof:
 *   server_proof = SHA256_hex(ra_hex || rb_hex || Kab)
 * and formats "*#<server_proof_digits>##" into `out_server_frame`.
 */
bool own_hmac_verify_and_prove(const char *password, const char *ra_hex,
                               const char *client_frame,
                               char *out_server_frame, size_t out_cap);

/* Client-side HMAC response to a gateway's *#<128_digits_Ra>## challenge.
 * Writes "*#<128_digits_Rb>*<128_digits_digest>##" to `out_client_frame`. */
bool own_hmac_client_respond(const char *password, const char *ra_frame,
                             char *out_client_frame, size_t out_cap);

/* Legacy 32-bit OpenWebNet calcPass response to a numeric *#<nonce>## challenge.
 * Writes "*#<encoded_uint32>##" to `out_frame`. */
bool own_open_calc_pass(const char *password, const char *nonce_frame,
                        char *out_frame, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OWN_HMAC_H */
