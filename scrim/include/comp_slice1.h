#ifndef COMP_SLICE1_HEADER
#define COMP_SLICE1_HEADER

/* comp_slice1.h -- the headless picture: backdrop plus one panel. */

#include <stdint.h>

enum {
    COMP_SLICE1_W = 320,
    COMP_SLICE1_H = 180,
    COMP_SLICE1_PX = 48,
    COMP_SLICE1_PY = 36,
    COMP_SLICE1_PW = 96,
    COMP_SLICE1_PH = 60
};

/* Fills dst (stride in pixels, at least the width). Returns 0, or -1. */
int comp_slice1_render(uint32_t *dst, int stride);

#endif
