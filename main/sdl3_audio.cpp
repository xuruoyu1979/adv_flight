// SDL audio + SDL3_mixer stubs for adv_kys (no audio output yet).
#include "SDL3/SDL.h"
#include "SDL3_mixer/SDL_mixer.h"

#include <cstdlib>
#include <cstring>

struct SDL_AudioStream
{
    SDL_AudioDeviceID dev = 1;
    SDL_AudioSpec spec{};
    SDL_AudioStreamCallback cb = nullptr;
    void* ud = nullptr;
    float gain = 1.0f;
};

SDL_AudioStream* SDL_OpenAudioDeviceStream(SDL_AudioDeviceID devid, const SDL_AudioSpec* spec,
                                           SDL_AudioStreamCallback callback, void* userdata)
{
    auto* s = new SDL_AudioStream();
    s->dev = devid == 0 ? 1 : devid;
    if (spec) s->spec = *spec;
    s->cb = callback; s->ud = userdata;
    return s;
}
SDL_AudioDeviceID SDL_GetAudioStreamDevice(SDL_AudioStream* s) { return s ? s->dev : 0; }
bool SDL_ResumeAudioDevice(SDL_AudioDeviceID d) { (void)d; return true; }
bool SDL_PauseAudioDevice(SDL_AudioDeviceID d) { (void)d; return true; }
void SDL_CloseAudioDevice(SDL_AudioDeviceID d) { (void)d; }
bool SDL_PutAudioStreamData(SDL_AudioStream* s, const void* buf, int len) { (void)s; (void)buf; (void)len; return true; }
bool SDL_SetAudioStreamGain(SDL_AudioStream* s, float g) { if (s) s->gain = g; return true; }
float SDL_GetAudioStreamGain(SDL_AudioStream* s) { return s ? s->gain : 1.0f; }
bool SDL_ClearAudioStream(SDL_AudioStream* s) { (void)s; return true; }
void SDL_DestroyAudioStream(SDL_AudioStream* s) { delete s; }
int SDL_GetAudioStreamQueued(SDL_AudioStream* s) { (void)s; return 0; }
bool SDL_MixAudio(Uint8* dst, const Uint8* src, SDL_AudioFormat format, Uint32 len, float volume)
{ (void)dst; (void)src; (void)format; (void)len; (void)volume; return true; }

// --- SDL3_mixer ---
struct MIX_Mixer { int dummy; };
struct MIX_Track { int dummy; };
struct MIX_Audio { int dummy; };
static MIX_Mixer g_mixer;
static MIX_Track g_tracks[64];
static int g_track_next = 0;
static MIX_Audio g_audio_dummy;

bool MIX_Init(void) { return true; }
void MIX_Quit(void) {}
MIX_Mixer* MIX_CreateMixerDevice(SDL_AudioDeviceID device, const SDL_AudioSpec* spec)
{ (void)device; (void)spec; return &g_mixer; }
MIX_Track* MIX_CreateTrack(MIX_Mixer* mixer) { (void)mixer; return &g_tracks[(g_track_next++) & 63]; }
MIX_Audio* MIX_LoadAudio(MIX_Mixer* mixer, const char* path, bool predecode)
{ (void)mixer; (void)path; (void)predecode; return &g_audio_dummy; }
MIX_Audio* MIX_LoadAudioWithProperties(SDL_PropertiesID props) { (void)props; return &g_audio_dummy; }
void MIX_DestroyAudio(MIX_Audio* audio) { (void)audio; }
bool MIX_PlayTrack(MIX_Track* track, SDL_PropertiesID options) { (void)track; (void)options; return true; }
bool MIX_StopTrack(MIX_Track* track, Sint64 fade_out_ms) { (void)track; (void)fade_out_ms; return true; }
bool MIX_PauseTrack(MIX_Track* track) { (void)track; return true; }
bool MIX_ResumeTrack(MIX_Track* track) { (void)track; return true; }
bool MIX_TrackPlaying(MIX_Track* track) { (void)track; return false; }
bool MIX_SetTrackGain(MIX_Track* track, float gain) { (void)track; (void)gain; return true; }
bool MIX_SetTrackAudio(MIX_Track* track, MIX_Audio* audio) { (void)track; (void)audio; return true; }
Sint64 MIX_GetTrackPlaybackPosition(MIX_Track* track) { (void)track; return 0; }
bool MIX_SetTrackPlaybackPosition(MIX_Track* track, Sint64 position) { (void)track; (void)position; return true; }
