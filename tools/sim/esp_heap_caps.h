#pragma once
#include <stdlib.h>
#define heap_caps_malloc(n, flags) malloc(n)
#define heap_caps_realloc(p, n, flags) realloc(p, n)
#define heap_caps_free(p) free(p)
