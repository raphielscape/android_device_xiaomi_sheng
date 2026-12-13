// SPDX-License-Identifier: Apache-2.0
// Identity stand-in for the stock AudioX core, with open/close accounting.
#include "oreality.h"
#include <stdlib.h>
#include <string.h>
struct sheng_oreality { int dummy; };
static int open_count = 0, close_count = 0;
int sheng_oreality_open(sheng_oreality **slot, const void *hp, size_t hb, const void *room, size_t rb) {
  (void)hp; (void)hb; (void)room; (void)rb;
  *slot = calloc(1, sizeof(**slot)); open_count++; return 0;
}
int sheng_oreality_process(sheng_oreality *s, const int32_t *in, size_t n, int32_t *out, size_t cap) {
  (void)s; if (n != SHENG_OREALITY_SAMPLES || cap < n) return -22;
  memmove(out, in, n * sizeof(int32_t)); return 0;   // identity core
}
int sheng_oreality_close(sheng_oreality **slot) {
  if (*slot) { free(*slot); *slot = 0; close_count++; } return 0;
}
int mock_balance(void) { return open_count - close_count; }
