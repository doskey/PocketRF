#pragma once

#include <lib/print/wrappers.h>

#define fgets __wrap_fgets
#define getchar __wrap_getchar
#define ungetc __wrap_ungetc
#define fflush __wrap_fflush
