#include "game.h"
#include "imu.h"

#include <driver/gpio.h>
#include <driver/i2c.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#define TAG "AdvFlight"

// ---- display (ST7789V2 240x135 on SPI2) — pins from board_m5stack_cardputer_adv.h
#define LCD_H_RES 240
#define LCD_V_RES 135
#define PIN_LCD_MOSI 35
#define PIN_LCD_SCLK 36
#define PIN_LCD_CS   37
#define PIN_LCD_DC   34
#define PIN_LCD_RST  33
#define PIN_LCD_BL   38
#define PIN_SD_CS    12

// ---- keyboard (TCA8418 on I2C port 0)
#define PIN_KB_SDA 8
#define PIN_KB_SCL 9
#define KB_ADDR    0x34
#define KB_I2C_PORT I2C_NUM_0
#define KB_I2C_HZ  400000

static esp_lcd_panel_handle_t panel;
static esp_lcd_panel_io_handle_t panel_io;
static SemaphoreHandle_t flush_done;

static bool flush_done_cb(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t* e,
                          void* ctx) {
    (void)io;
    (void)e;
    (void)ctx;
    BaseType_t hp = pdFALSE;
    xSemaphoreGiveFromISR(flush_done, &hp);
    return hp == pdTRUE;
}

static void display_init(void) {
    // Park the SD chip select so it does not answer on the shared SPI2 (not shared on ADV, safe).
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

// ---- keyboard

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
    kb_write(0x1D, 0xFF); // KP_GPIO1 rows
    kb_write(0x1E, 0xFF); // KP_GPIO2 cols
    kb_write(0x1F, 0x03); // KP_GPIO3 cols 8-9
    kb_write(0x29, 0x00);
    kb_write(0x2A, 0x00);
    kb_write(0x2B, 0x00);
    kb_write(0x01, 0x05); // CFG: key interrupt enable + overflow mask
    kb_write(0x02, 0x01); // clear stale interrupt
    ESP_LOGI(TAG, "TCA8418 keyboard initialised");
}

static bool key_down(uint8_t key_id);

// key ids from the Cardputer-ADV TCA8418 matrix
enum {
    K_ESC = 1, K_SHIFT = 7, K_W = 12, K_A = 13, K_E = 16, K_S = 17, K_R = 22, K_D = 23,
    K_LEFT = 54, K_UP = 57, K_DOWN = 58, K_RIGHT = 64, K_SPACE = 68,
};

static bool keys[128];

static void keyboard_poll(void) {
    uint8_t count = 0;
    if(!kb_read(0x03, &count)) return;
    count &= 0x0F;
    for(int i = 0; i < count; i++) {
        uint8_t raw = 0;
        if(!kb_read(0x04, &raw)) break;
        if(raw == 0) break;
        bool pressed = (raw & 0x80) != 0;
        uint8_t id = raw & 0x7F;
        if(id < 128) keys[id] = pressed;
    }
}

static bool key_down(uint8_t key_id) {
    return key_id < 128 && keys[key_id];
}

// ---- frame flush: 120x68 RGB888 -> 240x136 RGB565 (2x), panel shows rows 0..134
static uint16_t* panel_buf;
static bool flush_pending;

static inline uint16_t pack_rgb565_swap(uint32_t c) {
    uint32_t r = c & 0xFF, g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF;
    uint16_t v = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    return (uint16_t)((v << 8) | (v >> 8));
}

// Expand the 120x68 framebuffer into the full 240x135 panel buffer. The SPI
// transfer then runs asynchronously while the next frame is being rendered.
static void flush_frame(const Fb* fb) {
    if(flush_pending) {
        xSemaphoreTake(flush_done, pdMS_TO_TICKS(100));
        flush_pending = false;
    }
    for(int sy = 0; sy < fb->height; sy++) {
        const uint32_t* src = &fb->color[sy * fb->width];
        int y0 = sy * 2;
        uint64_t* d0 = (uint64_t*)&panel_buf[y0 * LCD_H_RES];
        uint64_t* d1 = (y0 + 1 < LCD_V_RES)
                           ? (uint64_t*)&panel_buf[(y0 + 1) * LCD_H_RES]
                           : NULL;
        for(int x = 0; x < fb->width; x += 2) {
            uint64_t v0 = pack_rgb565_swap(src[x]);
            uint64_t v1 = pack_rgb565_swap(src[x + 1]);
            uint64_t q = v0 | (v0 << 16) | (v1 << 32) | (v1 << 48);
            d0[x >> 1] = q;
            if(d1) d1[x >> 1] = q;
        }
    }
    xSemaphoreTake(flush_done, 0);
    esp_lcd_panel_draw_bitmap(panel, 0, 0, LCD_H_RES, LCD_V_RES, panel_buf);
    flush_pending = true;
}

