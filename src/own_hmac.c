#include "own_hmac.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

/* Compact, standalone SHA-256 implementation (FIPS 180-4) */
static inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

static void sha256_raw(const uint8_t *msg, size_t len, uint8_t out[32]) {
    static const uint32_t k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };
    uint32_t h[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };

    uint8_t block[64];
    size_t pos = 0;
    while (pos + 64 <= len) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            const uint8_t *p = msg + pos + i * 4;
            w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
        pos += 64;
    }

    size_t rem = len - pos;
    memset(block, 0, sizeof(block));
    if (rem > 0) memcpy(block, msg + pos, rem);
    block[rem] = 0x80;

    if (rem >= 56) {
        /* Process full block, then a zeroed final block with bit length */
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            const uint8_t *p = block + i * 4;
            w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
        memset(block, 0, sizeof(block));
    }

    uint64_t bits = (uint64_t)len * 8u;
    for (int i = 0; i < 8; ++i) {
        block[56 + i] = (uint8_t)(bits >> (56 - i * 8));
    }
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        const uint8_t *p = block + i * 4;
        w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
    }
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = hh + S1 + ch + k[i] + w[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;

    for (int i = 0; i < 8; ++i) {
        out[i * 4 + 0] = (uint8_t)(h[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(h[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(h[i] >> 8);
        out[i * 4 + 3] = (uint8_t)(h[i]);
    }
}

void own_sha256_hex(const uint8_t *data, size_t len, char out_hex[65]) {
    uint8_t digest[32];
    sha256_raw(data, len, digest);
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        out_hex[i * 2] = hex[(digest[i] >> 4) & 0x0F];
        out_hex[i * 2 + 1] = hex[digest[i] & 0x0F];
    }
    out_hex[64] = '\0';
}

bool own_random_bytes(uint8_t *out, size_t nbytes) {
    if (!out || nbytes == 0) return false;
#ifdef _WIN32
    return BCryptGenRandom(NULL, out, (ULONG)nbytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) return false;
    size_t got = 0;
    while (got < nbytes) {
        ssize_t r = read(fd, out + got, nbytes - got);
        if (r <= 0) {
            close(fd);
            return false;
        }
        got += (size_t)r;
    }
    close(fd);
    return true;
#endif
}

bool own_hex_to_digits(const char *hex, char *out_digits, size_t out_cap) {
    if (!hex || !out_digits) return false;
    size_t n = strlen(hex);
    if (out_cap < n * 2 + 1) return false;
    for (size_t i = 0; i < n; ++i) {
        char c = hex[i];
        int v = (c >= '0' && c <= '9') ? (c - '0') :
                (c >= 'a' && c <= 'f') ? (10 + c - 'a') :
                (c >= 'A' && c <= 'F') ? (10 + c - 'A') : -1;
        if (v < 0) return false;
        out_digits[i * 2] = (char)('0' + (v / 10));
        out_digits[i * 2 + 1] = (char)('0' + (v % 10));
    }
    out_digits[n * 2] = '\0';
    return true;
}

bool own_digits_to_hex(const char *digits, char *out_hex, size_t out_cap) {
    if (!digits || !out_hex) return false;
    size_t n = strlen(digits);
    if (n == 0 || (n % 2) != 0 || out_cap < (n / 2) + 1) return false;
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i += 2) {
        if (digits[i] < '0' || digits[i] > '9' || digits[i + 1] < '0' || digits[i + 1] > '9') {
            return false;
        }
        int v = (digits[i] - '0') * 10 + (digits[i + 1] - '0');
        if (v < 0 || v > 15) return false;
        out_hex[i / 2] = hex[v];
    }
    out_hex[n / 2] = '\0';
    return true;
}

static bool ct_equal(const char *a, const char *b, size_t len) {
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < len; ++i) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0;
}

bool own_hmac_verify_and_prove(const char *password, const char *ra_hex,
                               const char *client_frame,
                               char *out_server_frame, size_t out_cap) {
    if (!password || !ra_hex || !client_frame || !out_server_frame) return false;
    if (strlen(ra_hex) != 64) return false;

    /* Expected client frame: *#<128_digits_Rb>*<128_digits_digest>## (total 261 bytes) */
    size_t flen = strlen(client_frame);
    if (flen != 261 || strncmp(client_frame, "*#", 2) != 0 ||
        client_frame[130] != '*' || strcmp(client_frame + 259, "##") != 0) {
        return false;
    }

    char rb_digits[129], digest_digits[129];
    memcpy(rb_digits, client_frame + 2, 128);
    rb_digits[128] = '\0';
    memcpy(digest_digits, client_frame + 131, 128);
    digest_digits[128] = '\0';

    char rb_hex[65], client_digest_hex[65];
    if (!own_digits_to_hex(rb_digits, rb_hex, sizeof(rb_hex)) ||
        !own_digits_to_hex(digest_digits, client_digest_hex, sizeof(client_digest_hex))) {
        return false;
    }

    char kab_hex[65];
    own_sha256_hex((const uint8_t *)password, strlen(password), kab_hex);

    /* Ra || Rb || "736F70653E" || "636F70653E" || Kab */
    char buf_in[64 + 64 + 20 + 64 + 1];
    snprintf(buf_in, sizeof(buf_in), "%s%s736F70653E636F70653E%s", ra_hex, rb_hex, kab_hex);
    char expected_hex[65];
    own_sha256_hex((const uint8_t *)buf_in, strlen(buf_in), expected_hex);

    if (!ct_equal(client_digest_hex, expected_hex, 64)) {
        return false;
    }

    /* Server proof: SHA256_hex(Ra || Rb || Kab) */
    char srv_in[64 + 64 + 64 + 1];
    snprintf(srv_in, sizeof(srv_in), "%s%s%s", ra_hex, rb_hex, kab_hex);
    char srv_hex[65];
    own_sha256_hex((const uint8_t *)srv_in, strlen(srv_in), srv_hex);

    char srv_digits[129];
    if (!own_hex_to_digits(srv_hex, srv_digits, sizeof(srv_digits))) {
        return false;
    }
    int w = snprintf(out_server_frame, out_cap, "*#%s##", srv_digits);
    return w > 0 && (size_t)w < out_cap;
}

bool own_hmac_client_respond(const char *password, const char *ra_frame,
                             char *out_client_frame, size_t out_cap) {
    if (!password || !ra_frame || !out_client_frame || out_cap < 262) return false;
    size_t flen = strlen(ra_frame);
    if (flen != 132 || strncmp(ra_frame, "*#", 2) != 0 || strcmp(ra_frame + 130, "##") != 0) {
        return false;
    }

    char ra_digits[129], ra_hex[65];
    memcpy(ra_digits, ra_frame + 2, 128);
    ra_digits[128] = '\0';
    if (!own_digits_to_hex(ra_digits, ra_hex, sizeof(ra_hex))) {
        return false;
    }

    uint8_t rb_raw[32];
    if (!own_random_bytes(rb_raw, sizeof(rb_raw))) {
        return false;
    }
    static const char hx[] = "0123456789abcdef";
    char rb_hex[65];
    for (size_t i = 0; i < 32; ++i) {
        rb_hex[i * 2] = hx[(rb_raw[i] >> 4) & 0x0F];
        rb_hex[i * 2 + 1] = hx[rb_raw[i] & 0x0F];
    }
    rb_hex[64] = '\0';

    char kab_hex[65];
    own_sha256_hex((const uint8_t *)password, strlen(password), kab_hex);

    char buf_in[64 + 64 + 20 + 64 + 1];
    snprintf(buf_in, sizeof(buf_in), "%s%s736F70653E636F70653E%s", ra_hex, rb_hex, kab_hex);
    char digest_hex[65];
    own_sha256_hex((const uint8_t *)buf_in, strlen(buf_in), digest_hex);

    char rb_digits[129], digest_digits[129];
    if (!own_hex_to_digits(rb_hex, rb_digits, sizeof(rb_digits)) ||
        !own_hex_to_digits(digest_hex, digest_digits, sizeof(digest_digits))) {
        return false;
    }
    int w = snprintf(out_client_frame, out_cap, "*#%s*%s##", rb_digits, digest_digits);
    return w > 0 && (size_t)w < out_cap;
}

bool own_open_calc_pass(const char *password, const char *nonce_frame,
                        char *out_frame, size_t out_cap) {
    if (!password || !nonce_frame || !out_frame || out_cap < 16) return false;
    size_t flen = strlen(nonce_frame);
    if (flen < 5 || strncmp(nonce_frame, "*#", 2) != 0 || strcmp(nonce_frame + flen - 2, "##") != 0) {
        return false;
    }
    char *endp = NULL;
    uint32_t num2 = (uint32_t)strtoul(password, &endp, 10);
    if (password[0] == '\0' || (endp && *endp != '\0')) return false;

    uint32_t num1 = 0;
    bool flag = true;
    for (size_t i = 2; i + 2 < flen; ++i) {
        char c = nonce_frame[i];
        if (c < '0' || c > '9') return false;
        if (c != '0' && flag) {
            num1 = num2;
            flag = false;
        }
        switch (c) {
            case '1': num1 = rotr32(num1, 7);  break;
            case '2': num1 = rotr32(num1, 4);  break;
            case '3': num1 = rotr32(num1, 3);  break;
            case '4': num1 = rotr32(num1, 1);  break;
            case '5': num1 = rotr32(num1, 5);  break;
            case '6': num1 = rotr32(num1, 12); break;
            case '7': num1 = rotr32(num1, 16); break;
            case '8': num1 = rotr32(num1, 21); break;
            case '9': num1 = rotr32(num1, 24); break;
            case '0': if (!flag) num1 = ~num1; break;
            default: break;
        }
    }
    int w = snprintf(out_frame, out_cap, "*#%u##", (unsigned)num1);
    return w > 0 && (size_t)w < out_cap;
}
