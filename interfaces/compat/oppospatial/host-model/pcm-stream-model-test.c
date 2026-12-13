// SPDX-License-Identifier: Apache-2.0
// Host model of pcm_stream.c: exact 480-frame delay, in-place equals separate buffers, drain tail, EPIPE after drain.
#include "pcm_stream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED line %d: %s (seed %u)\n", __LINE__, #x, seed); abort(); } } while (0)
static unsigned seed, rng;
static unsigned next(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void run(unsigned width, int inplace, int hp, size_t total) {
  uint32_t in_mask = width == 2 ? 3 : width == 6 ? 0x3f : width == 8 ? 0xff : 0xfff;
  sheng_spatial_pcm_stream *s = NULL;
  CHECK(!(hp ? sheng_spatial_pcm_headphones_open(&s, "", 0x80, 48000, in_mask, 3, width)
             : sheng_spatial_pcm_stream_open(&s, "", 48000, in_mask, 3, width, 0, 0.f, 0)));
  float *in = calloc(total * width + 8, 4), *out = calloc(total * 2 + 1000 * 2 + 8, 4);
  for (size_t i = 0; i < total * width; i++) in[i] = (float)((i * 2654435761u) >> 9) / (float)(1u << 23) - 0.5f;
  float *buf = calloc((total + 1300) * (width > 2 ? width : 2) + 8, 4);
  size_t fed = 0, got = 0;
  while (fed < total) {
    size_t n = 1 + next() % 1300; if (n > total - fed) n = total - fed;
    memcpy(buf, in + fed * width, n * width * 4);
    float *o = inplace ? buf : out + got * 2;
    if (!inplace) { CHECK(!sheng_spatial_pcm_stream_process(s, buf, n, o, n)); }
    else { CHECK(!sheng_spatial_pcm_stream_process(s, buf, n, buf, n)); memcpy(out + got * 2, buf, n * 8); }
    fed += n; got += n;
  }
  // main stream: out[t] = left/right of input frame t-480 (zero before)
  for (size_t t = 0; t < total; t++) for (int c = 0; c < 2; c++) {
    float want = t >= 480 ? in[(t - 480) * width + c] : 0.f;
    CHECK(out[t * 2 + c] == want);
  }
  // drain emits exactly the owed tail, then reports zero
  float *tail = calloc(480 * 2 + 16, 4); size_t w1 = 0, w2 = 0, total_tail = 0;
  while (1) {
    size_t cap = 1 + next() % 300;
    int rc = sheng_spatial_pcm_stream_drain(s, tail + total_tail * 2, cap < 480 - total_tail ? cap : 480 - total_tail, &w1);
    CHECK(rc == 0); if (!w1) break; total_tail += w1; CHECK(total_tail <= 480);
  }
  if (total == 0) CHECK(total_tail == 0);
  else {
    CHECK(total_tail == 480);
    for (size_t k = 0; k < 480; k++) for (int c = 0; c < 2; c++) {
      int64_t src = (int64_t)(total + k) - 480;
      float want = src >= 0 && (size_t)src < total ? in[src * width + c] : 0.f;
      CHECK(tail[k * 2 + c] == want);
    }
  }
  CHECK(sheng_spatial_pcm_stream_drain(s, tail, 480, &w2) == 0 && w2 == 0);
  CHECK(sheng_spatial_pcm_stream_process(s, in, 1, out, 1) == -32); // EPIPE after drain
  CHECK(!sheng_spatial_pcm_stream_close(&s) && !s);
  free(in); free(out); free(buf); free(tail);
}
int main(void) {
  long n = 0;
  for (seed = 1; seed <= 1500; seed++) {
    rng = seed * 2654435761u | 1;
    unsigned widths[] = {2, 6, 8, 12};
    run(widths[next() % 4], next() & 1, next() & 1, next() % 3000);
    n++;
  }
  printf("pcm stream model: %ld runs ok\n", n);
}
