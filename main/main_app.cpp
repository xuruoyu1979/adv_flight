#include "platform.h"
#include "audio.h"
#include "wf/game.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static constexpr int FB_W = 120;
static constexpr int FB_H = 68;

#define TAG "Worldfight"

static float tiltShape(float v) {
    const float dead = 0.10f;
    const float full = 0.55f;
    float av = fabsf(v);
    if(av <= dead) return 0.0f;
    float t = (av - dead) / (full - dead);
    if(t > 1.0f) t = 1.0f;
    return v < 0.0f ? -t : t;
}

extern "C" void app_main(void) {
    platform_init();
    wfReserveMip();
    Game* game = new Game();
    game->setAssist(false);
    game->init(0, 0, FB_W, FB_H);
    audio_init();
    ESP_LOGI(TAG, "ready");

    // Gravity baseline in the natural held pose.
    float ax0 = 0, ay0 = 0, az0 = 0;
    if(platform_imu_ok()) {
        int n = 0;
        for(int i = 0; i < 16; i++) {
            float x = 0, y = 0, z = 0;
            if(platform_imu_read(&x, &y, &z)) { ax0 += x; ay0 += y; az0 += z; n++; }
            vTaskDelay(pdMS_TO_TICKS(8));
        }
        if(n) { ax0 /= n; ay0 /= n; az0 /= n; }
    }
    float filtAx = ax0, filtAz = az0;

    bool prevE = false, prevR = false, prevQ = false;
    bool prevSpace = false, prevEnter = false, prevDel = false, prevM = false;
    bool prevDownArrow = false, prevUpArrow = false, prevF = false;
    int64_t last = esp_timer_get_time();

    while(true) {
        int64_t now = esp_timer_get_time();
        platform_keyboard_poll();

        float turn = 0, climb = 0;
        if(platform_key_down(K_LEFT) || platform_key_down(K_A)) turn -= 1.0f;
        if(platform_key_down(K_RIGHT) || platform_key_down(K_D)) turn += 1.0f;
        if(platform_key_down(K_UP) || platform_key_down(K_W)) climb += 1.0f;
        if(platform_key_down(K_DOWN) || platform_key_down(K_S)) climb -= 1.0f;
        if(turn == 0.0f && climb == 0.0f && platform_imu_ok()) {
            float ax = 0, ay = 0, az = 0;
            if(platform_imu_read(&ax, &ay, &az)) {
                filtAx += (ax - filtAx) * 0.35f;
                filtAz += (az - filtAz) * 0.35f;
                turn = tiltShape(-(filtAx - ax0));
                climb = tiltShape(filtAz - az0);
            }
        }
        game->setKeys(turn, climb, platform_key_down(K_SHIFT));

        bool f = platform_key_down(K_F);
        bool restartNow = game->canRestartNow();
        if(f && !prevF && restartNow) game->restart();
        game->setTrigger(f);
        bool e = platform_key_down(K_E);
        if(e && !prevE) game->missile();
        bool r = platform_key_down(K_R), q = platform_key_down(K_Q);
        if((r && !prevR) || (q && !prevQ)) game->roll();
        bool sp = platform_key_down(K_SPACE);
        if(sp && !prevSpace) {
            if(game->canRestartNow()) game->restart();
            else game->nextView();
        }
        bool en = platform_key_down(K_ENTER);
        bool downArrow = platform_key_down(K_DOWN);
        if(en && !prevEnter) {
            if(game->canRestartNow()) game->restart();
            else game->descend();
        }
        if(downArrow && game->canDescendNow()) game->descend();
        bool upArrow = platform_key_down(K_UP);
        bool del = platform_key_down(K_DEL);
        bool overInCity = game->cityLevel() && game->fight.outcome != Outcome::Playing;
        if((del && !prevDel) || (upArrow && !prevUpArrow && overInCity)) game->ascend();
        bool m = platform_key_down(K_M);
        if(m && !prevM) audio_toggle_mute();
        prevE = e; prevR = r; prevQ = q; prevSpace = sp; prevEnter = en; prevDel = del; prevM = m;
        prevDownArrow = downArrow; prevUpArrow = upArrow; prevF = f;

        float dt = (float)(now - last) / 1e6f;
        last = now;
        if(dt < 0.0f) dt = 0.0f;
        if(dt > 0.1f) dt = 0.1f;
        while(dt > 0.00001f) {
            float step = dt > (1.0f / 60.0f) ? (1.0f / 60.0f) : dt;
            game->update(step);
            dt -= step;
        }

        audio_feed(game->heard, game->boost, game->slow, game->form >= 0.5f, game->fight.threatIn);
        game->render();
        platform_present(game->fb.color.data(), game->fb.width, game->fb.height);

        int64_t wait = 16667 - (esp_timer_get_time() - now);
        if(wait > 1000) vTaskDelay(pdMS_TO_TICKS(wait / 1000));
    }
}
