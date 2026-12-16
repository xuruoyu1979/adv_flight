#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    K_ESC = 1, K_TAB = 2, K_FN = 3, K_CTRL = 4, K_Q = 6, K_SHIFT = 7, K_OPT = 8,
    K_W = 12, K_A = 13, K_ALT = 14, K_E = 16, K_S = 17, K_Z = 18, K_R = 22, K_D = 23,
    K_X = 24, K_T = 26, K_F = 27, K_C = 28, K_G = 33, K_B = 38, K_N = 44, K_M = 48,
    K_P = 52, K_L = 53, K_LEFT = 54, K_UP = 57, K_DOWN = 58, K_RIGHT = 64, K_DEL = 65,
    K_ENTER = 67, K_SPACE = 68,
};

void platform_init(void);
bool platform_imu_ok(void);
bool platform_imu_read(float* ax, float* ay, float* az);
void platform_keyboard_poll(void);
bool platform_key_down(uint8_t key_id);
// Expand the 120x68 RGB888 framebuffer to the 240x135 panel and send it by DMA.
void platform_present(const uint32_t* color, int w, int h);
uint32_t platform_free_heap(void);
uint32_t platform_largest_free(void);
bool platform_level_read(uint32_t off, void* dst, size_t len);

#ifdef __cplusplus
}
#endif
