#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static FILE *mock_fopen(const char *path, const char *mode) {
  (void)mode;
  size_t n = strstr(path, "HP_MUSIC") ? 56280 : 429420;
  void *buf = calloc(1, n);
  return fmemopen(buf, n, "rb");
}
#define fopen mock_fopen
