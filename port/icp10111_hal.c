/**
 * @file    icp10111_hal.c
 * @brief   ICP-10111 STM32 HAL I2C 命令型适配层实现
 * @license MIT
 */
#include "icp10111_hal.h"

#include <stddef.h>

void icp10111_hal_i2c_bind(icp10111_hal_i2c_t *bus,
                           I2C_HandleTypeDef *hi2c,
                           uint32_t timeout_ms)
{
    if (bus == NULL) {
        return;
    }
    bus->hi2c = hi2c;
    bus->address_7bit = ICP10111_I2C_ADDR;
    bus->timeout_ms = timeout_ms == 0u ? 100u : timeout_ms;
}

int icp10111_hal_i2c_write(void *ctx, const uint8_t *buf, uint16_t len)
{
    icp10111_hal_i2c_t *bus = (icp10111_hal_i2c_t *)ctx;
    if (bus == NULL || bus->hi2c == NULL || buf == NULL || len == 0u) {
        return -1;
    }
    if (HAL_I2C_Master_Transmit(bus->hi2c,
                                (uint16_t)(bus->address_7bit << 1),
                                (uint8_t *)buf, len, bus->timeout_ms) != HAL_OK) {
        return -1;
    }
    return 0;
}

int icp10111_hal_i2c_read(void *ctx, uint8_t *buf, uint16_t len)
{
    icp10111_hal_i2c_t *bus = (icp10111_hal_i2c_t *)ctx;
    if (bus == NULL || bus->hi2c == NULL || buf == NULL || len == 0u) {
        return -1;
    }
    if (HAL_I2C_Master_Receive(bus->hi2c,
                               (uint16_t)(bus->address_7bit << 1),
                               buf, len, bus->timeout_ms) != HAL_OK) {
        return -1;
    }
    return 0;
}

void icp10111_hal_delay_us(void *ctx, uint32_t us)
{
    (void)ctx;
    HAL_Delay((us + 999u) / 1000u);
}
