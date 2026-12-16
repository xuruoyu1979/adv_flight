// Minimal BMI270 accelerometer driver for the Cardputer-ADV (I2C, addr 0x68/0x69).
#pragma once

#include <stdbool.h>
#include <stdint.h>

bool imu_init(void);
// Accelerometer in units of g (±4g range).
bool imu_read_accel(float* ax, float* ay, float* az);
