#include "prims.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void be32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static int chunk(FILE *fp, const char *type, const unsigned char *data, unsigned long n)
{
    unsigned char lenb[4], crcb[4];
    unsigned long c = crc32(0L, Z_NULL, 0);
    be32(lenb, n);
    c = crc32(c, (const Bytef *)type, 4);
    if (n) c = crc32(c, data, (uInt)n);
    be32(crcb, c);
    if (fwrite(lenb, 1, 4, fp) != 4) return -1;
    if (fwrite(type, 1, 4, fp) != 4) return -1;
    if (n && fwrite(data, 1, n, fp) != n) return -1;
    if (fwrite(crcb, 1, 4, fp) != 4) return -1;
    return 0;
}

int prims_write_png(const char *path, const uint32_t *px, int w, int h)
{
    size_t stride = (size_t)w * 4u + 1u;
    size_t raw_n = stride * (size_t)h;
    unsigned char *raw, *comp;
    uLongf comp_n;
    FILE *fp;
    int y, x;
    unsigned char ihdr[13];
    if (!path || !px || w < 1 || h < 1) return -1;
    raw = (unsigned char *)malloc(raw_n);
    if (!raw) return -1;
    for (y = 0; y < h; ++y) {
        unsigned char *row = raw + stride * (size_t)y;
        row[0] = 0;
        for (x = 0; x < w; ++x) {
            uint32_t p = px[(size_t)y * (size_t)w + (size_t)x];
            row[1 + x * 4] = (unsigned char)((p >> 16) & 255);
            row[2 + x * 4] = (unsigned char)((p >> 8) & 255);
            row[3 + x * 4] = (unsigned char)(p & 255);
            row[4 + x * 4] = (unsigned char)((p >> 24) & 255);
        }
    }
    comp_n = compressBound((uLong)raw_n);
    comp = (unsigned char *)malloc(comp_n);
    if (!comp) {
        free(raw);
        return -1;
    }
    if (compress2(comp, &comp_n, raw, (uLong)raw_n, 1) != Z_OK) {
        free(comp);
        free(raw);
        return -1;
    }
    free(raw);
    fp = fopen(path, "wb");
    if (!fp) {
        free(comp);
        return -1;
    }
    fwrite("\211PNG\r\n\032\n", 1, 8, fp);
    be32(ihdr, (unsigned long)w);
    be32(ihdr + 4, (unsigned long)h);
    ihdr[8] = 8;
    ihdr[9] = 6;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;
    if (chunk(fp, "IHDR", ihdr, 13) != 0 || chunk(fp, "IDAT", comp, comp_n) != 0 ||
        chunk(fp, "IEND", 0, 0) != 0) {
        fclose(fp);
        free(comp);
        return -1;
    }
    free(comp);
    if (fclose(fp) != 0) return -1;
    return 0;
}
