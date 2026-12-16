#pragma once
// Minimal SDL3_mixer compatibility header for adv_kys.
#include "SDL3/SDL.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MIX_Mixer MIX_Mixer;
typedef struct MIX_Track MIX_Track;
typedef struct MIX_Audio MIX_Audio;

#define MIX_PROP_AUDIO_LOAD_IOSTREAM_POINTER "SDL_mixer.audio.load.iostream"
#define MIX_PROP_AUDIO_DECODER_STRING "SDL_mixer.audio.decoder"
#define MIX_PROP_PLAY_FADE_IN_MILLISECONDS_NUMBER "SDL_mixer.play.fade_in_milliseconds"
#define MIX_PROP_PLAY_LOOPS_NUMBER "SDL_mixer.play.loops"

bool MIX_Init(void);
void MIX_Quit(void);
MIX_Mixer* MIX_CreateMixerDevice(SDL_AudioDeviceID device, const SDL_AudioSpec* spec);
MIX_Track* MIX_CreateTrack(MIX_Mixer* mixer);
MIX_Audio* MIX_LoadAudio(MIX_Mixer* mixer, const char* path, bool predecode);
MIX_Audio* MIX_LoadAudioWithProperties(SDL_PropertiesID props);
void MIX_DestroyAudio(MIX_Audio* audio);
bool MIX_PlayTrack(MIX_Track* track, SDL_PropertiesID options);
bool MIX_StopTrack(MIX_Track* track, Sint64 fade_out_ms);
bool MIX_PauseTrack(MIX_Track* track);
bool MIX_ResumeTrack(MIX_Track* track);
bool MIX_TrackPlaying(MIX_Track* track);
bool MIX_SetTrackGain(MIX_Track* track, float gain);
bool MIX_SetTrackAudio(MIX_Track* track, MIX_Audio* audio);
Sint64 MIX_GetTrackPlaybackPosition(MIX_Track* track);
bool MIX_SetTrackPlaybackPosition(MIX_Track* track, Sint64 position);

#ifdef __cplusplus
}
#endif
