/*
 * hamlet_sha256.h -- SHA-256 (FIPS 180-4) for hamlet's tools.
 *
 * Provides: a streaming hash on a context the caller owns, and the
 * digest as lowercase hex. No allocation and no way to fail. ISO C99
 * only. Not one of the files vigil links.
 */
#ifndef HAMLET_SHA256_H
#define HAMLET_SHA256_H

/* Standard Headers */
#include <stddef.h>
#include <stdint.h>

/* Constants */
enum {
    HAMLET_SHA256_BYTES = 32,
    HAMLET_SHA256_HEX = 65      /* 64 digits and the terminator */
};

/* A hash in progress. Start it with hamlet_sha256_init; it holds no
 * pointer and needs no release. */
typedef struct {
    uint32_t h[8];              /* the state so far */
    uint64_t nbytes;            /* bytes taken in all */
    unsigned char buf[64];      /* the block being filled */
    size_t nbuf;                /* bytes of it in use */
} hamlet_sha256;

/* Hashing */
void hamlet_sha256_init(hamlet_sha256 *s);
/* Take n more bytes. The pieces may be of any size, none included
 * (data may then be NULL): only their concatenation counts. */
void hamlet_sha256_update(hamlet_sha256 *s, const void *data, size_t n);
/* Finish and write the digest. The context is spent: init it again
 * before any further use. */
void hamlet_sha256_final(hamlet_sha256 *s,
                         unsigned char digest[HAMLET_SHA256_BYTES]);

/* Text */
/* The digest as 64 lowercase hex digits and a terminator. */
void hamlet_sha256_hex(const unsigned char digest[HAMLET_SHA256_BYTES],
                       char out[HAMLET_SHA256_HEX]);
/* The hex digest of one whole buffer. */
void hamlet_sha256_of(const void *data, size_t n, char out[HAMLET_SHA256_HEX]);

#endif
