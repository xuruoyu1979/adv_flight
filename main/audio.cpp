// Code-synthesised sound in the spirit of worldfight's src/sound.js:
// engine, wind, cannon and one-shot cues, generated on core 1 and played through
// the Cardputer ADV's ES8311 codec over I2S.
#include "audio.h"

#include <driver/i2c.h>
#include <driver/i2s_std.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define TAG "WFAudio"

#define I2C_PORT I2C_NUM_0
#define ES8311_ADDR 0x18

#define I2S_BCLK 41
#define I2S_WS 43
#define I2S_DOUT 42

#define SAMPLE_RATE 44100
#define BLOCK_FRAMES 64
#define DMA_DESCS 4
#define MAX_VOICES 40

static constexpr float MASTER = 0.35f;

enum Wave : uint8_t { W_SINE = 0, W_SQUARE = 1, W_SAW = 2, W_TRI = 3, W_NOISE = 4 };
enum NoiseKind : uint8_t { N_HIGHPASS = 0, N_LOWPASS = 1, N_BANDPASS = 2 };

enum Sound : uint8_t {
    SND_SHOT, SND_FOE_SHOT, SND_HIT, SND_HURT, SND_BLAST, SND_SPLASH, SND_LAUNCH,
    SND_INBOUND, SND_LOCK, SND_EVADE, SND_DOWN, SND_WAVE, SND_CLEAR, SND_WIN,
    SND_LOSE, SND_MORPH, SND_ROLL, SND_EMPTY, SND_RELOAD, SND_RESTART, SND_COUNT
};

struct Voice {
    bool active;
    uint8_t wave;
    uint8_t noiseKind;
    float phase;
    float inc;
    float incMul;
    float amp;
    float ampMul;
    int samples;
    int delay;
    float lp, bp;
    float f, fMul;
    float q;
};

static Voice voices[MAX_VOICES];
static int16_t sineTab[256];
static uint32_t noiseState = 0x12345u;

static volatile float g_boost = 0.0f;
static volatile float g_slow = 0.0f;
static volatile float g_threat = 99.0f;
static volatile bool g_plane = false;
static volatile bool g_muted = false;

// Event ring: main loop (core 0) pushes, audio task (core 1) pops.
static uint8_t evq[64];
static volatile uint32_t evHead = 0, evTail = 0;
static portMUX_TYPE evMux = portMUX_INITIALIZER_UNLOCKED;

static i2s_chan_handle_t txChan = nullptr;
static bool audioOk = false;

static inline float clampf_a(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static uint32_t es8311_write(uint8_t reg, uint8_t val) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (ES8311_ADDR << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_write_byte(cmd, val, true);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(I2C_PORT, cmd, pdMS_TO_TICKS(50));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK ? 0u : 1u;
}

static bool es8311_init(void) {
    // Known-good Cardputer ADV playback sequence (M5Unified): 0x01=0xB5 makes
    // the codec derive MCLK from BCLK because the board routes no MCLK pin.
    static const uint8_t seq[][2] = {
        {0x00, 0x1F}, {0x00, 0x80}, {0x01, 0xB5}, {0x02, 0x18}, {0x0D, 0x01},
        {0x12, 0x00}, {0x13, 0x10}, {0x32, 0xBF}, {0x37, 0x08},
    };
    uint32_t errs = es8311_write(seq[0][0], seq[0][1]);
    vTaskDelay(pdMS_TO_TICKS(20));
    for (size_t i = 1; i < sizeof(seq) / sizeof(seq[0]); i++) errs += es8311_write(seq[i][0], seq[i][1]);
    ESP_LOGI(TAG, "ES8311 init errors=%u", (unsigned)errs);
    return errs == 0;
}

static bool i2s_init(void) {
    i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chanCfg.dma_desc_num = DMA_DESCS;
    chanCfg.dma_frame_num = BLOCK_FRAMES;
    if (i2s_new_channel(&chanCfg, &txChan, nullptr) != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel failed");
        return false;
    }
    i2s_std_config_t stdCfg = {};
    stdCfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE);
    stdCfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    stdCfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    stdCfg.gpio_cfg.bclk = (gpio_num_t)I2S_BCLK;
    stdCfg.gpio_cfg.ws = (gpio_num_t)I2S_WS;
    stdCfg.gpio_cfg.dout = (gpio_num_t)I2S_DOUT;
    stdCfg.gpio_cfg.din = I2S_GPIO_UNUSED;
    stdCfg.gpio_cfg.invert_flags.mclk_inv = false;
    stdCfg.gpio_cfg.invert_flags.bclk_inv = false;
    stdCfg.gpio_cfg.invert_flags.ws_inv = false;
    if (i2s_channel_init_std_mode(txChan, &stdCfg) != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_init_std_mode failed");
        return false;
    }
    if (i2s_channel_enable(txChan) != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_enable failed");
        return false;
    }
    return true;
}

