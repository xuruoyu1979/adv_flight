// adv_kys: real audio output for Cardputer ADV (ES8311 codec + I2S) with a
// minimal SDL3_mixer implementation: a software mixer task renders 256-frame
// mono PCM16 blocks at 22050 Hz; every MIX_Audio is a WAV file streamed from
// SD (only the header is kept in RAM, no PSRAM on this target).
#include "SDL3/SDL.h"
#include "SDL3_mixer/SDL_mixer.h"

#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <vector>

#include <driver/gpio.h>
#include <driver/i2c.h>
#include <driver/i2s_std.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#define TAG "KYS_AUDIO"

// --- Cardputer ADV audio hardware (same pins / codec init as sdlpal-embedded) ---
#define ES8311_ADDR     0x18
#define ES8311_I2C_PORT I2C_NUM_0          // shared with the TCA8418 keyboard
#define PIN_I2S_BCLK    41
#define PIN_I2S_WS      43
#define PIN_I2S_DOUT    42

#define SAMPLE_RATE   22050
#define BLOCK_FRAMES  256
#define DMA_DESCS     3

static i2s_chan_handle_t s_i2s_tx = nullptr;
static bool s_audio_ok = false;
static SemaphoreHandle_t s_lock = nullptr;
static TaskHandle_t s_task = nullptr;

