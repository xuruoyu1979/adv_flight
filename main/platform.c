// Cardputer ADV platform drivers for adv_kys: ST7789 240x135 LCD, TCA8418
// keyboard (I2C), SD card over SDSPI mounted with VFS+FATFS at /sdcard.
#include "platform.h"

#include <driver/gpio.h>
#include <driver/i2c.h>
#include <driver/spi_master.h>
#include <driver/sdspi_host.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_log.h>
#include <esp_vfs_fat.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <sdmmc_cmd.h>
#include <string.h>

#define TAG "KYSPlatform"

#define LCD_H_RES 240
#define LCD_V_RES 135
#define PIN_LCD_MOSI 35
#define PIN_LCD_SCLK 36
#define PIN_LCD_CS   37
#define PIN_LCD_DC   34
#define PIN_LCD_RST  33
#define PIN_LCD_BL   38
#define PIN_SD_CS    12
#define PIN_SD_SCK   40
#define PIN_SD_MISO  39
#define PIN_SD_MOSI  14
#define PIN_SD_PWR   5

#define PIN_KB_SDA 8
#define PIN_KB_SCL 9
#define KB_ADDR    0x34
#define KB_I2C_PORT I2C_NUM_0
#define KB_I2C_HZ  400000

static esp_lcd_panel_handle_t panel;
static esp_lcd_panel_io_handle_t panel_io;
static SemaphoreHandle_t flush_done;
static bool flush_pending;

static bool flush_done_cb(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t* e,
                          void* ctx) {
    (void)io; (void)e; (void)ctx;
    BaseType_t hp = pdFALSE;
    if (flush_done) xSemaphoreGiveFromISR(flush_done, &hp);
    return hp == pdTRUE;
}

static void display_init(void) {
    gpio_set_direction(PIN_SD_CS, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_SD_CS, 1);

    spi_bus_config_t bus = {
        .mosi_io_num = PIN_LCD_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_LCD_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * LCD_V_RES * sizeof(uint16_t),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .dc_gpio_num = PIN_LCD_DC,
        .cs_gpio_num = PIN_LCD_CS,
        .pclk_hz = 80 * 1000 * 1000,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 8,
        .on_color_trans_done = flush_done_cb,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io_cfg, &panel_io));

    esp_lcd_panel_dev_config_t dev = {
        .reset_gpio_num = PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io, &dev, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, true, false));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, 40, 53));
    const uint8_t colmod = 0x55;
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(panel_io, 0x3A, &colmod, 1));
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(panel_io, 0x13, NULL, 0));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

    gpio_set_direction(PIN_LCD_BL, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_LCD_BL, 1);
    flush_done = xSemaphoreCreateBinary();
}

static bool kb_write(uint8_t reg, uint8_t val) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (KB_ADDR << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_write_byte(cmd, val, true);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(KB_I2C_PORT, cmd, pdMS_TO_TICKS(20));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK;
}

static bool kb_read(uint8_t reg, uint8_t* val) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (KB_ADDR << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (KB_ADDR << 1) | I2C_MASTER_READ, true);
    i2c_master_read_byte(cmd, val, I2C_MASTER_NACK);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(KB_I2C_PORT, cmd, pdMS_TO_TICKS(20));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK;
}

static void keyboard_init(void) {
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = PIN_KB_SDA,
        .scl_io_num = PIN_KB_SCL,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = KB_I2C_HZ,
    };
    ESP_ERROR_CHECK(i2c_param_config(KB_I2C_PORT, &conf));
    ESP_ERROR_CHECK(i2c_driver_install(KB_I2C_PORT, conf.mode, 0, 0, 0));
    // adv_kys: 确认 TCA8418 能应答（读 KEY_LCK_EC），读不到就重试，
    // 否则后续 kb_write 全部静默失败、键盘完全不响应。
    bool ok = false;
    for (int attempt = 0; attempt < 20 && !ok; attempt++) {
        uint8_t probe = 0;
        ok = kb_read(0x03, &probe);
        if (!ok) vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (!ok) { printf("[kys] TCA8418 not responding on I2C\n"); }
    kb_write(0x1D, 0xFF);
    kb_write(0x1E, 0xFF);
    kb_write(0x1F, 0x03);
    kb_write(0x29, 0x00);
    kb_write(0x2A, 0x00);
    kb_write(0x2B, 0x00);
    kb_write(0x01, 0x05);
    kb_write(0x02, 0x01);
    ESP_LOGI(TAG, "TCA8418 keyboard initialised (probe=%d)", (int)ok);
}

static bool keys[128];

