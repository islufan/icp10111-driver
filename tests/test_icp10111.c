/**
 * @file    test_icp10111.c
 * @brief   ICP-10111 mock 总线测试，不需要真实硬件
 * @license MIT
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "icp10111.h"

static uint16_t last_command;
static uint8_t otp_index;
static int bus_failed;
static int corrupt_crc;
static uint32_t delay_total_us;
static int failures;

#define CHECK(condition, name) do { \
    if (condition) { printf("  ok   : %s\n", name); } \
    else { printf("  FAIL : %s\n", name); failures++; } \
} while (0)

static const int16_t otp_values[4] = {1000, 2000, 3000, 4000};

static void reset_mock(void)
{
    last_command = 0u;
    otp_index = 0u;
    bus_failed = 0;
    corrupt_crc = 0;
    delay_total_us = 0u;
}

static void put_crc(uint8_t *data)
{
    data[2] = icp10111_calculate_crc(data, 2u);
    if (corrupt_crc) {
        data[2] ^= 0x01u;
    }
}

static int mock_write(void *ctx, const uint8_t *buf, uint16_t len)
{
    (void)ctx;
    if (bus_failed || buf == NULL || len < 2u) {
        return -1;
    }
    if (len == 5u) {
        otp_index = 0u;
        return 0;
    }
    last_command = (uint16_t)((uint16_t)buf[0] << 8 | buf[1]);
    return 0;
}

static int mock_read(void *ctx, uint8_t *buf, uint16_t len)
{
    (void)ctx;
    if (bus_failed || buf == NULL) {
        return -1;
    }
    if (last_command == ICP10111_CMD_READ_ID && len == 3u) {
        buf[0] = 0x00u;
        buf[1] = ICP10111_PRODUCT_CODE;
        put_crc(buf);
        return 0;
    }
    if (last_command == ICP10111_CMD_OTP_INCREMENT && len == 3u) {
        uint16_t value = (uint16_t)otp_values[otp_index++];
        buf[0] = (uint8_t)(value >> 8);
        buf[1] = (uint8_t)value;
        put_crc(buf);
        return 0;
    }
    if (len == 9u) {
        const uint16_t temperature = 32000u;
        const uint32_t pressure = 8000000u;
        const bool p_first = last_command == ICP10111_CMD_ULTRA_LOW_NOISE_P_FIRST;
        const uint8_t t0 = (uint8_t)(temperature >> 8);
        const uint8_t t1 = (uint8_t)temperature;
        const uint8_t p0 = (uint8_t)(pressure >> 16);
        const uint8_t p1 = (uint8_t)(pressure >> 8);
        const uint8_t p2 = (uint8_t)pressure;
        memset(buf, 0, len);
        if (!p_first) {
            buf[0] = t0;
            buf[1] = t1;
            put_crc(buf);
            buf[3] = p0;
            buf[4] = p1;
            buf[5] = icp10111_calculate_crc(&buf[3], 2u);
            buf[6] = p2;
            buf[8] = icp10111_calculate_crc(&buf[6], 2u);
        } else {
            buf[0] = p0;
            buf[1] = p1;
            buf[2] = icp10111_calculate_crc(buf, 2u);
            buf[3] = p2;
            buf[5] = icp10111_calculate_crc(&buf[3], 2u);
            buf[6] = t0;
            buf[7] = t1;
            buf[8] = icp10111_calculate_crc(&buf[6], 2u);
        }
        if (corrupt_crc) {
            buf[8] ^= 0x01u;
        }
        return 0;
    }
    return -1;
}

static void mock_delay(void *ctx, uint32_t us)
{
    (void)ctx;
    delay_total_us += us;
}

static icp10111_t make_device(void)
{
    icp10111_t dev;
    memset(&dev, 0, sizeof(dev));
    (void)icp10111_init(&dev, mock_write, mock_read, mock_delay, NULL);
    return dev;
}

static void test_crc(void)
{
    printf("[test] CRC-8\n");
    const uint8_t zero[1] = {0x00u};
    const uint8_t beef[2] = {0xBEu, 0xEFu};
    CHECK(icp10111_calculate_crc(zero, 1u) == 0xACu, "CRC(0x00) == 0xAC");
    CHECK(icp10111_calculate_crc(beef, 2u) == 0x92u, "CRC(0xBEEF) == 0x92");
}

static void test_init(void)
{
    printf("[test] init, id and OTP\n");
    reset_mock();
    icp10111_t dev;
    memset(&dev, 0, sizeof(dev));
    CHECK(icp10111_init(&dev, mock_write, mock_read, mock_delay, NULL) == ICP10111_OK,
          "init returns ICP10111_OK");
    CHECK(dev.ready, "device is ready");
    CHECK(delay_total_us >= 2000u, "reset and command delays applied");
    CHECK(icp10111_get_calibration(&dev)->otp[0] == 1000 &&
          icp10111_get_calibration(&dev)->otp[3] == 4000,
          "all four OTP values decoded");
    CHECK(icp10111_get_sea_level_pressure(&dev) == ICP10111_DEFAULT_SEA_LEVEL_PA,
          "default sea-level pressure set");
}

static void test_errors(void)
{
    printf("[test] ID, bus and CRC errors\n");
    reset_mock();
    corrupt_crc = 1;
    icp10111_t dev;
    memset(&dev, 0, sizeof(dev));
    CHECK(icp10111_init(&dev, mock_write, mock_read, mock_delay, NULL) == ICP10111_ERR_CRC,
          "bad ID CRC rejected");

    reset_mock();
    bus_failed = 1;
    CHECK(icp10111_init(&dev, mock_write, mock_read, mock_delay, NULL) == ICP10111_ERR_BUS,
          "bus error propagated");
    CHECK(icp10111_init(NULL, mock_write, mock_read, mock_delay, NULL) == ICP10111_ERR_PARAM,
          "init(NULL) rejected");
}

static void test_measurement(void)
{
    printf("[test] measurement, conversion and P-first order\n");
    reset_mock();
    icp10111_t dev = make_device();
    icp10111_data_t data;
    CHECK(icp10111_measure(&dev, ICP10111_MODE_ULTRA_LOW_NOISE_T_FIRST,
                           &data) == ICP10111_OK,
          "temperature-first measurement succeeds");
    CHECK(data.temperature_raw == 32000u && data.pressure_raw == 8000000u,
          "raw temperature and pressure decoded");
    CHECK(fabsf(data.temperature_c - 40.4492f) < 0.01f,
          "temperature conversion is correct");
    CHECK(isfinite(data.pressure_pa) && data.pressure_pa > 78000.0f &&
          data.pressure_pa < 79500.0f,
          "pressure compensation matches the OTP formula");

    icp10111_raw_t raw;
    CHECK(icp10111_read_raw(&dev, &raw) == ICP10111_OK &&
          raw.pressure == data.pressure_raw,
          "last raw sample is available");

    CHECK(icp10111_measure(&dev, ICP10111_MODE_ULTRA_LOW_NOISE_P_FIRST,
                           &data) == ICP10111_OK,
          "pressure-first measurement succeeds");
    CHECK(data.temperature_raw == 32000u && data.pressure_raw == 8000000u,
          "pressure-first order decoded");
}

static void test_configuration(void)
{
    printf("[test] sea-level configuration and calibration\n");
    reset_mock();
    icp10111_t dev = make_device();
    icp10111_data_t data;
    (void)icp10111_measure(&dev, ICP10111_MODE_NORMAL_T_FIRST, &data);
    CHECK(icp10111_set_sea_level_pressure(&dev, 100000.0f) == ICP10111_OK,
          "set sea-level pressure succeeds");
    CHECK(icp10111_get_sea_level_pressure(&dev) == 100000.0f,
          "sea-level pressure is stored");
    CHECK(icp10111_calibrate_sea_level_pressure(&dev, 100.0f) == ICP10111_OK,
          "known-altitude calibration succeeds");
    CHECK(icp10111_set_sea_level_pressure(&dev, 0.0f) == ICP10111_ERR_PARAM,
          "invalid sea-level pressure rejected");
    CHECK(icp10111_measure(&dev, (icp10111_mode_t)8, &data) == ICP10111_ERR_PARAM,
          "invalid measurement mode rejected");
}

int main(void)
{
    printf("=== icp10111 unit tests ===\n");
    test_crc();
    test_init();
    test_errors();
    test_measurement();
    test_configuration();
    printf("=== %s (%d failure%s) ===\n", failures == 0 ? "PASS" : "FAIL",
           failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
