// Synthesised game audio for the ES8311 codec on Cardputer ADV (see audio.cpp).
#pragma once
#include "wf/state.h"

void audio_init(void);
void audio_toggle_mute(void);
void audio_feed(const Heard& heard, float boost, float slow, bool plane, float threat);
