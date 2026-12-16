#include "platform.h"
#include "imu.h"

#include <driver/gpio.h>
#include <driver/i2c.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <string.h>
#include <esp_system.h>
#include <spi_flash_mmap.h>

#define TAG "WFPlatform"

#define LCD_H_RES 240
#define LCD_V_RES 135
#define PIN_LCD_MOSI 35
#define PIN_LCD_SCLK 36
#define PIN_LCD_CS   37
#define PIN_LCD_DC   34
#define PIN_LCD_RST  33
#define PIN_LCD_BL   38
#define PIN_SD_CS    12

#define PIN_KB_SDA 8
#define PIN_KB_SCL 9
#define KB_ADDR    0x34
#define KB_I2C_PORT I2C_NUM_0
#define KB_I2C_HZ  400000

static esp_lcd_panel_handle_t panel;
static esp_lcd_panel_io_handle_t panel_io;
static SemaphoreHandle_t flush_done;
static uint16_t* panel_buf;
static bool flush_pending;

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
    panel_buf = heap_caps_malloc(LCD_H_RES * LCD_V_RES * sizeof(uint16_t), MALLOC_CAP_DMA);
    if(!panel_buf) ESP_LOGE(TAG, "no panel buffer");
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
    kb_write(0x1D, 0xFF); // KP_GPIO1 rows R0-R7
    kb_write(0x1E, 0xFF); // KP_GPIO2 cols C0-C7
    kb_write(0x1F, 0x03); // KP_GPIO3 cols C8-C9
    kb_write(0x29, 0x00);
    kb_write(0x2A, 0x00);
    kb_write(0x2B, 0x00);
    kb_write(0x01, 0x05);
    kb_write(0x02, 0x01);
    ESP_LOGI(TAG, "TCA8418 keyboard initialised");
}

static bool keys[128];

// RGB565 big-endian conversion tables: R5+G6 combined (11 bits) and B5.
// Byte-swap is linear over bitwise OR, so swapped component tables can be ORed.
static uint16_t gr_lut[2048];
static uint16_t b_lut[32];

static void build_color_lut(void) {
    for (int g6 = 0; g6 < 64; g6++) {
        for (int r5 = 0; r5 < 32; r5++) {
            uint16_t v = (uint16_t)((r5 << 11) | (g6 << 5));
            gr_lut[(g6 << 5) | r5] = (uint16_t)((v >> 8) | (v << 8));
        }
    }
    for (int b5 = 0; b5 < 32; b5++) {
        uint16_t v = (uint16_t)b5;
        b_lut[b5] = (uint16_t)((v >> 8) | (v << 8));
    }
}

void platform_keyboard_poll(void) {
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

bool platform_key_down(uint8_t key_id) {
    return key_id < 128 && keys[key_id];
}

static bool imu_ok_flag;

void platform_init(void) {
    esp_log_level_set("*", ESP_LOG_WARN);
    esp_log_level_set("WFPlatform", ESP_LOG_INFO);
    esp_log_level_set("IMU", ESP_LOG_INFO);
    esp_log_level_set("Worldfight", ESP_LOG_INFO);
    build_color_lut();
    display_init();
    keyboard_init();
    imu_ok_flag = imu_init();
    if(imu_ok_flag) {
        for(int i = 0; i < 4; i++) {
            float x = 0, y = 0, z = 0;
            imu_read_accel(&x, &y, &z);
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
    ESP_LOGI(TAG, "IMU %s", imu_ok_flag ? "ready" : "not available");
}

bool platform_imu_ok(void) { return imu_ok_flag; }

bool platform_imu_read(float* ax, float* ay, float* az) {
    return imu_ok_flag && imu_read_accel(ax, ay, az);
}

static inline uint16_t pack_rgb565_swap(uint32_t c) {
    return (uint16_t)(gr_lut[((c >> 5) & 0x7E0u) | ((c >> 3) & 0x1Fu)] |
                      b_lut[(c >> 19) & 0x1Fu]);
}

void platform_present(const uint32_t* color, int w, int h) {
    if(!panel_buf) return;
    if(flush_pending) {
        xSemaphoreTake(flush_done, pdMS_TO_TICKS(100));
        flush_pending = false;
    }
    for(int sy = 0; sy < h; sy++) {
        const uint32_t* src = color + (size_t)sy * w;
        int y0 = sy * 2;
        uint64_t* d0 = (uint64_t*)&panel_buf[y0 * LCD_H_RES];
        uint64_t* d1 = (y0 + 1 < LCD_V_RES)
                           ? (uint64_t*)&panel_buf[(y0 + 1) * LCD_H_RES]
                           : NULL;
        for(int x = 0; x < w; x += 2) {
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

uint32_t platform_free_heap(void) {
    return (uint32_t)esp_get_free_heap_size();
}

// The three levels are stored in raw flash after the app image (0x1F0000..0x7F0000).
const uint8_t* platform_map_levels(void) {
    static const void* mapped = NULL;
    static spi_flash_mmap_handle_t handle = 0;
    if(mapped) return (const uint8_t*)mapped;
    if(spi_flash_mmap(0x1F0000, 0x610000, SPI_FLASH_MMAP_DATA, &mapped, &handle) != ESP_OK) {
        ESP_LOGE(TAG, "failed to map level data at 0x1F0000");
        return NULL;
    }
    return (const uint8_t*)mapped;
}
