/**
 * @file    icp10111.c
 * @brief   ICP-10111 驱动实现
 * @license MIT
 */
#include "icp10111.h"

#include <math.h>
#include <string.h>

static const uint16_t measurement_commands[8] = {
    ICP10111_CMD_LP_T_FIRST,
    ICP10111_CMD_NORMAL_T_FIRST,
    ICP10111_CMD_LOW_NOISE_T_FIRST,
    ICP10111_CMD_ULTRA_LOW_NOISE_T_FIRST,
    ICP10111_CMD_LP_P_FIRST,
    ICP10111_CMD_NORMAL_P_FIRST,
    ICP10111_CMD_LOW_NOISE_P_FIRST,
    ICP10111_CMD_ULTRA_LOW_NOISE_P_FIRST
};

static const uint32_t measurement_delays_us[4] = {
    2000u, 7000u, 24000u, 95000u
};

static icp10111_status_t bus_write(icp10111_t *dev,
                                   const uint8_t *buf, uint16_t len)
{
    if (dev == NULL || dev->write == NULL || buf == NULL || len == 0u) {
        return ICP10111_ERR_PARAM;
    }
    return dev->write(dev->ctx, buf, len) == 0
               ? ICP10111_OK : ICP10111_ERR_BUS;
}

static icp10111_status_t bus_read(icp10111_t *dev, uint8_t *buf, uint16_t len)
{
    if (dev == NULL || dev->read == NULL || buf == NULL || len == 0u) {
        return ICP10111_ERR_PARAM;
    }
    return dev->read(dev->ctx, buf, len) == 0
               ? ICP10111_OK : ICP10111_ERR_BUS;
}

static icp10111_status_t send_command(icp10111_t *dev, uint16_t command)
{
    const uint8_t bytes[2] = {
        (uint8_t)((command >> 8) & 0xFFu), (uint8_t)(command & 0xFFu)
    };
    return bus_write(dev, bytes, (uint16_t)sizeof(bytes));
}

static bool mode_valid(icp10111_mode_t mode)
{
    return (unsigned)mode <= (unsigned)ICP10111_MODE_ULTRA_LOW_NOISE_P_FIRST;
}

static bool mode_p_first(icp10111_mode_t mode)
{
    return (unsigned)mode >= (unsigned)ICP10111_MODE_LOW_POWER_P_FIRST;
}

static uint8_t mode_delay_index(icp10111_mode_t mode)
{
    return (uint8_t)((unsigned)mode % 4u);
}

static icp10111_status_t calculate_pressure(const icp10111_t *dev,
                                            uint32_t pressure_raw,
                                            uint16_t temperature_raw,
                                            float *pressure_pa)
{
    const float p_pa[3] = {45000.0f, 80000.0f, 105000.0f};
    const float t = (float)temperature_raw - 32768.0f;
    const float lut_lower = 3.5f * 1048576.0f;
    const float lut_upper = 11.5f * 1048576.0f;
    const float quadratic = 1.0f / 16777216.0f;
    const float offset = 2048.0f;
    const float s1 = lut_lower
                  + (float)dev->calibration.otp[0] * t * t * quadratic;
    const float s2 = offset * (float)dev->calibration.otp[3]
                  + (float)dev->calibration.otp[1] * t * t * quadratic;
    const float s3 = lut_upper
                  + (float)dev->calibration.otp[2] * t * t * quadratic;
    const float denominator_c = s3 * (p_pa[0] - p_pa[1])
                              + s1 * (p_pa[1] - p_pa[2])
                              + s2 * (p_pa[2] - p_pa[0]);
    const float denominator_a = s1 - s2;

    if (fabsf(denominator_c) < 1.0e-6f || fabsf(denominator_a) < 1.0e-6f) {
        return ICP10111_ERR_CALIBRATION;
    }

    const float c = (s1 * s2 * (p_pa[0] - p_pa[1])
                  + s2 * s3 * (p_pa[1] - p_pa[2])
                  + s3 * s1 * (p_pa[2] - p_pa[0])) / denominator_c;
    const float a = (p_pa[0] * s1 - p_pa[1] * s2
                  - (p_pa[1] - p_pa[0]) * c) / denominator_a;
    const float b = (p_pa[0] - a) * (s1 + c);
    const float denominator = c + (float)pressure_raw;

    if (fabsf(denominator) < 1.0e-6f) {
        return ICP10111_ERR_CALIBRATION;
    }
    *pressure_pa = a + b / denominator;
    return ICP10111_OK;
}

