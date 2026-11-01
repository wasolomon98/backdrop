/* p6png.c -- turn one binary PPM (P6) on stdin into a PNG on stdout.
 *
 * A filter (CONTRACT 8): no flags but -z, no operands. GNOME loads wallpapers through
 * gdk-pixbuf, which reads PNG and not PPM; this is the one step between the frame and the
 * desktop. The PNG is truecolour 8-bit, unfiltered, deflated at the level given by -z (default 0:
 * stored, no compression, which is the cheapest to write and to read for a picture that is
 * rewritten several times a second). The only library is zlib, for the deflate and the CRC.
 * Refuses by name: a header that is not P6 with maxval 255, a short body, trailing bytes. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define PROG "p6png"
#define SIZE_MAX_PX 16384

static void usage(FILE *to)
{
    fprintf(to, "usage: " PROG " [-z LEVEL]  < frame.ppm > frame.png\n"
                "       " PROG " --help\n");
}

static int fail(const char *msg)
{
    fprintf(stderr, PROG ": %s\n", msg);
    return 1;
}

/* One header token: skips white space and # comments, then reads digits. -1 if there is none. */
static long header_number(FILE *in)
{
    int c;
    for (;;) {
        c = getc(in);
        if (c == '#') { while (c != '\n' && c != EOF) c = getc(in); continue; }
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') continue;
        break;
    }
    if (c < '0' || c > '9') return -1;
    long v = 0;
    while (c >= '0' && c <= '9') {
        v = v * 10 + (c - '0');
        if (v > 1000000) return -1;
        c = getc(in);
    }
    ungetc(c, in);
    return v;
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}

static int write_chunk(FILE *out, const char *type, const unsigned char *data, unsigned long len)
{
    unsigned char head[8], tail[4];
    put32(head, len);
    memcpy(head + 4, type, 4);
    unsigned long crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, head + 4, 4);
    if (len) crc = crc32(crc, data, (uInt)len);
    put32(tail, crc);
    if (fwrite(head, 1, 8, out) != 8) return 0;
    if (len && fwrite(data, 1, len, out) != len) return 0;
    return fwrite(tail, 1, 4, out) == 4;
}

int main(int argc, char **argv)
{
    int level = 0, i = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(stdout); return 0; }
        if (strcmp(argv[i], "-z") != 0) {
            fprintf(stderr, PROG ": unknown flag '%s'\n", argv[i]);
            usage(stderr);
            return 1;
        }
        if (++i >= argc) { fprintf(stderr, PROG ": -z needs a value\n"); usage(stderr); return 1; }
        if (strlen(argv[i]) != 1 || argv[i][0] < '0' || argv[i][0] > '9') {
            fprintf(stderr, PROG ": level is not 0 to 9: '%s'\n", argv[i]);
            return 1;
        }
        level = argv[i][0] - '0';
    }
    if (i < argc) {
        fprintf(stderr, PROG ": takes no operands, got '%s'\n", argv[i]);
        usage(stderr);
        return 1;
    }

    if (getc(stdin) != 'P' || getc(stdin) != '6')
        return fail("input is not a P6 picture (no 'P6' magic)");
    long w = header_number(stdin), h = header_number(stdin), maxval = header_number(stdin);
    if (w < 1 || h < 1) return fail("header has no width and height");
    if (w > SIZE_MAX_PX || h > SIZE_MAX_PX)
        return fail("picture is larger than 16384 pixels a side");
    if (maxval != 255) return fail("maxval is not 255 (only 8-bit pictures)");
    int sep = getc(stdin);
    if (sep != ' ' && sep != '\t' && sep != '\n' && sep != '\r')
        return fail("header does not end in one white space byte");

    size_t row = (size_t)w * 3;
    size_t raw_len = (row + 1) * (size_t)h;
    unsigned char *raw = malloc(raw_len);
    if (!raw) return fail("out of memory");
    for (long y = 0; y < h; y++) {
        unsigned char *r = raw + (size_t)y * (row + 1);
        r[0] = 0;                                          // PNG filter type 0: none
        if (fread(r + 1, 1, row, stdin) != row) {
            free(raw);
            return fail("body is shorter than the header says");
        }
    }
    if (getc(stdin) != EOF) { free(raw); return fail("bytes after the end of the picture"); }

    uLongf z_len = compressBound((uLong)raw_len);
    unsigned char *z = malloc(z_len);
    if (!z) { free(raw); return fail("out of memory"); }
    if (compress2(z, &z_len, raw, (uLong)raw_len, level) != Z_OK) {
        free(raw);
        free(z);
        return fail("deflate failed");
    }
    free(raw);

    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    unsigned char ihdr[13];
    put32(ihdr, (unsigned long)w);
    put32(ihdr + 4, (unsigned long)h);
    // 8 bits, truecolour, deflate, adaptive filtering, no interlace
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    int ok = fwrite(sig, 1, 8, stdout) == 8 && write_chunk(stdout, "IHDR", ihdr, 13) &&
             write_chunk(stdout, "IDAT", z, (unsigned long)z_len) &&
             write_chunk(stdout, "IEND", NULL, 0) &&
             fflush(stdout) == 0;
    free(z);
    if (!ok) {
        fprintf(stderr, PROG ": cannot write the picture: %s\n", strerror(errno));
        return 1;
    }
    return 0;
}
