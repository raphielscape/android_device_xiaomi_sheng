#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef int audio_format_t; typedef uint32_t audio_channel_mask_t; typedef int audio_devices_t; typedef int audio_session_t; typedef int audio_source_t; typedef int audio_io_handle_t; typedef int audio_mode_t; typedef int audio_stream_type_t; typedef int audio_usage_t;
#define AUDIO_FORMAT_PCM_16_BIT 1
#define AUDIO_FORMAT_PCM_32_BIT 3
#define AUDIO_CHANNEL_OUT_STEREO 3u
typedef struct { uint32_t timeLow; uint16_t timeMid; uint16_t timeHiAndVersion; uint16_t clockSeq; uint8_t node[6]; } audio_uuid_t;