void platform_keyboard_poll(void) {
    uint8_t count = 0;
    if (!kb_read(0x03, &count)) return;
    count &= 0x0F;
    for (int i = 0; i < count; i++) {
        uint8_t raw = 0;
        if (!kb_read(0x04, &raw)) break;
        if (raw == 0) break;
        bool pressed = (raw & 0x80) != 0;
        uint8_t id = raw & 0x7F;
        if (id < 128) keys[id] = pressed;
    }
}

bool platform_key_down(uint8_t key_id) {
    return key_id < 128 && keys[key_id];
}

void platform_init(void) {
    esp_log_level_set("*", ESP_LOG_WARN);
    esp_log_level_set("KYSPlatform", ESP_LOG_INFO);
    display_init();
    keyboard_init();
}

// --- temporary framebuffer dump (base64 over stdout) for remote inspection ---
int g_fb_dump_req = 0;
// palette index -> RGB565 (big-endian for the panel): 6x6x6 cube + 40 greys
static uint16_t g_pal565[256];
static bool g_pal565_ready = false;
static void build_pal565(void)
{
    static const uint8_t lvl[6] = { 0, 24, 60, 120, 180, 255 };   // match sdl3_compat.cpp kCubeLvl
    for (int i = 0; i < 256; i++)
    {
        uint32_t r, g, b;
        if (i >= 216) { r = g = b = (uint32_t)(i - 216) * 255 / 39; }
        else { r = lvl[i / 36]; g = lvl[(i / 6) % 6]; b = lvl[i % 6]; }
        uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
        g_pal565[i] = (uint16_t)((c >> 8) | (c << 8));   // panel wants big-endian
    }
    g_pal565_ready = true;
}
static void fb_dump_rgb565(const uint16_t* px, int w, int h)
{
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int n = w * h * 2;
    const uint8_t* p = (const uint8_t*)px;
    printf("FBDUMP %d %d %d\n", w, h, n);
    char out[4096 + 8];
    int o = 0;
    for (int i = 0; i < n; i += 3)
    {
        uint32_t v = (uint32_t)p[i] << 16;
        if (i + 1 < n) v |= (uint32_t)p[i + 1] << 8;
        if (i + 2 < n) v |= (uint32_t)p[i + 2];
        out[o++] = b64[(v >> 18) & 63];
        out[o++] = b64[(v >> 12) & 63];
        out[o++] = (i + 1 < n) ? b64[(v >> 6) & 63] : '=';
        out[o++] = (i + 2 < n) ? b64[v & 63] : '=';
        if (o >= 4096) { out[o] = 0; fputs(out, stdout); o = 0; vTaskDelay(1); }
    }
    if (o) { out[o] = 0; fputs(out, stdout); }
    puts("\nFBEND");
}

// Present a 240x135 palette-indexed framebuffer to the panel: expand each
// strip through the palette into a DMA buffer and send it.
#define PRESENT_STRIP_ROWS 8
static uint16_t g_strip_a[LCD_H_RES * PRESENT_STRIP_ROWS];
static uint16_t g_strip_b[LCD_H_RES * PRESENT_STRIP_ROWS];
void platform_present(uint8_t* pixels, int w, int h) {
    if (!g_pal565_ready) build_pal565();
    if (w > LCD_H_RES) w = LCD_H_RES;
    if (h > LCD_V_RES) h = LCD_V_RES;
    // double-buffered strips: strip N+1 is converted to RGB565 while strip N is
    // still in flight on the SPI DMA (cuts a frame present 17ms -> 8ms).
    int nstrips = (h + PRESENT_STRIP_ROWS - 1) / PRESENT_STRIP_ROWS;
    xSemaphoreTake(flush_done, 0);      // drop any stale completion
    int inflight = 0;
    for (int si = 0; si < nstrips; si++)
    {
        int y0 = si * PRESENT_STRIP_ROWS;
        int rows = h - y0; if (rows > PRESENT_STRIP_ROWS) rows = PRESENT_STRIP_ROWS;
        uint16_t* buf = (si & 1) ? g_strip_b : g_strip_a;
        uint16_t* dst = buf;
        for (int r = 0; r < rows; r++)
        {
            const uint8_t* src = pixels + (size_t)(y0 + r) * w;
            for (int x = 0; x < w; x++) *dst++ = g_pal565[*src++];
        }
        if (inflight >= 2) { xSemaphoreTake(flush_done, pdMS_TO_TICKS(100)); inflight--; }
        esp_lcd_panel_draw_bitmap(panel, 0, y0, w, y0 + rows, buf);
        inflight++;
    }
    while (inflight > 0) { xSemaphoreTake(flush_done, pdMS_TO_TICKS(100)); inflight--; }
    if (g_fb_dump_req)
    {
        g_fb_dump_req = 0;
        // dump the indexed framebuffer as RGB565 (little-endian) without a full-frame buffer
        printf("FBDUMP %d %d %d\n", w, h, w * h * 2);
        static uint16_t row[LCD_H_RES];
        for (int y = 0; y < h; y++)
        {
            for (int x = 0; x < w; x++)
            {
                uint16_t c = g_pal565[pixels[y * w + x]];
                row[x] = (uint16_t)((c >> 8) | (c << 8));   // little-endian for the host
            }
            // (row based dump)
            {
                static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
                static char out[4096 + 8];
                static int o = 0;
                static int bpos = 0;
                static uint8_t pending[3];
                const uint8_t* p = (const uint8_t*)row;
                for (int i = 0; i < w * 2; i++)
                {
                    pending[bpos++] = p[i];
                    if (bpos == 3)
                    {
                        uint32_t v = ((uint32_t)pending[0] << 16) | ((uint32_t)pending[1] << 8) | pending[2];
                        out[o++] = b64[(v >> 18) & 63]; out[o++] = b64[(v >> 12) & 63];
                        out[o++] = b64[(v >> 6) & 63]; out[o++] = b64[v & 63];
                        bpos = 0;
                        if (o >= 4096) { out[o] = 0; fputs(out, stdout); o = 0; vTaskDelay(1); }
                    }
                }
                if (y == h - 1)
                {
                    if (bpos == 1) { uint32_t v = (uint32_t)pending[0] << 16; out[o++] = b64[(v >> 18) & 63]; out[o++] = b64[(v >> 12) & 63]; out[o++] = '='; out[o++] = '='; }
                    else if (bpos == 2) { uint32_t v = ((uint32_t)pending[0] << 16) | ((uint32_t)pending[1] << 8); out[o++] = b64[(v >> 18) & 63]; out[o++] = b64[(v >> 12) & 63]; out[o++] = b64[(v >> 6) & 63]; out[o++] = '='; }
                    if (o) { out[o] = 0; fputs(out, stdout); o = 0; }
                }
            }
        }
        puts("\nFBEND");
    }
}

