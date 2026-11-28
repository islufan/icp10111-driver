/**
 * @file    icp10111_hal.h
 * @brief   ICP-10111 与 STM32 HAL I2C 的命令型适配层
 * @license MIT
 */
#ifndef ICP10111_HAL_H
#define ICP10111_HAL_H

#include "icp10111.h"
#include "main.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    I2C_HandleTypeDef *hi2c;
    uint16_t address_7bit;
    uint32_t timeout_ms;
} icp10111_hal_i2c_t;

void icp10111_hal_i2c_bind(icp10111_hal_i2c_t *bus,
                           I2C_HandleTypeDef *hi2c,
                           uint32_t timeout_ms);

int icp10111_hal_i2c_write(void *ctx, const uint8_t *buf, uint16_t len);
int icp10111_hal_i2c_read(void *ctx, uint8_t *buf, uint16_t len);
void icp10111_hal_delay_us(void *ctx, uint32_t us);

#ifdef __cplusplus
}
#endif

#endif /* ICP10111_HAL_H */