static Voice* allocVoice() {
    for (int i = 0; i < MAX_VOICES; i++)
        if (!voices[i].active) return &voices[i];
    return nullptr;
}

static void addTone(Wave wave, float from, float to, float seconds, float loud, float delay = 0.0f) {
    Voice* v = allocVoice();
    if (!v) return;
    if (from < 20.0f) from = 20.0f;
    if (to < 20.0f) to = 20.0f;
    int n = (int)(seconds * SAMPLE_RATE);
    if (n < 1) n = 1;
    memset(v, 0, sizeof(*v));
    v->active = true;
    v->wave = (uint8_t)wave;
    v->phase = 0.0f;
    v->inc = from / (float)SAMPLE_RATE;
    v->incMul = powf(to / from, 1.0f / (float)n);
    v->amp = loud;
    v->ampMul = powf(0.0001f / loud, 1.0f / (float)n);
    v->samples = n;
    v->delay = (int)(delay * SAMPLE_RATE);
}

static void addHiss(NoiseKind kind, float from, float to, float seconds, float loud, float delay = 0.0f) {
    Voice* v = allocVoice();
    if (!v) return;
    if (from < 30.0f) from = 30.0f;
    if (to < 30.0f) to = 30.0f;
    int n = (int)(seconds * SAMPLE_RATE);
    if (n < 1) n = 1;
    memset(v, 0, sizeof(*v));
    v->active = true;
    v->wave = W_NOISE;
    v->noiseKind = (uint8_t)kind;
    v->amp = loud;
    v->ampMul = powf(0.0001f / loud, 1.0f / (float)n);
    v->samples = n;
    v->delay = (int)(delay * SAMPLE_RATE);
    float f0 = 2.0f * sinf(PI_F * clampf_a(from, 30.0f, 5200.0f) / (float)SAMPLE_RATE);
    v->f = clampf_a(f0, 0.01f, 0.5f);
    v->fMul = powf(to / from, 1.0f / (float)n);
    v->q = 1.0f;
}

static void playSound(uint8_t snd) {
    switch (snd) {
        case SND_SHOT:
            addHiss(N_HIGHPASS, 2400, 900, 0.06f, 0.11f);
            addTone(W_SQUARE, 210, 70, 0.07f, 0.07f);
            break;
        case SND_FOE_SHOT:
            addTone(W_SAW, 520, 180, 0.08f, 0.035f);
            break;
        case SND_HIT:
            addTone(W_TRI, 1250, 420, 0.07f, 0.12f);
            break;
        case SND_HURT:
            addTone(W_SINE, 150, 42, 0.30f, 0.50f);
            addHiss(N_LOWPASS, 1800, 200, 0.25f, 0.30f);
            break;
        case SND_BLAST:
            addHiss(N_LOWPASS, 1500, 60, 0.90f, 0.55f);
            addTone(W_SINE, 110, 28, 0.60f, 0.55f);
            break;
        case SND_SPLASH:
            addHiss(N_BANDPASS, 900, 2600, 0.70f, 0.30f);
            addTone(W_SINE, 90, 34, 0.40f, 0.30f);
            break;
        case SND_LAUNCH:
            addHiss(N_BANDPASS, 500, 3200, 0.55f, 0.26f);
            addTone(W_SAW, 120, 300, 0.40f, 0.05f);
            break;
        case SND_INBOUND:
            addTone(W_SQUARE, 980, 980, 0.09f, 0.08f);
            addTone(W_SQUARE, 740, 740, 0.09f, 0.08f, 0.11f);
            break;
        case SND_LOCK:
            addTone(W_SQUARE, 1320, 1320, 0.06f, 0.07f);
            addTone(W_SQUARE, 1760, 1760, 0.10f, 0.07f, 0.08f);
            break;
        case SND_EVADE:
            addHiss(N_BANDPASS, 3200, 300, 0.70f, 0.30f);
            addTone(W_SINE, 420, 60, 0.90f, 0.30f);
            break;
        case SND_DOWN:
            addTone(W_TRI, 660, 990, 0.12f, 0.12f, 0.05f);
            break;
        case SND_WAVE:
            addTone(W_TRI, 392, 392, 0.14f, 0.12f);
            addTone(W_TRI, 523, 523, 0.22f, 0.12f, 0.15f);
            break;
        case SND_CLEAR: {
            static const float notes[3] = {523, 659, 784};
            for (int n = 0; n < 3; n++) addTone(W_TRI, notes[n], notes[n], 0.16f, 0.12f, n * 0.10f);
            break;
        }
        case SND_WIN: {
            static const float notes[5] = {523, 659, 784, 1047, 1319};
            for (int n = 0; n < 5; n++) addTone(W_TRI, notes[n], notes[n], 0.30f, 0.14f, n * 0.13f);
            break;
        }
        case SND_LOSE: {
            static const float from[4] = {392, 330, 262, 196};
            static const float to[4] = {370, 311, 247, 98};
            for (int n = 0; n < 4; n++) addTone(W_SAW, from[n], to[n], 0.34f, 0.09f, n * 0.22f);
            break;
        }
        case SND_MORPH:
            for (int n = 0; n < 6; n++) {
                float a = 220.0f * powf(2.0f, n / 3.0f);
                float b = 220.0f * powf(2.0f, (n + 1) / 3.0f);
                addTone(W_SQUARE, a, b, 0.12f, 0.05f, n * 0.09f);
            }
            addHiss(N_BANDPASS, 400, 4000, 0.80f, 0.12f);
            break;
        case SND_ROLL:
            addHiss(N_BANDPASS, 700, 2200, 0.35f, 0.12f);
            break;
        case SND_EMPTY:
            addTone(W_SQUARE, 160, 150, 0.05f, 0.06f);
            break;
        case SND_RELOAD:
            addTone(W_TRI, 880, 1100, 0.07f, 0.05f);
            break;
        case SND_RESTART:
            addTone(W_TRI, 330, 660, 0.25f, 0.10f);
            break;
        default:
            break;
    }
}