static inline int16_t clamp16(int32_t v)
{
    return (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
}

static bool es8311_write(uint8_t reg, uint8_t val)
{
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (ES8311_ADDR << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_write_byte(cmd, val, true);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(ES8311_I2C_PORT, cmd, pdMS_TO_TICKS(50));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK;
}

static void es8311_init(void)
{
    // Cardputer ADV speaker sequence (M5Unified / sdlpal): 0x01=0xB5 makes
    // ES8311 derive MCLK from BCLK (no MCLK pin routed on the board).
    // The DAC stays muted (0x32=0x00) until I2S has enabled BCLK/LRCK.
    static const uint8_t seq[][2] = {
        {0x00, 0x80}, {0x01, 0xB5}, {0x02, 0x18}, {0x0D, 0x01},
        {0x12, 0x00}, {0x13, 0x10}, {0x32, 0x00}, {0x37, 0x08},
    };
    int errs = 0;
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++)
        if (!es8311_write(seq[i][0], seq[i][1])) errs++;
    printf("[KYS_AUDIO] ES8311 init errors=%d\n", errs);
}

static bool i2s_init(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = DMA_DESCS;
    chan_cfg.dma_frame_num = BLOCK_FRAMES;
    chan_cfg.auto_clear = true;
    if (i2s_new_channel(&chan_cfg, &s_i2s_tx, nullptr) != ESP_OK) {
        printf("[KYS_AUDIO] i2s_new_channel failed\n");
        return false;
    }
    i2s_std_config_t std_cfg = {};
    std_cfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE);
    std_cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
    std_cfg.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_16BIT;
    std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
    std_cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    std_cfg.gpio_cfg.bclk = (gpio_num_t)PIN_I2S_BCLK;
    std_cfg.gpio_cfg.ws = (gpio_num_t)PIN_I2S_WS;
    std_cfg.gpio_cfg.dout = (gpio_num_t)PIN_I2S_DOUT;
    std_cfg.gpio_cfg.din = I2S_GPIO_UNUSED;
    if (i2s_channel_init_std_mode(s_i2s_tx, &std_cfg) != ESP_OK ||
        i2s_channel_enable(s_i2s_tx) != ESP_OK) {
        printf("[KYS_AUDIO] i2s init failed\n");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// MixAudio: WAV file metadata (data streamed from SD at play time)
// ---------------------------------------------------------------------------
struct MixAudio
{
    char path[40];             // SD path (inline, no separate allocation)
    uint32_t data_off = 0;     // byte offset of PCM data
    uint32_t data_bytes = 0;
    uint16_t src_bits = 16;    // 8 or 16
    uint16_t src_ch = 1;       // 1 or 2
    uint32_t src_rate = SAMPLE_RATE;
    uint32_t src_frames = 0;
    uint32_t duration_frames = 0;  // frames at SAMPLE_RATE
};

static void mix_audio_free(MixAudio* a)
{
    delete a;
}

// Parse WAV header; returns data offset/format/size.
static bool wav_parse(FILE* f, uint16_t* bits, uint16_t* channels, uint32_t* rate,
                      uint32_t* data_off, uint32_t* data_bytes)
{
    uint8_t hdr[12];
    std::fseek(f, 0, SEEK_SET);
    if (std::fread(hdr, 1, 12, f) != 12) return false;
    if (std::memcmp(hdr, "RIFF", 4) != 0 || std::memcmp(hdr + 8, "WAVE", 4) != 0) return false;
    uint16_t tag = 0, ch = 0, b = 0; uint32_t sr = 0;
    uint32_t found_off = 0, found_len = 0;
    bool have_fmt = false, have_data = false;
    for (;;) {
        uint8_t ck[8];
        if (std::fread(ck, 1, 8, f) != 8) break;
        uint32_t len = ck[4] | (ck[5] << 8) | (ck[6] << 16) | ((uint32_t)ck[7] << 24);
        if (std::memcmp(ck, "fmt ", 4) == 0) {
            uint8_t fm[16];
            if (len < 16 || std::fread(fm, 1, 16, f) != 16) return false;
            tag = fm[0] | (fm[1] << 8);
            ch = fm[2] | (fm[3] << 8);
            sr = fm[4] | (fm[5] << 8) | (fm[6] << 16) | ((uint32_t)fm[7] << 24);
            b = fm[14] | (fm[15] << 8);
            if (len > 16) std::fseek(f, (long)(len - 16), SEEK_CUR);
            have_fmt = true;
        } else if (std::memcmp(ck, "data", 4) == 0) {
            found_off = (uint32_t)std::ftell(f);
            found_len = len;
            have_data = true;
            break;
        } else {
            std::fseek(f, (long)len + (len & 1), SEEK_CUR);
        }
    }
    if (!have_fmt || !have_data || tag != 1 || ch < 1 || ch > 2) return false;
    if (b != 8 && b != 16) return false;
    *bits = b; *channels = ch; *rate = sr ? sr : SAMPLE_RATE;
    *data_off = found_off; *data_bytes = found_len;
    return true;
}

// --- Mixer state ---
#define MAX_TRACKS 40
#define READ_BLOCK 256

struct MixTrack
{
    MixAudio* audio = nullptr;
    float gain = 1.0f;
    bool playing = false;
    bool paused = false;
    bool loop = false;
    int loops = 1;             // -1 infinite, 1 once
    uint32_t loops_done = 0;
    double pos = 0.0;          // playback position in OUTPUT frames (SAMPLE_RATE)
    uint32_t fade_in_ms = 0;
    uint64_t fade_start_out = 0;
    uint32_t stop_fade_ms = 0;
    uint64_t stop_fade_start_out = 0;
    bool stop_fading = false;
    // stream reader (file handle owned by the audio task; the read buffer
    // itself is a single shared static block because the mixer is serial)
    FILE* f = nullptr;
    MixAudio* f_audio = nullptr;
};

// Shared 256-frame read cache for the streaming track currently being mixed.
static int16_t s_f_buf[READ_BLOCK + 1];
static uint32_t s_f_buf_frames = 0;
static uint32_t s_f_buf_start = 0;
static uint8_t s_raw_buf[READ_BLOCK * 4];

static MixTrack* s_music_track = nullptr;
static std::vector<MixTrack*> s_tracks;
static uint64_t s_out_frames = 0;

static void track_close_stream(MixTrack* t)
{
    if (t->f) { std::fclose(t->f); t->f = nullptr; }
    t->f_audio = nullptr;
}

// Decode one source frame to mono int16.
static inline int16_t decode_frame(const uint8_t* p, const MixAudio* a)
{
    if (a->src_bits == 16) {
        if (a->src_ch == 2) {
            int32_t l = (int16_t)(p[0] | (p[1] << 8));
            int32_t r = (int16_t)(p[2] | (p[3] << 8));
            return clamp16((l + r) >> 1);
        }
        return (int16_t)(p[0] | (p[1] << 8));
    }
    if (a->src_ch == 2) {
        int32_t l = ((int)p[0] - 128) << 8, r = ((int)p[1] - 128) << 8;
        return clamp16((l + r) >> 1);
    }
    return (int16_t)(((int)p[0] - 128) << 8);
}

// Read up to READ_BLOCK source frames starting at source frame index `start`
// into s_f_buf. Returns frames read.
static uint32_t stream_fill(MixTrack* t, uint32_t start)
{
    MixAudio* a = t->audio;
    if (!a) return 0;
    if (t->f == nullptr || t->f_audio != a) {
        track_close_stream(t);
        t->f = std::fopen(a->path, "rb");
        if (!t->f) return 0;
        t->f_audio = a;
    }
    if (start >= a->src_frames) return 0;
    uint32_t src_frame_bytes = (uint32_t)a->src_ch * (a->src_bits / 8);
    uint32_t n = a->src_frames - start;
    if (n > READ_BLOCK) n = READ_BLOCK;
    std::fseek(t->f, (long)(a->data_off + start * src_frame_bytes), SEEK_SET);
    size_t got = std::fread(s_raw_buf, 1, (size_t)n * src_frame_bytes, t->f);
    uint32_t got_frames = (uint32_t)(got / src_frame_bytes);
    for (uint32_t i = 0; i < got_frames; i++)
        s_f_buf[i] = decode_frame(s_raw_buf + i * src_frame_bytes, a);
    s_f_buf_frames = got_frames;
    s_f_buf_start = start;
    return got_frames;
}

// Fetch mono sample at source frame index `idx` (from cache, reading SD when needed).
static int16_t stream_sample(MixTrack* t, uint32_t idx)
{
    if (idx < s_f_buf_start || idx >= s_f_buf_start + s_f_buf_frames) {
        if (stream_fill(t, idx) == 0) return 0;
    }
    if (idx < s_f_buf_start || idx >= s_f_buf_start + s_f_buf_frames) return 0;
    return s_f_buf[idx - s_f_buf_start];
}

// Mix one output block (BLOCK_FRAMES mono samples).
static void mix_block(int16_t* out, uint32_t n)
{
    static int32_t acc[BLOCK_FRAMES];      // audio task only
    for (uint32_t i = 0; i < n; i++) acc[i] = 0;

    static MixTrack* list[MAX_TRACKS];     // audio task only
    int nlist = 0;
    if (s_music_track) list[nlist++] = s_music_track;
    for (auto* t : s_tracks) if (nlist < MAX_TRACKS) list[nlist++] = t;

    for (int k = 0; k < nlist; k++) {
        MixTrack* t = list[k];
        if (!t->playing || t->paused || !t->audio) continue;
        MixAudio* a = t->audio;
        s_f_buf_frames = 0; s_f_buf_start = 0;   // fresh shared read cache per track
        float g = t->gain;
        float rate_ratio = (float)a->src_rate / (float)SAMPLE_RATE;
        uint32_t dur = a->duration_frames;
        uint32_t src_frames = a->src_frames;
        bool loop = t->loop || t->loops < 0;
        float pos = (float)t->pos;
        // fade ramps (computed once per block)
        float fi_val = 1.0f, fi_step = 0.0f;
        if (t->fade_in_ms > 0) {
            uint64_t total = (uint64_t)t->fade_in_ms * SAMPLE_RATE / 1000;
            uint64_t done = s_out_frames - t->fade_start_out;
            if (done < total) { fi_val = (float)done / (float)total; fi_step = 1.0f / (float)total; }
        }
        float so_val = 1.0f, so_step = 0.0f;
        if (t->stop_fading && t->stop_fade_ms > 0) {
            uint64_t total = (uint64_t)t->stop_fade_ms * SAMPLE_RATE / 1000;
            uint64_t done = s_out_frames - t->stop_fade_start_out;
            if (done >= total) { t->playing = false; t->stop_fading = false; break; }
            so_val = 1.0f - (float)done / (float)total; so_step = 1.0f / (float)total;
        }
        for (uint32_t i = 0; i < n; i++) {
            if ((uint32_t)pos >= dur) {
                if (loop) { pos = 0.0f; t->loops_done++; }
                else { t->playing = false; break; }
            }
            float sp = pos * rate_ratio;
            uint32_t i0 = (uint32_t)sp;
            float fr = sp - (float)i0;
            if (i0 >= src_frames) {
                if (loop) { pos = 0.0f; i0 = 0; fr = 0.0f; }
                else { t->playing = false; break; }
            }
            int16_t s0 = stream_sample(t, i0);
            int16_t s1 = (i0 + 1 < src_frames) ? stream_sample(t, i0 + 1) : s0;
            float smp = (float)s0 + ((float)s1 - (float)s0) * fr;
            float gg = g;
            if (fi_step > 0.0f) { gg *= fi_val; fi_val += fi_step; if (fi_val >= 1.0f) fi_step = 0.0f; }
            if (so_step > 0.0f) { gg *= so_val; so_val -= so_step; if (so_val <= 0.0f) { t->playing = false; t->stop_fading = false; break; } }
            acc[i] += (int32_t)(smp * gg);
            pos += 1.0f;
        }
        t->pos = (double)pos;
        if (!t->playing) track_close_stream(t);
    }
    for (uint32_t i = 0; i < n; i++) out[i] = clamp16(acc[i]);
    s_out_frames += n;
}

static void audio_task(void* arg)
{
    (void)arg;
    static int16_t block[BLOCK_FRAMES];
    while (1) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        mix_block(block, BLOCK_FRAMES);
        xSemaphoreGive(s_lock);
        size_t written = 0;
        i2s_channel_write(s_i2s_tx, block, sizeof(block), &written, portMAX_DELAY);
    }
}

static void audio_start_once(void)
{
    if (s_audio_ok || s_task) return;
    s_lock = xSemaphoreCreateMutex();
    es8311_init();
    if (!i2s_init()) return;
    // unmute only after I2S clocks (BCLK/LRCK) are running
    es8311_write(0x32, 0xBF);
    s_audio_ok = true;
    xTaskCreatePinnedToCore(audio_task, "kys_audio", 3072, nullptr, 2, &s_task, 1);   // core 1: keep core 0 for the game loop
    printf("[KYS_AUDIO] audio started: %d Hz mono I2S1 bclk=%d ws=%d dout=%d\n",
           SAMPLE_RATE, PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT);
}

// ---------------------------------------------------------------------------
// SDL audio stream compat (keep simple no-op stubs)
// ---------------------------------------------------------------------------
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

// ---------------------------------------------------------------------------
// SDL3_mixer API
// ---------------------------------------------------------------------------
bool MIX_Init(void) { audio_start_once(); return true; }
void MIX_Quit(void) {}

MIX_Mixer* MIX_CreateMixerDevice(SDL_AudioDeviceID device, const SDL_AudioSpec* spec)
{
    (void)device; (void)spec;
    audio_start_once();
    static int dummy = 0;
    return (MIX_Mixer*)&dummy;
}

MIX_Track* MIX_CreateTrack(MIX_Mixer* mixer)
{
    (void)mixer;
    auto* t = new MixTrack();
    if (!s_music_track) s_music_track = t;
    else s_tracks.push_back(t);
    return (MIX_Track*)t;
}

MIX_Audio* MIX_LoadAudio(MIX_Mixer* mixer, const char* path, bool predecode)
{
    (void)mixer; (void)predecode;
    if (!path || !*path) return nullptr;
    size_t n = std::strlen(path);
    if (n >= 4 && std::strcmp(path + n - 4, ".mid") == 0) return nullptr;   // MIDI not decoded on device
    if (n >= sizeof(((MixAudio*)0)->path)) return nullptr;
    FILE* f = std::fopen(path, "rb");
    if (!f) return nullptr;
    MixAudio* a = new MixAudio();
    if (!wav_parse(f, &a->src_bits, &a->src_ch, &a->src_rate, &a->data_off, &a->data_bytes)) {
        std::fclose(f); delete a; return nullptr;
    }
    std::fclose(f);
    std::memcpy(a->path, path, n + 1);
    uint32_t fb = (uint32_t)a->src_ch * (a->src_bits / 8);
    a->src_frames = fb ? a->data_bytes / fb : 0;
    a->duration_frames = (uint32_t)((uint64_t)a->src_frames * SAMPLE_RATE / (a->src_rate ? a->src_rate : SAMPLE_RATE));
    return (MIX_Audio*)a;
}

MIX_Audio* MIX_LoadAudioWithProperties(SDL_PropertiesID props)
{
    // KYS uses this only for .mid (fluidsynth) which is not available on device.
    (void)props;
    return nullptr;
}

void MIX_DestroyAudio(MIX_Audio* audio) { mix_audio_free((MixAudio*)audio); }

bool MIX_PlayTrack(MIX_Track* track, SDL_PropertiesID options)
{
    MixTrack* t = (MixTrack*)track;
    if (!t) return false;
    int loops = 1;
    int64_t fade = 0;
    if (options) {
        loops = (int)SDL_GetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, 1);
        fade = SDL_GetNumberProperty(options, MIX_PROP_PLAY_FADE_IN_MILLISECONDS_NUMBER, 0);
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    t->playing = true; t->paused = false;
    t->loop = (loops < 0) || (loops > 1);
    t->loops = loops;
    t->loops_done = 0;
    t->pos = 0.0;
    t->stop_fading = false;
    t->fade_in_ms = (uint32_t)(fade > 0 ? fade : 0);
    t->fade_start_out = s_out_frames;
    track_close_stream(t);
    xSemaphoreGive(s_lock);
    return true;
}

bool MIX_StopTrack(MIX_Track* track, Sint64 fade_out_ms)
{
    MixTrack* t = (MixTrack*)track;
    if (!t) return true;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (fade_out_ms > 0) {
        t->stop_fading = true;
        t->stop_fade_ms = (uint32_t)fade_out_ms;
        t->stop_fade_start_out = s_out_frames;
    } else {
        t->playing = false;
        t->stop_fading = false;
        track_close_stream(t);
    }
    xSemaphoreGive(s_lock);
    return true;
}

bool MIX_PauseTrack(MIX_Track* track)
{
    MixTrack* t = (MixTrack*)track;
    if (t) t->paused = true;
    return true;
}
bool MIX_ResumeTrack(MIX_Track* track)
{
    MixTrack* t = (MixTrack*)track;
    if (t) t->paused = false;
    return true;
}
bool MIX_TrackPlaying(MIX_Track* track)
{
    MixTrack* t = (MixTrack*)track;
    return t ? (t->playing && !t->paused) : false;
}
bool MIX_SetTrackGain(MIX_Track* track, float gain)
{
    MixTrack* t = (MixTrack*)track;
    if (t) t->gain = gain < 0.0f ? 0.0f : gain;
    return true;
}
bool MIX_SetTrackAudio(MIX_Track* track, MIX_Audio* audio)
{
    MixTrack* t = (MixTrack*)track;
    if (!t) return false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    t->audio = (MixAudio*)audio;
    t->pos = 0.0;
    track_close_stream(t);
    xSemaphoreGive(s_lock);
    return true;
}
Sint64 MIX_GetTrackPlaybackPosition(MIX_Track* track)
{
    MixTrack* t = (MixTrack*)track;
    return t ? (Sint64)t->pos : 0;
}
bool MIX_SetTrackPlaybackPosition(MIX_Track* track, Sint64 position)
{
    MixTrack* t = (MixTrack*)track;
    if (!t) return false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    t->pos = (double)position;
    track_close_stream(t);
    xSemaphoreGive(s_lock);
    return true;
}
