/*
 * test/sha256.c -- request 04: hamlet_sha256 against the standard.
 * Compiled by test.sh; not part of the hamlet binary. Modes:
 *   kat                the hash of FIPS 180-4's example messages, and
 *                      of one message taken in pieces of every size
 *   file PATH PIECE    the hex digest of a file read PIECE bytes at a
 *                      time (the sheet compares it with sha256sum)
 */

/* Standard Headers */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local Headers */
#include "hamlet_sha256.h"

enum {
    SETUP_FAILED = 90,          /* the test could not get started */
    BAD_MODE = 91
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "sha256: %s\n", what);
    return code;
}

static int hash_is(const void *data, size_t n, const char *want)
{
    char hex[HAMLET_SHA256_HEX];

    hamlet_sha256_of(data, n, hex);
    return strcmp(hex, want) == 0;
}

static int mode_kat(void)
{
    static char million[1000000];
    static const char two_blocks[] =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    char whole[HAMLET_SHA256_HEX], pieces[HAMLET_SHA256_HEX];
    unsigned char digest[HAMLET_SHA256_BYTES];
    hamlet_sha256 s;
    size_t piece, at, take;

    /* FIPS 180-4's examples: the empty message, one block, a message
     * whose padding needs a second block, and a million letters. */
    if (!hash_is("", 0, "e3b0c44298fc1c149afbf4c8996fb924"
                 "27ae41e4649b934ca495991b7852b855"))
        return fail(1, "the empty message has the wrong digest");
    if (!hash_is("abc", 3, "ba7816bf8f01cfea414140de5dae2223"
                 "b00361a396177a9cb410ff61f20015ad"))
        return fail(2, "abc has the wrong digest");
    if (!hash_is(two_blocks, 56, "248d6a61d20638b8e5c026930c3e6039"
                 "a33ce45964ff2167f6ecedd419db06c1"))
        return fail(3, "the 448-bit example has the wrong digest");
    memset(million, 'a', sizeof million);
    if (!hash_is(million, sizeof million, "cdc76e5c9914fb9281a1c7e284d73e67"
                 "f1809a48a497200e046d39ccc7112cd0"))
        return fail(4, "a million letters have the wrong digest");

    /* Only the concatenation counts: 300 bytes in pieces of 1 to 130
     * bytes, which meets every way a piece can fall across a block. */
    for (at = 0; at < 300; at++)
        million[at] = (char)(at * 7 + 3);
    hamlet_sha256_of(million, 300, whole);
    for (piece = 1; piece <= 130; piece++) {
        hamlet_sha256_init(&s);
        for (at = 0; at < 300; at += take) {
            take = 300 - at < piece ? 300 - at : piece;
            hamlet_sha256_update(&s, million + at, take);
        }
        hamlet_sha256_final(&s, digest);
        hamlet_sha256_hex(digest, pieces);
        if (strcmp(whole, pieces) != 0)
            return fail(5, "a message taken in pieces has another digest");
    }
    /* An empty piece changes nothing, anywhere, and need not point at
     * anything; nor need an empty message. */
    if (!hash_is(NULL, 0, "e3b0c44298fc1c149afbf4c8996fb924"
                 "27ae41e4649b934ca495991b7852b855"))
        return fail(6, "an empty message at NULL has the wrong digest");
    hamlet_sha256_init(&s);
    hamlet_sha256_update(&s, million, 0);
    hamlet_sha256_update(&s, million, 100);
    hamlet_sha256_update(&s, NULL, 0);
    hamlet_sha256_update(&s, million + 100, 200);
    hamlet_sha256_final(&s, digest);
    hamlet_sha256_hex(digest, pieces);
    if (strcmp(whole, pieces) != 0)
        return fail(6, "an empty piece changed the digest");
    return 0;
}

static int mode_file(const char *path, const char *piece_arg)
{
    static unsigned char buf[4096];
    char hex[HAMLET_SHA256_HEX];
    unsigned char digest[HAMLET_SHA256_BYTES];
    hamlet_sha256 s;
    long piece;
    size_t n;
    FILE *fp;

    piece = piece_arg != NULL ? strtol(piece_arg, NULL, 10) : 0;
    if (path == NULL || piece < 1 || piece > (long)sizeof buf)
        return fail(BAD_MODE, "usage: sha256 file PATH PIECE");
    fp = fopen(path, "rb");
    if (fp == NULL)
        return fail(SETUP_FAILED, "the file could not be opened");
    hamlet_sha256_init(&s);
    while ((n = fread(buf, 1, (size_t)piece, fp)) > 0)
        hamlet_sha256_update(&s, buf, n);
    fclose(fp);
    hamlet_sha256_final(&s, digest);
    hamlet_sha256_hex(digest, hex);
    printf("%s\n", hex);
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "kat") == 0)
        return mode_kat();
    if (strcmp(mode, "file") == 0)
        return mode_file(argc > 2 ? argv[2] : NULL, argc > 3 ? argv[3] : NULL);
    return fail(BAD_MODE, "usage: sha256 kat|file PATH PIECE");
}