void app_main(void) {
    esp_log_level_set("*", ESP_LOG_WARN);
    esp_log_level_set("AdvFlight", ESP_LOG_INFO);
    esp_log_level_set("IMU", ESP_LOG_INFO);
    esp_log_level_set("Game", ESP_LOG_INFO);
    esp_log_level_set("FB", ESP_LOG_INFO);
    display_init();
    keyboard_init();
    bool imu_ok = imu_init();
    ESP_LOGI(TAG, "IMU %s", imu_ok ? "ready" : "not available");
    // Gravity baseline: the way the device sits when the player holds it
    // naturally. All tilt control is relative to this, so a permanent pitch
    // (looking down at the screen) does not pin the climb axis.
    float ax0 = 0, ay0 = 0, az0 = 0;
    if(imu_ok) {
        int nsamp = 0;
        for(int i = 0; i < 16; i++) {
            float x = 0, y = 0, z = 0;
            if(imu_read_accel(&x, &y, &z)) {
                ax0 += x;
                ay0 += y;
                az0 += z;
                nsamp++;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if(nsamp) {
            ax0 /= nsamp;
            ay0 /= nsamp;
            az0 /= nsamp;
        }
        ESP_LOGI(TAG, "imu baseline %.3f %.3f %.3f g", ax0, ay0, az0);
    }
    panel_buf = heap_caps_malloc(LCD_H_RES * LCD_V_RES * sizeof(uint16_t), MALLOC_CAP_DMA);
    if(!panel_buf) {
        ESP_LOGE(TAG, "no panel buffer");
        return;
    }

    Game* game = game_create(FB_W, FB_H);
    ESP_LOGI(TAG, "game ready, free heap=%u", (unsigned)esp_get_free_heap_size());

    int64_t last = esp_timer_get_time();

    while(true) {
        keyboard_poll();
        float turn = 0, climb = 0;
        if(key_down(K_LEFT) || key_down(K_A)) turn -= 1;
        if(key_down(K_RIGHT) || key_down(K_D)) turn += 1;
        if(key_down(K_UP) || key_down(K_W)) climb += 1;
        if(key_down(K_DOWN) || key_down(K_S)) climb -= 1;
        // Tilt control: hold the Cardputer level (flat) for neutral. Tilt the
        // left/right side down to turn, the front/back to climb or dive.
        if(imu_ok && turn == 0 && climb == 0) {
            float ax, ay, az;
            if(imu_read_accel(&ax, &ay, &az)) {
                // roll (left/right) is inverted relative to the body axes
                float t = clampf(-(ax - ax0) * 2.2f, -1, 1);
                if(fabsf(t) > 0.10f) turn = t;
                // The device is held upright (gravity along Y at rest), so
                // pitching it forward/back moves gravity into Z.
                float c = clampf((az - az0) * 2.2f, -1, 1);
                if(fabsf(c) > 0.10f) climb = c;
            }
        }
        game_set_keys(game, turn, climb, key_down(K_SHIFT));

        static bool prevSpace, prevE, prevR;
        bool sp = key_down(K_SPACE), er = key_down(K_E), rr = key_down(K_R);
        if(sp && !prevSpace) game_next_view(game);
        if(er && !prevE) game_toggle_spread(game);
        if(rr && !prevR) game_roll(game);
        prevSpace = sp;
        prevE = er;
        prevR = rr;

        int64_t now = esp_timer_get_time();
        float dt = (float)(now - last) / 1e6f;
        last = now;
        if(dt > 0.05f) dt = 0.05f;
        game_update(game, dt);
        Fb* fb = game_render(game);
        flush_frame(fb);

        // Cap at ~60 fps; if a frame ran long, start the next one immediately.
        int64_t waited_for = esp_timer_get_time() - now;
        int64_t wait = 16667 - waited_for;
        if(wait > 1000) vTaskDelay(pdMS_TO_TICKS(wait / 1000));
    }
}
