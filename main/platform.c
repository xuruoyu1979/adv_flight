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
uint32_t platform_largest_free(void) {
    return (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
}

// The three levels live on the SD card at /firmware/wflevels.bin.
// The FAT32 mount needs heap we can't spare, so we talk to the card in raw
// blocks through SDSPI and walk the FAT32 directory ourselves (no malloc).
#include <strings.h>
#include <driver/sdspi_host.h>
#include <sdmmc_cmd.h>

#define PIN_SD_SCK  40
#define PIN_SD_MISO 39
#define PIN_SD_MOSI 14
#define PIN_SD_PWR  5

static sdmmc_card_t* wf_card = NULL;
static uint32_t wf_fat_lba = 0, wf_root_lba = 0, wf_data_lba = 0;
static uint32_t wf_root_cluster = 0, wf_root_entries = 0, wf_sec_per_clus = 0;
static uint8_t  wf_sec[512];
static uint32_t wf_file_cluster = 0, wf_file_size = 0;
static uint32_t wf_cached_next = 0, wf_cached_next_val = 0;
static bool wf_sd_ready = false, wf_file_found = false;

static bool wf_sd_read(uint32_t lba, uint8_t* dst, uint32_t count) {
    if (!wf_card) return false;
    esp_err_t err = sdmmc_read_sectors(wf_card, dst, lba, count);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "sd read lba %lu: %s", (unsigned long)lba, esp_err_to_name(err));
        return false;
    }
    return true;
}

static uint32_t wf_fat_next_of(uint32_t cluster) {
    if (cluster == wf_cached_next) return wf_cached_next_val;
    uint32_t byte_off = cluster * 4u;
    if (!wf_sd_read(wf_fat_lba + byte_off / 512u, wf_sec, 1)) return 0x0FFFFFFF;
    uint32_t v;
    memcpy(&v, wf_sec + byte_off % 512u, 4);
    v &= 0x0FFFFFFF;
    wf_cached_next = cluster;
    wf_cached_next_val = v;
    return v;
}

// Find an 8.3 filename inside a directory cluster chain. Writes its first
// cluster and size through the out pointers.
static bool wf_dir_find(uint32_t dir_cluster, uint32_t dir_entries, const char* name83,
                        uint32_t* out_cluster, uint32_t* out_size) {
    char want[12];
    memset(want, ' ', 11);
    want[11] = 0;
    const char* dot = strchr(name83, '.');
    size_t base_len = dot ? (size_t)(dot - name83) : strlen(name83);
    if (base_len > 8) base_len = 8;
    memcpy(want, name83, base_len);
    if (dot) {
        size_t ext_len = strlen(dot + 1);
        if (ext_len > 3) ext_len = 3;
        memcpy(want + 8, dot + 1, ext_len);
    }
    uint32_t remaining = dir_entries;
    uint32_t cl = dir_cluster;
    for (int guard = 0; cl >= 2 && cl < 0x0FFFFFF8u && guard < 4096; ++guard, cl = wf_fat_next_of(cl)) {
        for (uint32_t s = 0; s < wf_sec_per_clus && remaining > 0; ++s) {
            uint32_t lba = wf_data_lba + (cl - 2) * wf_sec_per_clus + s;
            if (!wf_sd_read(lba, wf_sec, 1)) return false;
            for (uint32_t i = 0; i < 16 && remaining > 0; ++i, --remaining) {
                uint8_t* e = wf_sec + i * 32;
                if (e[0] == 0) return false;
                if (e[0] == 0xE5 || (e[11] & 0x0F)) continue;  // deleted / LFN / dir
                char got[12];
                memcpy(got, e, 11);
                got[11] = 0;
                if (memcmp(got, want, 11) == 0) {
                    uint16_t hi, lo;
                    memcpy(&hi, e + 20, 2);
                    memcpy(&lo, e + 26, 2);
                    *out_cluster = ((uint32_t)hi << 16) | lo;
                    memcpy(out_size, e + 28, 4);
                    return true;
                }
            }
        }
    }
    return false;
}

