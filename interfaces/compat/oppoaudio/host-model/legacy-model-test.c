// SPDX-License-Identifier: Apache-2.0
// Host model of the legacy insert effect with an identity core. Not a replacement for verify-legacy.sh.
#include <hardware/audio_effect.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern audio_effect_library_t AUDIO_EFFECT_LIBRARY_INFO_SYM;
extern int mock_balance(void);
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAILED line %d: %s (seed %u)\n", __LINE__, #x, seed); abort(); } } while (0)
static unsigned seed, rng;
static unsigned next(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static int cmd(effect_handle_t h, uint32_t c, void *data, uint32_t size) {
  int32_t reply = 0x5a5a; uint32_t cap = sizeof(reply);
  int rc = (*h)->command(h, c, size, data, &cap, &reply); CHECK(rc == 0); return reply;
}
static void run(int s16, int inplace, int total, int disable_at) {
  effect_uuid_t u = {0xfa3eb8d7, 0xa19d, 0x49d5, 0x9ad4, {0xb4, 0x1d, 0x34, 0xe0, 0x60, 0x72}};
  effect_handle_t h; CHECK(AUDIO_EFFECT_LIBRARY_INFO_SYM.create_effect(&u, 0, 0, &h) == 0);
  CHECK(cmd(h, EFFECT_CMD_INIT, 0, 0) == 0);
  effect_config_t cfg = {0};
  cfg.inputCfg = (buffer_config_t){.samplingRate = 48000, .channels = AUDIO_CHANNEL_OUT_STEREO,
      .format = s16 ? AUDIO_FORMAT_PCM_16_BIT : AUDIO_FORMAT_PCM_32_BIT, .accessMode = EFFECT_BUFFER_ACCESS_READ, .mask = EFFECT_CONFIG_ALL & ~EFFECT_CONFIG_BUFFER};
  cfg.outputCfg = cfg.inputCfg; cfg.outputCfg.accessMode = EFFECT_BUFFER_ACCESS_WRITE;
  CHECK(cmd(h, EFFECT_CMD_SET_CONFIG, &cfg, sizeof(cfg)) == 0);
  CHECK(cmd(h, EFFECT_CMD_ENABLE, 0, 0) == 0);
  size_t cap = total + 2000;
  int32_t *in = calloc(cap * 2, 4), *out = calloc(cap * 2, 4); int32_t *dry = calloc(cap * 2, 4);
  // sample values: distinct, 16-bit safe so S16 round trips exactly
  for (size_t i = 0; i < cap * 2; i++) in[i] = (int32_t)(((uint32_t)(i * 2654435761u)) >> 16) - 32768;
  size_t fed = 0, produced = 0; int disabled = 0; int enodata = 0;
  size_t stride = s16 ? 2 : 4;
  uint8_t *ibuf = calloc(cap * 2 + 8, 4), *obuf = calloc(cap * 2 + 8, 4);
  while (produced < (size_t)total + 480 + 600 && !enodata) {
    size_t n = 1 + next() % 1200;
    if (!disabled && fed >= (size_t)disable_at) { CHECK(cmd(h, EFFECT_CMD_DISABLE, 0, 0) == 0); disabled = 1; }
    if (!disabled && fed + n > (size_t)disable_at) n = disable_at - fed ? disable_at - fed : 1;
    // after DISABLE keep feeding "dry" marker frames; they must pass through only after the tail
    for (size_t i = 0; i < n * 2; i++) {
      int32_t v = disabled ? 12345 + (int32_t)((produced + i) & 0x7ff) : in[fed * 2 + i];
      if (s16) ((int16_t *)ibuf)[i] = (int16_t)v; else ((int32_t *)ibuf)[i] = v;
    }
    audio_buffer_t ib = {.frameCount = n, .raw = ibuf}, ob = {.frameCount = n, .raw = inplace ? ibuf : obuf};
    int rc = (*h)->process(h, &ib, &ob);
    if (rc == -ENODATA) { CHECK(disabled); enodata = 1; break; }
    CHECK(rc == 0);
    uint8_t *res = inplace ? ibuf : obuf;
    for (size_t i = 0; i < n * 2; i++) out[produced * 2 + i] = s16 ? ((int16_t *)res)[i] : ((int32_t *)res)[i];
    if (!disabled) fed += n;
    else for (size_t i = 0; i < n * 2; i++) dry[produced * 2 + i] = 12345 + (int32_t)((produced + i) & 0x7ff);
    produced += n;
  }
  (void)stride;
  CHECK(fed == (size_t)disable_at);
  // frames output while enabled: out[t] == in[t-480] (zero before 480)
  for (size_t t = 0; t < fed; t++)
    for (int c = 0; c < 2; c++) {
      int32_t want = t >= 480 ? in[(t - 480) * 2 + c] : 0;
      CHECK(out[t * 2 + c] == want);
    }
  // drained tail: next 480 frames hold in[fed-480 ..) (or zeros before frame 0)
  if (fed == 0) { CHECK(enodata && produced == 0); goto done; }  // nothing accepted: nothing owed
  for (size_t k = 0; k < 480; k++) {
    size_t t = fed + k;
    for (int c = 0; c < 2; c++) {
      int64_t src = (int64_t)t - 480;                       // input frame that belongs at output t
      int32_t want = src >= 0 && (size_t)src < fed ? in[src * 2 + c] : 0;
      CHECK(produced > t); CHECK(out[t * 2 + c] == want);
    }
  }
  // after the queue is empty, frames pass dry until the callback that ends the tail; then -ENODATA
  CHECK(enodata || produced >= fed + 480);
  for (size_t t = fed + 480; t < produced; t++)
    for (int c = 0; c < 2; c++) CHECK(out[t * 2 + c] == dry[t * 2 + c]);
done:
  CHECK(AUDIO_EFFECT_LIBRARY_INFO_SYM.release_effect(h) == 0);
  free(in); free(out); free(dry); free(ibuf); free(obuf);
}
int main(void) {
  long runs = 0;
  for (seed = 1; seed <= 4000; seed++) {
    rng = seed * 2654435761u | 1;
    int total = 1 + next() % 2600, s16 = next() & 1, inplace = next() & 1;
    int disable_at = next() % (total + 1);
    run(s16, inplace, total, disable_at); runs++;
  }
  CHECK(mock_balance() == 0);
  printf("legacy effect model: %ld runs ok\n", runs);
  return 0;
}
