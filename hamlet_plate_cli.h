/*
 * hamlet_plate_cli.h -- the command's fifth form: a plate from a seed,
 * run for a span and printed (request E1-01, design H.5 and H.7).
 * The CLI's own: not one of the files vigil links.
 */
#ifndef HAMLET_PLATE_CLI_H
#define HAMLET_PLATE_CLI_H

/* Standard Headers */
#include <stdint.h>

/* What the flags said. */
typedef struct {
    const char *prog;
    uint32_t seed;
    long long ticks;            /* -1: not given */
    long long days;             /* -1: not given */
    int map_w, map_h;           /* 0: no map */
    int events;                 /* 1: the table of events after the dump */
    int hash;                   /* 1: the state hash after the dump */
    int watch;                  /* 1: the map in place as the plate runs */
    int speed;                  /* watch: times the pace of bodies */
    const char *edition;        /* NULL: the first */
} hamlet_plate_opts;

/* Runs the plate and prints: the dump, then the hash, the map and the
 * events as asked. The exit code: 0, or 1 for a refusal or a plate
 * that stopped (stderr says which). Reads no stdin. */
int hamlet_plate_cli(const hamlet_plate_opts *o);

#endif