uint32_t platform_free_heap(void) {
    return (uint32_t)esp_get_free_heap_size();
}
uint32_t platform_largest_free(void) {
    return (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
}

// --- SD card (SDSPI + VFS FATFS at /sdcard) ---
static sdmmc_card_t* sd_card = NULL;

bool platform_sd_mount(void) {
    if (sd_card) return true;
    gpio_config_t io = { .pin_bit_mask = 1ULL << PIN_SD_PWR, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&io);

    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 4; attempt++) {
        // power-cycle the card before each attempt (a reset during a flash op can
        // leave it unresponsive until the supply is cycled)
        gpio_set_level(PIN_SD_PWR, 0);
        vTaskDelay(pdMS_TO_TICKS(60));
        gpio_set_level(PIN_SD_PWR, 1);
        vTaskDelay(pdMS_TO_TICKS(80));

        sdmmc_host_t host = SDSPI_HOST_DEFAULT();
        host.slot = SPI3_HOST;
        host.max_freq_khz = attempt < 2 ? 10000 : 4000;
        spi_bus_config_t bus = {
            .mosi_io_num = PIN_SD_MOSI,
            .miso_io_num = PIN_SD_MISO,
            .sclk_io_num = PIN_SD_SCK,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = 8192,
        };
        if (attempt == 0) {
            esp_err_t berr = spi_bus_initialize(host.slot, &bus, SPI_DMA_CH_AUTO);
            if (berr != ESP_OK && berr != ESP_ERR_INVALID_STATE) {
                ESP_LOGE(TAG, "spi bus: %s", esp_err_to_name(berr));
                return false;
            }
        }
        sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
        slot.gpio_cs = PIN_SD_CS;
        slot.host_id = host.slot;
        esp_vfs_fat_sdmmc_mount_config_t cfg = {
            .format_if_mount_failed = false,
            .max_files = 4,
            .allocation_unit_size = 16 * 1024,
        };
        sd_card = NULL;
        err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot, &cfg, &sd_card);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "SD mounted at /sdcard (attempt %d)", attempt);
            return true;
        }
        ESP_LOGW(TAG, "SD mount attempt %d failed: %s", attempt, esp_err_to_name(err));
        sd_card = NULL;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    ESP_LOGE(TAG, "SD mount failed: %s", esp_err_to_name(err));
    return false;
}

uint32_t kys_heap_free(void) { return (uint32_t)esp_get_free_heap_size(); }
uint64_t kys_ticks_us(void) { return (uint64_t)esp_timer_get_time(); }

uint32_t kys_heap_largest(void) { return (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT); }

void platform_heap_dump(void) {
    heap_caps_print_heap_info(MALLOC_CAP_8BIT);
}