static void drainEvents() {
    for (;;) {
        uint8_t snd = 0;
        bool have = false;
        taskENTER_CRITICAL(&evMux);
        if (evHead != evTail) {
            snd = evq[evTail & 63u];
            evTail++;
            have = true;
        }
        taskEXIT_CRITICAL(&evMux);
        if (!have) break;
        playSound(snd);
    }
}

static inline float nextNoise() {
    noiseState = noiseState * 1664525u + 1013904223u;
    return (float)(int32_t)(noiseState & 0x00FFFFFFu) * (1.0f / 8388608.0f) - 1.0f;
}

static void renderBlock(int16_t* out) {
    float plane = g_plane ? 1.0f : 0.0f;
    float boost = g_boost;
    float slow = g_slow;
    float threat = g_threat;
    bool muted = g_muted;

    float pitch = (plane > 0.5f ? 62.0f : 48.0f) + boost * 46.0f - slow * 20.0f;
    float inc0 = pitch / (float)SAMPLE_RATE;
    float inc1 = pitch * 1.51f / (float)SAMPLE_RATE;
    float engGain = 0.045f + boost * 0.075f;
    float engAlpha = clampf_a(1.0f - expf(-2.0f * PI_F * (260.0f + boost * 1500.0f) / (float)SAMPLE_RATE), 0.005f, 0.98f);
    float windF = clampf_a(2.0f * sinf(PI_F * (500.0f + boost * 1700.0f) / (float)SAMPLE_RATE), 0.01f, 0.5f);
    float windGain = 0.03f + boost * 0.12f;
    float mufAlpha = clampf_a(1.0f - expf(-2.0f * PI_F * (18000.0f - slow * 17300.0f) / (float)SAMPLE_RATE), 0.005f, 0.98f);

    static float ph0 = 0.0f, ph1 = 0.0f, engLp = 0.0f;
    static float wLp = 0.0f, wBp = 0.0f, mufLp = 0.0f;

    // Missile alarm beeps while a missile is closing.
    static float alarmIn = 0.0f;
    if (threat < 90.0f) {
        alarmIn -= (float)BLOCK_FRAMES / (float)SAMPLE_RATE;
        if (alarmIn <= 0.0f) {
            alarmIn = clampf_a(threat * 0.22f, 0.07f, 0.45f);
            float f = threat < 0.6f ? 1568.0f : 1175.0f;
            addTone(W_SQUARE, f, f, 0.045f, 0.09f);
        }
    } else {
        alarmIn = 0.0f;
    }

    for (int i = 0; i < BLOCK_FRAMES; i++) {
        // Engine: two slightly detuned saws through a lowpass.
        float e0 = ph0 * 2.0f - 1.0f;
        float e1 = ph1 * 2.0f - 1.0f;
        ph0 += inc0; if (ph0 >= 1.0f) ph0 -= 1.0f;
        ph1 += inc1; if (ph1 >= 1.0f) ph1 -= 1.0f;
        float engIn = (e0 + e1) * 0.5f;
        engLp += engAlpha * (engIn - engLp);

        // Wind: noise through a bandpass.
        float x = nextNoise();
        wLp += windF * wBp;
        float wHp = x - wLp - 1.0f * wBp;
        wBp += windF * wHp;

        float mix = engLp * engGain + wBp * windGain;

        // One-shot voices.
        for (int v = 0; v < MAX_VOICES; v++) {
            Voice& vo = voices[v];
            if (!vo.active) continue;
            if (vo.delay > 0) { vo.delay--; continue; }
            float s = 0.0f;
            if (vo.wave == W_NOISE) {
                float in = nextNoise();
                vo.lp += vo.f * vo.bp;
                float hp = in - vo.lp - vo.q * vo.bp;
                vo.bp += vo.f * hp;
                s = vo.noiseKind == N_HIGHPASS ? hp : vo.noiseKind == N_LOWPASS ? vo.lp : vo.bp;
                vo.f *= vo.fMul;
                if (vo.f > 0.5f) vo.f = 0.5f;
            } else {
                float p = vo.phase;
                switch (vo.wave) {
                    case W_SINE: s = sineTab[(int)(p * 256.0f) & 255] * (1.0f / 32768.0f); break;
                    case W_SQUARE: s = p < 0.5f ? 1.0f : -1.0f; break;
                    case W_SAW: s = p * 2.0f - 1.0f; break;
                    default: s = p < 0.5f ? (p * 4.0f - 1.0f) : (3.0f - p * 4.0f); break;
                }
                vo.phase += vo.inc;
                if (vo.phase >= 1.0f) vo.phase -= 1.0f;
                vo.inc *= vo.incMul;
            }
            mix += s * vo.amp;
            vo.amp *= vo.ampMul;
            if (--vo.samples <= 0) vo.active = false;
        }

        mufLp += mufAlpha * (mix - mufLp);
        float y = muted ? 0.0f : mufLp * MASTER;
        y = clampf_a(y, -1.0f, 1.0f);
        int16_t q = (int16_t)(y * 32767.0f);
        out[i * 2] = q;
        out[i * 2 + 1] = q;
    }
    // Copy the static filter phases back is unnecessary; they are static locals.
}

