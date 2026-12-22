#pragma once
#include <so_util/so_util.h>

extern const so_default_dynlib audio_dynlib[]; // the OpenAL functions, ends with a NULL name
void audio_report(void);
void music_play(const char *name);
void music_stop(void);
void music_volume(float v);