static bool wf_sd_init(void) {
    if (wf_sd_ready) return wf_file_found;
    wf_sd_ready = true;
    gpio_config_t io = { .pin_bit_mask = 1ULL << PIN_SD_PWR, .mode = GPIO_MODE_OUTPUT };
    gpio_config(&io);
    gpio_set_level(PIN_SD_PWR, 1);
    vTaskDelay(pdMS_TO_TICKS(20));

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;
    host.max_freq_khz = 10000;
    spi_bus_config_t bus = {
        .mosi_io_num = PIN_SD_MOSI, .miso_io_num = PIN_SD_MISO,
        .sclk_io_num = PIN_SD_SCK, .quadwp_io_num = -1, .quadhd_io_num = -1,
        .max_transfer_sz = 8192,
    };
    esp_err_t err = spi_bus_initialize(host.slot, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return false;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = PIN_SD_CS;
    slot.host_id = host.slot;
    sdspi_dev_handle_t dev_handle = 0;
    // sdmmc_card_t ends up in a static buffer so we never touch the heap.
    static sdmmc_card_t card;
    memset(&card, 0, sizeof(card));
    err = sdspi_host_init_device(&slot, &dev_handle);
    if (err != ESP_OK) { ESP_LOGE(TAG, "sdspi init device: %s", esp_err_to_name(err)); return false; }
    host.slot = dev_handle;
    err = sdspi_host_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) { ESP_LOGE(TAG, "sdspi init: %s", esp_err_to_name(err)); return false; }
    err = sdmmc_card_init(&host, &card);
    if (err != ESP_OK) { ESP_LOGE(TAG, "sdmmc init: %s", esp_err_to_name(err)); return false; }
    wf_card = &card;

    // MBR partition table (first entry with FAT32 type)
    if (!wf_sd_read(0, wf_sec, 1)) return false;
    uint32_t part_lba = 0;
    for (int i = 0; i < 4; ++i) {
        uint8_t* pe = wf_sec + 446 + i * 16;
        if (pe[4] == 0x0B || pe[4] == 0x0C) {
            memcpy(&part_lba, pe + 8, 4);
            break;
        }
    }
    if (!part_lba) {
        // No MBR: treat sector 0 as the FAT boot sector
        part_lba = 0;
    }
    if (!wf_sd_read(part_lba, wf_sec, 1)) return false;
    uint16_t bytes_per_sec, rsvd, root_entries;
    uint8_t sec_per_clus;
    uint32_t total_sec, fat_size, root_clus;
    memcpy(&bytes_per_sec, wf_sec + 11, 2);
    sec_per_clus = wf_sec[13];
    memcpy(&rsvd, wf_sec + 14, 2);
    memcpy(&root_entries, wf_sec + 17, 2);
    memcpy(&total_sec, wf_sec + 32, 4);
    memcpy(&fat_size, wf_sec + 36, 4);
    memcpy(&root_clus, wf_sec + 44, 4);
    if (bytes_per_sec != 512 || sec_per_clus == 0 || fat_size == 0) {
        ESP_LOGE(TAG, "unsupported FAT layout bps=%u spc=%u", bytes_per_sec, sec_per_clus);
        return false;
    }
    wf_sec_per_clus = sec_per_clus;
    wf_fat_lba = part_lba + rsvd;
    wf_root_lba = wf_fat_lba + fat_size;
    wf_data_lba = wf_root_lba + (root_entries * 32 + 511) / 512;
    wf_root_cluster = root_clus;
    wf_root_entries = root_entries ? root_entries : 512;

    uint32_t fw_cluster = 0, fw_size = 0;
    if (!wf_dir_find(wf_root_cluster, wf_root_entries, "FIRMWARE", &fw_cluster, &fw_size)) {
        ESP_LOGE(TAG, "no /firmware dir");
        return false;
    }
    if (!wf_dir_find(fw_cluster, 4096, "WFLEVELS.BIN", &wf_file_cluster, &wf_file_size)) {
        ESP_LOGE(TAG, "no /firmware/wflevels.bin");
        return false;
    }
    wf_cached_next = 0; wf_cached_next_val = 0;
    wf_file_found = true;
    ESP_LOGI(TAG, "SD levels: cluster=%lu size=%lu", (unsigned long)wf_file_cluster, (unsigned long)wf_file_size);
    return true;
}

static uint32_t wf_pos_cluster = 0, wf_pos_cluster_index = 0;

bool platform_level_read(uint32_t off, void* dst, size_t len) {
    if (!wf_file_found && !wf_sd_init()) return false;
    if (off >= wf_file_size) return false;
    if (len > wf_file_size - off) len = wf_file_size - off;
    uint32_t clus_bytes = wf_sec_per_clus * 512u;
    uint32_t target = off / clus_bytes;
    uint32_t in_clus = off % clus_bytes;
    if (wf_pos_cluster_index == 0 || target < wf_pos_cluster_index) {
        wf_pos_cluster = wf_file_cluster;
        wf_pos_cluster_index = 0;
    }
    while (wf_pos_cluster_index < target) {
        uint32_t next = wf_fat_next_of(wf_pos_cluster);
        if (next < 2 || next >= 0x0FFFFFF8u) return false;
        wf_pos_cluster = next;
        wf_pos_cluster_index++;
    }
    uint8_t* out = (uint8_t*)dst;
    uint32_t written = 0;
    uint32_t cl = wf_pos_cluster;
    uint32_t sec_in_clus = in_clus / 512u;
    uint32_t sec_off = in_clus % 512u;
    while (written < len) {
        uint32_t chunk = 512u - sec_off;
        if (chunk > len - written) chunk = len - written;
        uint32_t lba = wf_data_lba + (cl - 2) * wf_sec_per_clus + sec_in_clus;
        if (!wf_sd_read(lba, wf_sec, 1)) return false;
        memcpy(out + written, wf_sec + sec_off, chunk);
        written += chunk;
        sec_off = 0;
        if (written < len) {
            sec_in_clus++;
            if (sec_in_clus >= wf_sec_per_clus) {
                uint32_t next = wf_fat_next_of(cl);
                if (next < 2 || next >= 0x0FFFFFF8u) return false;
                cl = next;
                wf_pos_cluster = cl;
                wf_pos_cluster_index++;
                sec_in_clus = 0;
            }
        }
    }
    return true;
}