static void audio_task(void*) {
    static int16_t block[BLOCK_FRAMES * 2];
    for (;;) {
        drainEvents();
        renderBlock(block);
        if (txChan) {
            size_t written = 0;
            i2s_channel_write(txChan, block, sizeof(block), &written, portMAX_DELAY);
        } else {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
}

void audio_init(void) {
    esp_log_level_set(TAG, ESP_LOG_INFO);
    for (int i = 0; i < 256; i++)
        sineTab[i] = (int16_t)(sinf(2.0f * PI_F * (float)i / 256.0f) * 32767.0f);
    for (int i = 0; i < MAX_VOICES; i++) voices[i].active = false;
    esp_err_t i2sErr = ESP_OK;
    if (!i2s_init()) i2sErr = ESP_FAIL;
    bool codecOk = es8311_init();
    audioOk = i2sErr == ESP_OK;
    xTaskCreatePinnedToCore(audio_task, "wf_audio", 4096, nullptr, 5, nullptr, 1);
    ESP_LOGI(TAG, "audio %s (i2s=%s codec=%s)", audioOk ? "ready" : "unavailable",
             i2sErr == ESP_OK ? "ok" : "fail", codecOk ? "ok" : "fail");
}

void audio_toggle_mute(void) { g_muted = !g_muted; }

void audio_feed(const Heard& heard, float boost, float slow, bool plane, float threat) {
    static int seen[SND_COUNT] = {};
    int now[SND_COUNT] = {
        heard.shot, heard.foeShot, heard.hit, heard.hurt, heard.blast, heard.splash,
        heard.launch, heard.inbound, heard.lock, heard.evade, heard.down, heard.wave,
        heard.clear, heard.win, heard.lose, heard.morph, heard.roll, heard.empty,
        heard.reload, heard.restart,
    };
    for (int i = 0; i < SND_COUNT; i++) {
        int fresh = now[i] - seen[i];
        seen[i] = now[i];
        if (fresh <= 0) continue;
        if (fresh > 4) fresh = 4;
        for (int k = 0; k < fresh; k++) {
            taskENTER_CRITICAL(&evMux);
            uint32_t next = evHead + 1u;
            if (next - evTail < 64u) {
                evq[evHead & 63u] = (uint8_t)i;
                evHead = next;
            }
            taskEXIT_CRITICAL(&evMux);
        }
    }
    g_boost = boost;
    g_slow = slow;
    g_plane = plane;
    g_threat = threat;
}
