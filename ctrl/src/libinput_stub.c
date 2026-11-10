/* libinput_stub.c -- the garden seat is not opened here.
 * Replace this file on the garden box. The header stays. */

#include "ctrl_libinput.h"

#include <errno.h>

int ctrl_source_libinput_open(ctrl_source *src, const char *seat)
{
    (void)src;
    (void)seat;
    errno = ENOTSUP;
    return -1;
}
