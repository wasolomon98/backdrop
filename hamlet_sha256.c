/*
 * hamlet_sha256.c -- SHA-256 (FIPS 180-4) for hamlet's tools.
 * Provides: init, update, final, and the digest as hex.
 * Assumptions: ISO C99 only; bytes are 8 bits; a message is shorter
 * than 2^61 bytes. Written from the standard; the sheet checks it
 * against the standard's own examples and against sha256sum.
 */

/* Local Headers */
#include "hamlet_sha256.h"

/* Standard Headers */
#include <string.h>

/* The first 32 bits of the fractional parts of the cube roots of the
 * first 64 primes (FIPS 180-4, 4.2.2). */
static const uint32_t K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
    0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
    0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
    0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
    0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
    0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
    0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
    0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static uint32_t rotr(uint32_t x, int n)
{
    return (x >> n) | (x << (32 - n));
}

/* One 64-byte block into the state (FIPS 180-4, 6.2.2). */
static void block(uint32_t h[8], const unsigned char *p)
{
    uint32_t w[64], a[8], t1, t2, s0, s1;
    int i;

    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) |
               ((uint32_t)p[4 * i + 2] << 8) | (uint32_t)p[4 * i + 3];
    for (i = 16; i < 64; i++) {
        s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    for (i = 0; i < 8; i++)
        a[i] = h[i];
    for (i = 0; i < 64; i++) {
        s1 = rotr(a[4], 6) ^ rotr(a[4], 11) ^ rotr(a[4], 25);
        t1 = a[7] + s1 + ((a[4] & a[5]) ^ (~a[4] & a[6])) + K[i] + w[i];
        s0 = rotr(a[0], 2) ^ rotr(a[0], 13) ^ rotr(a[0], 22);
        t2 = s0 + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
        a[7] = a[6];
        a[6] = a[5];
        a[5] = a[4];
        a[4] = a[3] + t1;
        a[3] = a[2];
        a[2] = a[1];
        a[1] = a[0];
        a[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++)
        h[i] += a[i];
}

void hamlet_sha256_init(hamlet_sha256 *s)
{
    /* The first 32 bits of the fractional parts of the square roots
     * of the first 8 primes (FIPS 180-4, 5.3.3). */
    static const uint32_t h0[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };

    memcpy(s->h, h0, sizeof s->h);
    s->nbytes = 0;
    s->nbuf = 0;
    memset(s->buf, 0, sizeof s->buf);
}

void hamlet_sha256_update(hamlet_sha256 *s, const void *data, size_t n)
{
    const unsigned char *p = data;
    size_t take;

    if (n == 0)
        return;                 /* data may be NULL then */
    s->nbytes += n;
    if (s->nbuf > 0) {
        take = sizeof s->buf - s->nbuf;
        if (take > n)
            take = n;
        memcpy(s->buf + s->nbuf, p, take);
        s->nbuf += take;
        p += take;
        n -= take;
        if (s->nbuf < sizeof s->buf)
            return;
        block(s->h, s->buf);
        s->nbuf = 0;
    }
    for (; n >= sizeof s->buf; p += sizeof s->buf, n -= sizeof s->buf)
        block(s->h, p);
    memcpy(s->buf, p, n);
    s->nbuf = n;
}

void hamlet_sha256_final(hamlet_sha256 *s,
                         unsigned char digest[HAMLET_SHA256_BYTES])
{
    uint64_t bits = s->nbytes * 8;
    int i;

    /* A 1 bit, zeros to 56 bytes mod 64, then the length in bits. */
    s->buf[s->nbuf++] = 0x80;
    if (s->nbuf > 56) {
        memset(s->buf + s->nbuf, 0, sizeof s->buf - s->nbuf);
        block(s->h, s->buf);
        s->nbuf = 0;
    }
    memset(s->buf + s->nbuf, 0, 56 - s->nbuf);
    for (i = 0; i < 8; i++)
        s->buf[56 + i] = (unsigned char)(bits >> (56 - 8 * i));
    block(s->h, s->buf);
    for (i = 0; i < HAMLET_SHA256_BYTES; i++)
        digest[i] = (unsigned char)(s->h[i / 4] >> (24 - 8 * (i % 4)));
}

void hamlet_sha256_hex(const unsigned char digest[HAMLET_SHA256_BYTES],
                       char out[HAMLET_SHA256_HEX])
{
    static const char digits[] = "0123456789abcdef";
    int i;

    for (i = 0; i < HAMLET_SHA256_BYTES; i++) {
        out[2 * i] = digits[digest[i] >> 4];
        out[2 * i + 1] = digits[digest[i] & 15];
    }
    out[2 * HAMLET_SHA256_BYTES] = '\0';
}

void hamlet_sha256_of(const void *data, size_t n, char out[HAMLET_SHA256_HEX])
{
    hamlet_sha256 s;
    unsigned char digest[HAMLET_SHA256_BYTES];

    hamlet_sha256_init(&s);
    hamlet_sha256_update(&s, data, n);
    hamlet_sha256_final(&s, digest);
    hamlet_sha256_hex(digest, out);
}