uint8_t icp10111_calculate_crc(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0xFFu;
    if (data == NULL) {
        return crc;
    }
    for (uint8_t i = 0; i < len; i++) {
        crc = (uint8_t)(crc ^ data[i]);
        for (uint8_t bit = 0; bit < 8u; bit++) {
            crc = (crc & 0x80u) != 0u
                    ? (uint8_t)((crc << 1) ^ 0x31u)
                    : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

icp10111_status_t icp10111_soft_reset(icp10111_t *dev)
{
    if (dev == NULL || dev->delay_us == NULL) {
        return ICP10111_ERR_PARAM;
    }
    icp10111_status_t st = send_command(dev, ICP10111_CMD_SOFT_RESET);
    if (st != ICP10111_OK) {
        return st;
    }
    dev->delay_us(dev->ctx, 1000u);
    dev->ready = false;
    dev->sample_valid = false;
    return ICP10111_OK;
}

icp10111_status_t icp10111_read_id(icp10111_t *dev, uint16_t *id)
{
    if (dev == NULL || id == NULL || dev->delay_us == NULL) {
        return ICP10111_ERR_PARAM;
    }
    icp10111_status_t st = send_command(dev, ICP10111_CMD_READ_ID);
    if (st != ICP10111_OK) {
        return st;
    }
    dev->delay_us(dev->ctx, 1000u);
    uint8_t data[3] = {0};
    st = bus_read(dev, data, (uint16_t)sizeof(data));
    if (st != ICP10111_OK) {
        return st;
    }
    if (icp10111_calculate_crc(data, 2u) != data[2]) {
        return ICP10111_ERR_CRC;
    }
    *id = (uint16_t)((uint16_t)data[0] << 8 | data[1]);
    return ICP10111_OK;
}

icp10111_status_t icp10111_read_otp(icp10111_t *dev)
{
    if (dev == NULL || dev->delay_us == NULL) {
        return ICP10111_ERR_PARAM;
    }

    const uint8_t setup[5] = {
        (uint8_t)((ICP10111_CMD_OTP_SET_POINTER >> 8) & 0xFFu),
        (uint8_t)(ICP10111_CMD_OTP_SET_POINTER & 0xFFu),
        (uint8_t)((ICP10111_CMD_OTP_READ_ADDRESS >> 8) & 0xFFu),
        (uint8_t)(ICP10111_CMD_OTP_READ_ADDRESS & 0xFFu),
        0x9Cu
    };
    icp10111_status_t st = bus_write(dev, setup, (uint16_t)sizeof(setup));
    if (st != ICP10111_OK) {
        return st;
    }
    dev->delay_us(dev->ctx, 1000u);

    for (uint8_t i = 0; i < 4u; i++) {
        st = send_command(dev, ICP10111_CMD_OTP_INCREMENT);
        if (st != ICP10111_OK) {
            return st;
        }
        dev->delay_us(dev->ctx, 100u);

        uint8_t data[3] = {0};
        st = bus_read(dev, data, (uint16_t)sizeof(data));
        if (st != ICP10111_OK) {
            return st;
        }
        if (icp10111_calculate_crc(data, 2u) != data[2]) {
            return ICP10111_ERR_CRC;
        }
        dev->calibration.otp[i] = (int16_t)((uint16_t)data[0] << 8 | data[1]);
    }
    return ICP10111_OK;
}

icp10111_status_t icp10111_measure(icp10111_t *dev, icp10111_mode_t mode,
                                   icp10111_data_t *out)
{
    if (dev == NULL || out == NULL || dev->delay_us == NULL ||
        !mode_valid(mode)) {
        return ICP10111_ERR_PARAM;
    }
    if (!dev->ready) {
        return ICP10111_ERR_STATE;
    }

    icp10111_status_t st = send_command(dev, measurement_commands[mode]);
    if (st != ICP10111_OK) {
        return st;
    }
    dev->delay_us(dev->ctx, measurement_delays_us[mode_delay_index(mode)]);

    uint8_t data[9] = {0};
    st = bus_read(dev, data, (uint16_t)sizeof(data));
    if (st != ICP10111_OK) {
        return st;
    }

    uint16_t temperature_raw;
    uint32_t pressure_raw;
    if (!mode_p_first(mode)) {
        if (icp10111_calculate_crc(&data[0], 2u) != data[2] ||
            icp10111_calculate_crc(&data[3], 2u) != data[5] ||
            icp10111_calculate_crc(&data[6], 2u) != data[8]) {
            return ICP10111_ERR_CRC;
        }
        temperature_raw = (uint16_t)((uint16_t)data[0] << 8 | data[1]);
        pressure_raw = ((uint32_t)data[3] << 16)
                     | ((uint32_t)data[4] << 8) | data[6];
    } else {
        if (icp10111_calculate_crc(&data[0], 2u) != data[2] ||
            icp10111_calculate_crc(&data[3], 2u) != data[5] ||
            icp10111_calculate_crc(&data[6], 2u) != data[8]) {
            return ICP10111_ERR_CRC;
        }
        pressure_raw = ((uint32_t)data[0] << 16)
                     | ((uint32_t)data[1] << 8) | data[3];
        temperature_raw = (uint16_t)((uint16_t)data[6] << 8 | data[7]);
    }

    float pressure_pa = 0.0f;
    st = calculate_pressure(dev, pressure_raw, temperature_raw, &pressure_pa);
    if (st != ICP10111_OK) {
        return st;
    }

    const float temperature_c = -45.0f
                              + 175.0f * (float)temperature_raw / 65536.0f;
    out->temperature_raw = temperature_raw;
    out->pressure_raw = pressure_raw;
    out->temperature_c = temperature_c;
    out->pressure_pa = pressure_pa;
    out->altitude_m = icp10111_pressure_to_altitude(
        pressure_pa, dev->sea_level_pressure_pa);

    dev->last_temperature_raw = temperature_raw;
    dev->last_pressure_raw = pressure_raw;
    dev->last_temperature_c = temperature_c;
    dev->last_pressure_pa = pressure_pa;
    dev->sample_valid = true;
    return ICP10111_OK;
}

icp10111_status_t icp10111_read_raw(icp10111_t *dev, icp10111_raw_t *out)
{
    if (dev == NULL || out == NULL) {
        return ICP10111_ERR_PARAM;
    }
    if (!dev->ready || !dev->sample_valid) {
        return ICP10111_ERR_STATE;
    }
    out->temperature = dev->last_temperature_raw;
    out->pressure = dev->last_pressure_raw;
    return ICP10111_OK;
}

icp10111_status_t icp10111_read_data(const icp10111_t *dev,
                                     icp10111_data_t *out)
{
    if (dev == NULL || out == NULL) {
        return ICP10111_ERR_PARAM;
    }
    if (!dev->ready || !dev->sample_valid) {
        return ICP10111_ERR_STATE;
    }
    out->temperature_raw = dev->last_temperature_raw;
    out->pressure_raw = dev->last_pressure_raw;
    out->temperature_c = dev->last_temperature_c;
    out->pressure_pa = dev->last_pressure_pa;
    out->altitude_m = icp10111_pressure_to_altitude(
        dev->last_pressure_pa, dev->sea_level_pressure_pa);
    return ICP10111_OK;
}

float icp10111_pressure_to_altitude(float pressure_pa, float sea_level_pa)
{
    if (pressure_pa <= 0.0f || sea_level_pa <= 0.0f) {
        return 0.0f;
    }
    return (288.15f / 0.0065f)
         * (1.0f - powf(pressure_pa / sea_level_pa, 0.190263f));
}

icp10111_status_t icp10111_set_sea_level_pressure(icp10111_t *dev,
                                                   float sea_level_pa)
{
    if (dev == NULL || sea_level_pa <= 0.0f) {
        return ICP10111_ERR_PARAM;
    }
    dev->sea_level_pressure_pa = sea_level_pa;
    return ICP10111_OK;
}

float icp10111_get_sea_level_pressure(const icp10111_t *dev)
{
    return dev == NULL ? 0.0f : dev->sea_level_pressure_pa;
}

icp10111_status_t icp10111_calibrate_sea_level_pressure(icp10111_t *dev,
                                                        float known_altitude_m)
{
    if (dev == NULL || dev->last_pressure_pa <= 0.0f) {
        return ICP10111_ERR_STATE;
    }
    const float base = 1.0f - (0.0065f * known_altitude_m) / 288.15f;
    if (base <= 0.0f) {
        return ICP10111_ERR_PARAM;
    }
    dev->sea_level_pressure_pa = dev->last_pressure_pa
                               * powf(base, -5.2558797f);
    return ICP10111_OK;
}

const icp10111_calibration_t *icp10111_get_calibration(const icp10111_t *dev)
{
    return dev == NULL ? NULL : &dev->calibration;
}

icp10111_status_t icp10111_init(icp10111_t *dev,
                                icp10111_bus_write_fn write,
                                icp10111_bus_read_fn read,
                                icp10111_delay_us_fn delay_us,
                                void *ctx)
{
    if (dev == NULL || write == NULL || read == NULL || delay_us == NULL) {
        return ICP10111_ERR_PARAM;
    }

    memset(dev, 0, sizeof(*dev));
    dev->write = write;
    dev->read = read;
    dev->delay_us = delay_us;
    dev->ctx = ctx;
    dev->sea_level_pressure_pa = ICP10111_DEFAULT_SEA_LEVEL_PA;

    icp10111_status_t st = icp10111_soft_reset(dev);
    if (st != ICP10111_OK) {
        return st;
    }

    uint16_t id = 0;
    st = icp10111_read_id(dev, &id);
    if (st != ICP10111_OK) {
        return st;
    }
    if ((id & 0x3Fu) != ICP10111_PRODUCT_CODE) {
        return ICP10111_ERR_ID;
    }

    st = icp10111_read_otp(dev);
    if (st == ICP10111_OK) {
        dev->ready = true;
    }
    return st;
}
