/*
 * tools/batch_plate.h -- hamlet-batch --mode plate (request E1-01,
 * design H.6). The runner's own; not part of the library.
 */
#ifndef TOOLS_BATCH_PLATE_H
#define TOOLS_BATCH_PLATE_H

/* Standard Headers */
#include <stdio.h>

/* The whole of a --mode plate run, from the command's own arguments:
 * the flags are read, the seeds played and the summary printed. usage
 * prints the runner's forms, for a flag that is none. The exit code:
 * 0, or 1 for a refusal, a file that cannot be written, a plate that
 * stopped, or a count that must be 0 and is not. */
int batch_plate(int argc, char **argv, void (*usage)(FILE *));

#endif
