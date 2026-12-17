// adv_kys entry point: Cardputer ADV port of kys-cpp.
#include "SDL3/SDL.h"
#include "platform.h"

#include <cstdio>
#include <cstring>
#include <string>

#ifdef ESP_PLATFORM
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

extern int kys_main(int argc, char** argv);

static const char* TAG = "adv_kys";

extern "C" void app_main(void)
{
    platform_init();
    if (!platform_sd_mount()) {
        ESP_LOGE(TAG, "SD mount failed");
    }
    printf("[kys] heap after SD mount: %u largest %u\n", (unsigned)platform_free_heap(), (unsigned)platform_largest_free());
    {
        extern void kys_pool_init(size_t);
        kys_pool_init(196 * 1024);
        size_t pt = 0, pl = 0; extern void kys_pool_info(size_t*, size_t*); kys_pool_info(&pt, &pl);
        printf("[kys] texture pool: %u bytes\n", (unsigned)pt);
    }
    // Give the game the directory where config/kysmod.ini lives.
    static char arg0[] = "kys";
    static char arg1[] = "/sdcard/kys/game/";
    char* argv[] = { arg0, arg1, nullptr };
    ESP_LOGI(TAG, "free heap before game: %u", (unsigned)platform_free_heap());
    int rc = kys_main(2, argv);
    ESP_LOGI(TAG, "kys_main returned %d", rc);
    while (1) vTaskDelay(1000 / portTICK_PERIOD_MS);
}
