/**
 * @file    icp10111.h
 * @brief   ICP-10111 高精度气压/温度传感器驱动公共接口
 * @author  LuFan
 * @date    2026-11-28
 * @license MIT
 *
 * 驱动面向嵌入式 C99。ICP-10111 使用命令型 I2C 协议，不是寄存器型
 * 设备，因此总线回调分别接收和发送一段原始字节流。驱动本体不依赖
 * STM32、RTOS 或其他平台 SDK。
 */
#ifndef ICP10111_H
#define ICP10111_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 器件常量 */
#define ICP10111_I2C_ADDR                 0x63u
#define ICP10111_PRODUCT_CODE             0x08u
#define ICP10111_DEFAULT_SEA_LEVEL_PA    101325.0f

/* 16 位命令 */
#define ICP10111_CMD_READ_ID              0xEFC8u
#define ICP10111_CMD_OTP_SET_POINTER      0xC595u
#define ICP10111_CMD_OTP_READ_ADDRESS     0x0066u
#define ICP10111_CMD_OTP_INCREMENT        0xC7F7u
#define ICP10111_CMD_SOFT_RESET           0x805Du

/* 温度优先测量命令 */
#define ICP10111_CMD_LP_T_FIRST           0x609Cu
#define ICP10111_CMD_NORMAL_T_FIRST       0x6825u
#define ICP10111_CMD_LOW_NOISE_T_FIRST    0x70DFu
#define ICP10111_CMD_ULTRA_LOW_NOISE_T_FIRST 0x7866u

/* 压力优先测量命令 */
#define ICP10111_CMD_LP_P_FIRST           0x401Au
#define ICP10111_CMD_NORMAL_P_FIRST       0x48A3u
#define ICP10111_CMD_LOW_NOISE_P_FIRST    0x5059u
#define ICP10111_CMD_ULTRA_LOW_NOISE_P_FIRST 0x58E0u

typedef enum {
    ICP10111_OK = 0,
    ICP10111_ERR_PARAM,
    ICP10111_ERR_BUS,
    ICP10111_ERR_ID,
    ICP10111_ERR_CRC,
    ICP10111_ERR_STATE,
    ICP10111_ERR_CALIBRATION
} icp10111_status_t;

typedef int (*icp10111_bus_write_fn)(void *ctx, const uint8_t *buf, uint16_t len);
typedef int (*icp10111_bus_read_fn)(void *ctx, uint8_t *buf, uint16_t len);
typedef void (*icp10111_delay_us_fn)(void *ctx, uint32_t us);

/** 测量模式。每种模式都有温度优先和压力优先两种输出顺序。 */
typedef enum {
    ICP10111_MODE_LOW_POWER_T_FIRST = 0,
    ICP10111_MODE_NORMAL_T_FIRST,
    ICP10111_MODE_LOW_NOISE_T_FIRST,
    ICP10111_MODE_ULTRA_LOW_NOISE_T_FIRST,
    ICP10111_MODE_LOW_POWER_P_FIRST,
    ICP10111_MODE_NORMAL_P_FIRST,
    ICP10111_MODE_LOW_NOISE_P_FIRST,
    ICP10111_MODE_ULTRA_LOW_NOISE_P_FIRST
} icp10111_mode_t;

typedef struct {
    int16_t otp[4];
} icp10111_calibration_t;

typedef struct {
    uint16_t temperature;
    uint32_t pressure;
} icp10111_raw_t;

typedef struct {
    uint16_t temperature_raw;
    uint32_t pressure_raw;
    float temperature_c;
    float pressure_pa;
    float altitude_m;
} icp10111_data_t;

typedef struct {
    icp10111_bus_write_fn write;
    icp10111_bus_read_fn read;
    icp10111_delay_us_fn delay_us;
    void *ctx;
    icp10111_calibration_t calibration;
    float sea_level_pressure_pa;
    uint16_t last_temperature_raw;
    uint32_t last_pressure_raw;
    float last_pressure_pa;
    float last_temperature_c;
    bool ready;
    bool sample_valid;
} icp10111_t;

/** 初始化：软复位、校验 ID、读取 OTP 校准系数。 */
icp10111_status_t icp10111_init(icp10111_t *dev,
                                icp10111_bus_write_fn write,
                                icp10111_bus_read_fn read,
                                icp10111_delay_us_fn delay_us,
                                void *ctx);

/** 执行软复位并等待器件返回空闲状态。 */
icp10111_status_t icp10111_soft_reset(icp10111_t *dev);

/** 读取 16 位产品 ID，并校验随后的 CRC。 */
icp10111_status_t icp10111_read_id(icp10111_t *dev, uint16_t *id);

/** 读取四个 OTP 校准参数，并校验每个参数的 CRC。 */
icp10111_status_t icp10111_read_otp(icp10111_t *dev);

/** 触发一次测量，等待完成，校验输出并完成压力/温度换算。 */
icp10111_status_t icp10111_measure(icp10111_t *dev, icp10111_mode_t mode,
                                   icp10111_data_t *out);

/** 获取最近一次测量的原始值。 */
icp10111_status_t icp10111_read_raw(icp10111_t *dev, icp10111_raw_t *out);

/** 获取最近一次测量的补偿结果。 */
icp10111_status_t icp10111_read_data(const icp10111_t *dev,
                                     icp10111_data_t *out);

/** 计算 CRC-8，参数为多项式 0x31、初值 0xFF。 */
uint8_t icp10111_calculate_crc(const uint8_t *data, uint8_t len);

/** 按海平面压力换算海拔，压力单位 Pa，海拔单位 m。 */
float icp10111_pressure_to_altitude(float pressure_pa, float sea_level_pa);

/** 设置和读取海平面参考压力。 */
icp10111_status_t icp10111_set_sea_level_pressure(icp10111_t *dev,
                                                   float sea_level_pa);
float icp10111_get_sea_level_pressure(const icp10111_t *dev);

/** 使用最近一次压力和已知海拔反算海平面压力。 */
icp10111_status_t icp10111_calibrate_sea_level_pressure(icp10111_t *dev,
                                                        float known_altitude_m);

/** 获取设备保存的 OTP 校准参数。 */
const icp10111_calibration_t *icp10111_get_calibration(const icp10111_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* ICP10111_H */
