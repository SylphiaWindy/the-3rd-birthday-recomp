/* In front of every C file of game.so (prepare.py, -include): the same sources as on Windows, where
 * only what says dllexport leaves the library. Hidden names are also what keeps calls between the
 * generated functions direct (no jump through a table for each). The C library's headers come first:
 * its functions do come from outside. */
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <limits.h>
#include <malloc.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define __declspec(x) __attribute__((visibility("default")))
#define __cdecl
#pragma GCC visibility push(hidden)
