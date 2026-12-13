// SPDX-License-Identifier: Apache-2.0
// Stateless stand-ins for the speaker and headphone backends: the stereo output is the first two input channels.
#include "speaker_pcm.h"
#include "headphones/headphones.h"
#include <stdlib.h>
#include <string.h>
struct sheng_speaker_pcm { unsigned width; };
struct sheng_hp_pcm { unsigned width; };
int sheng_speaker_pcm_open(sheng_speaker_pcm **slot, const char *a, unsigned r, uint32_t in, uint32_t out, unsigned cap, unsigned i, float v, unsigned b) {
  (void)a;(void)r;(void)out;(void)cap;(void)i;(void)v;(void)b;
  *slot = calloc(1, sizeof(**slot)); (*slot)->width = __builtin_popcount(in); return 0; }
// Stereo fold: left = channel 0, right = channel 1 of each frame, scaled; stateless.
int sheng_speaker_pcm_process(sheng_speaker_pcm *s, const float *in, size_t samples, float *out, size_t cap) {
  if (samples != 480u * s->width || cap < 960) return -22;
  for (size_t f = 0; f < 480; f++) { out[2*f] = in[f*s->width]; out[2*f+1] = in[f*s->width+1]; }
  return 0; }
int sheng_speaker_pcm_close(sheng_speaker_pcm **slot) { free(*slot); *slot = 0; return 0; }
int sheng_hp_open(sheng_hp_pcm **slot, const char *a, uint32_t route, unsigned r, uint32_t in, uint32_t out, unsigned cap) { (void)a;(void)route;(void)r;(void)out;(void)cap; *slot = calloc(1, sizeof(**slot)); (*slot)->width = __builtin_popcount(in); return 0; }
int sheng_hp_process(sheng_hp_pcm *s, const float *in, size_t samples, float *out, size_t cap) {
  if (samples != 480u * s->width || cap < 960) return -22;
  for (size_t f = 0; f < 480; f++) { out[2*f] = in[f*s->width]; out[2*f+1] = in[f*s->width+1]; }
  return 0; }
int sheng_hp_close(sheng_hp_pcm **slot) { free(*slot); *slot = 0; return 0; }
