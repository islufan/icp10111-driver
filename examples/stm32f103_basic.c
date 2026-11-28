/**
 * @file    stm32f103_basic.c
 * @brief   STM32F103 使用 ICP-10111 的示例
 * @license MIT
 *
 * 示例假定工程使用 STM32Cube HAL，且已经生成 hi2c1 与 huart1。
 * ICP-10111 的 7 位 I2C 地址固定为 0x63，I2C 时钟最高 400 kHz。
 */
#include <stdio.h>

#include "icp10111.h"
#include "icp10111_hal.h"

extern I2C_HandleTypeDef hi2c1;
extern UART_HandleTypeDef huart1;

static icp10111_t g_sensor;
static icp10111_hal_i2c_t g_bus;

int fputc(int ch, FILE *stream)
{
    (void)stream;
    uint8_t byte = (uint8_t)ch;
    (void)HAL_UART_Transmit(&huart1, &byte, 1u, 100u);
    return ch;
}

void app_icp10111_start(void)
{
    icp10111_hal_i2c_bind(&g_bus, &hi2c1, 100u);
    icp10111_status_t st = icp10111_init(
        &g_sensor, icp10111_hal_i2c_write, icp10111_hal_i2c_read,
        icp10111_hal_delay_us, &g_bus);
    printf("ICP-10111: %s (%d)\r\n",
           st == ICP10111_OK ? "ready" : "error", (int)st);
}

void app_icp10111_poll(void)
{
    icp10111_data_t data;
    if (icp10111_measure(&g_sensor,
                         ICP10111_MODE_ULTRA_LOW_NOISE_T_FIRST,
                         &data) == ICP10111_OK) {
        printf("P=%8.2f Pa  T=%6.2f C  Alt=%7.2f m\r\n",
               data.pressure_pa, data.temperature_c, data.altitude_m);
    }
}

/* 在 main() 中调用：
 *
 *   app_icp10111_start();
 *   while (1) {
 *       app_icp10111_poll();
 *       HAL_Delay(150);
 *   }
 */
