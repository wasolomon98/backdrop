#include "prims.h"

#include <stdint.h>

volatile uint64_t bench_sink;

typedef struct bench_cmd {
    unsigned char kind;
    unsigned char x;
} bench_cmd;

#define PRIMS_KIND_X(name)                                                          \
    void bench_full_##name(const bench_cmd *c, uint32_t *buf)                       \
    {                                                                               \
        prims_span_fill_opaque(buf + c->x, 0, 16,                                   \
                               0xFF000000u | (uint32_t)PRIMS_##name * 0x010101u);   \
    }                                                                               \
    void bench_empty_##name(const bench_cmd *c, uint32_t *buf)                      \
    {                                                                               \
        (void)buf;                                                                  \
        bench_sink += (uint64_t)PRIMS_##name + c->x;                                \
    }
PRIMS_KINDS(PRIMS_KIND_X)
#undef PRIMS_KIND_X
