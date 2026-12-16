#include "imu.h"

#include <driver/i2c.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

extern const uint8_t bmi270_config_file[];
extern const uint32_t bmi270_config_file_len;

#define TAG "IMU"

#define IMU_I2C_PORT I2C_NUM_0
#define IMU_ADDR_A   0x69
#define IMU_ADDR_B   0x68

#define REG_CHIP_ID        0x00
#define REG_ACC_X_LSB      0x0C
#define REG_INTERNAL_STATUS 0x21
#define REG_ACC_CONF       0x40
#define REG_ACC_RANGE      0x41
#define REG_INIT_CTRL      0x59
#define REG_INIT_DATA      0x5E
#define REG_PWR_CONF       0x7C
#define REG_PWR_CTRL       0x7D
#define REG_CMD            0x7E

static uint8_t imu_addr = IMU_ADDR_A;

static bool wr(uint8_t reg, uint8_t val) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (imu_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_write_byte(cmd, val, true);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(IMU_I2C_PORT, cmd, pdMS_TO_TICKS(50));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK;
}

static bool rd(uint8_t reg, uint8_t* val) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (imu_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (imu_addr << 1) | I2C_MASTER_READ, true);
    i2c_master_read_byte(cmd, val, I2C_MASTER_NACK);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(IMU_I2C_PORT, cmd, pdMS_TO_TICKS(50));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK;
}

static bool rd_n(uint8_t reg, uint8_t* buf, size_t n) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (imu_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (imu_addr << 1) | I2C_MASTER_READ, true);
    if(n > 1) i2c_master_read(cmd, buf, n - 1, I2C_MASTER_ACK);
    i2c_master_read_byte(cmd, &buf[n - 1], I2C_MASTER_NACK);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(IMU_I2C_PORT, cmd, pdMS_TO_TICKS(80));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK;
}

static bool wr_burst(uint8_t reg, const uint8_t* data, size_t n) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (imu_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    i2c_master_write(cmd, (uint8_t*)data, n, true);
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(IMU_I2C_PORT, cmd, pdMS_TO_TICKS(200));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK;
}

static bool wr_burst_long(uint8_t reg, const uint8_t* data, size_t n) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (imu_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    // Send in chunks inside ONE transaction: the legacy driver queues each
    // write as a segment of the same START..STOP sequence, so the register
    // address keeps auto-incrementing across the whole config.
    const size_t MAX_SEG = 4096;
    size_t off = 0;
    while(off < n) {
        size_t seg = n - off;
        if(seg > MAX_SEG) seg = MAX_SEG;
        i2c_master_write(cmd, (uint8_t*)&data[off], seg, true);
        off += seg;
    }
    i2c_master_stop(cmd);
    esp_err_t err = i2c_master_cmd_begin(IMU_I2C_PORT, cmd, pdMS_TO_TICKS(1000));
    i2c_cmd_link_delete(cmd);
    return err == ESP_OK;
}

static bool probe(uint8_t addr) {
    imu_addr = addr;
    uint8_t id = 0;
    if(!rd(REG_CHIP_ID, &id)) return false;
    ESP_LOGI(TAG, "addr 0x%02X chip id 0x%02X", addr, id);
    return id == 0x24;
}

static bool upload_config(void) {
    // Disable advanced power save, then wait 450 us (datasheet table A)
    wr(REG_PWR_CONF, 0x00);
    vTaskDelay(pdMS_TO_TICKS(2));

    // Clear INIT_CTRL.load_done, upload the 8 KB config in small bursts, then
    // set load_done to trigger the internal initialisation (table B).
    wr(REG_INIT_CTRL, 0x00);
    // The INIT_DATA register auto-increments only within one I2C transfer, so
    // the whole 8 KB config must go out in a single burst (same as the
    // reference driver). ~180 ms at 400 kHz.
    const size_t n = bmi270_config_file_len;
    if(!wr_burst_long(REG_INIT_DATA, &bmi270_config_file[0], n)) {
        ESP_LOGW(TAG, "config upload failed");
        return false;
    }
    wr(REG_INIT_CTRL, 0x01);

    // Poll for up to 400 ms (datasheet table C asks for >= 140 ms)
    uint8_t status = 0;
    for(int i = 0; i < 40; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
        if(rd(REG_INTERNAL_STATUS, &status) && ((status & 0x0F) == 0x01)) break;
    }
    ESP_LOGI(TAG, "internal status 0x%02X", status);
    if((status & 0x0F) == 0x01) return true;
    uint8_t err = 0;
    if(rd(0x02, &err)) ESP_LOGW(TAG, "err_reg 0x%02X", err);
    return false;
}

bool imu_init(void) {
    if(!probe(IMU_ADDR_A) && !probe(IMU_ADDR_B)) {
        ESP_LOGW(TAG, "BMI270 not found");
        return false;
    }

    bool ok = false;
    for(int attempt = 0; attempt < 2 && !ok; attempt++) {
        wr(REG_CMD, 0xB6); // soft reset
        vTaskDelay(pdMS_TO_TICKS(10));
        ok = upload_config();
    }
    if(!ok) return false;

    // Accelerometer: normal performance filter, 100 Hz ODR, ±4g
    wr(REG_ACC_CONF, 0xA8);
    wr(REG_ACC_RANGE, 0x01);
    wr(REG_PWR_CTRL, 0x04); // acc_en
    vTaskDelay(pdMS_TO_TICKS(20));
    uint8_t chk = 0;
    if(rd(REG_ACC_CONF, &chk)) ESP_LOGI(TAG, "acc_conf readback 0x%02X", chk);
    return true;
}

bool imu_read_accel(float* ax, float* ay, float* az) {
    uint8_t b[6];
    if(!rd_n(REG_ACC_X_LSB, b, 6)) return false;
    // ±4g -> 8192 LSB/g
    *ax = (int16_t)(b[0] | (b[1] << 8)) / 8192.0f;
    *ay = (int16_t)(b[2] | (b[3] << 8)) / 8192.0f;
    *az = (int16_t)(b[4] | (b[5] << 8)) / 8192.0f;
    return true;
}
