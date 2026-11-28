# ICP-10111 Driver

[![ci](https://github.com/islufan/icp10111-driver/actions/workflows/ci.yml/badge.svg)](https://github.com/islufan/icp10111-driver/actions/workflows/ci.yml)

[**English**](README.md) | [简体中文](README.zh-CN.md)

A C99 driver for the TDK ICP-10111 high-accuracy barometric pressure and temperature sensor. The ICP-10111 speaks a command-based I2C protocol rather than a register map, with the fixed 7-bit address `0x63`. The driver is decoupled from the platform through injectable write, read and delay callbacks. Protocol constants, measurement commands, CRC and the OTP pressure conversion follow the TDK datasheet.

## Features

- Fixed 7-bit I2C address `0x63`
- Four measurement modes: low power, normal, low noise and ultra-low noise
- Temperature-first and pressure-first output orders
- Product ID read-out and verification, plus four OTP calibration values
- CRC-8 verification of all three data segments
- OTP-compensated pressure in Pa, temperature in °C and altitude in m
- Sea-level pressure can be set or calibrated against a known altitude
- STM32 HAL I2C adapter
- Mock-bus unit tests that need no hardware

## Layout

```text
src/       platform-independent driver
port/      STM32 HAL I2C adapter
examples/  STM32F103 example
tests/     mock-bus unit tests
```

The original STM32 project mixed bit-banged I2C, UART printing and a rolling average into the same sensor file. This repository keeps only the sensor protocol and the physical conversion; history filtering is an application concern and stays out of the driver.

## Quick Start

The ICP-10111 is not a register-addressed device. The bus callbacks send and receive raw I2C frames; return `0` on success and non-zero on failure.

```c
static int bus_write(void *ctx, const uint8_t *buf, uint16_t len)
{
    return platform_i2c_write(ICP10111_I2C_ADDR, buf, len);
}

static int bus_read(void *ctx, uint8_t *buf, uint16_t len)
{
    return platform_i2c_read(ICP10111_I2C_ADDR, buf, len);
}

static void delay_us(void *ctx, uint32_t us)
{
    (void)ctx;
    platform_delay_us(us);
}

icp10111_t sensor;
icp10111_status_t st = icp10111_init(
    &sensor, bus_write, bus_read, delay_us, NULL);
if (st == ICP10111_OK) {
    icp10111_data_t data;
    if (icp10111_measure(&sensor,
                         ICP10111_MODE_ULTRA_LOW_NOISE_T_FIRST,
                         &data) == ICP10111_OK) {
        /* data.pressure_pa, data.temperature_c, data.altitude_m */
    }
}
```

Initialization performs a soft reset, then reads the product ID and the OTP calibration values. Each measurement sends a 16-bit command, waits for the conversion time of that mode, then reads 9 bytes and verifies all three CRC segments.

## Measurement Modes

| Mode | Command | Typical conversion time | Trade-off |
| :--- | :--- | :--- | :--- |
| `ICP10111_MODE_LOW_POWER_T_FIRST` | `0x609C` | about 2 ms | lowest power |
| `ICP10111_MODE_NORMAL_T_FIRST` | `0x6825` | about 7 ms | balanced |
| `ICP10111_MODE_LOW_NOISE_T_FIRST` | `0x70DF` | about 24 ms | low noise |
| `ICP10111_MODE_ULTRA_LOW_NOISE_T_FIRST` | `0x7866` | about 95 ms | lowest noise |

Every mode also has a `_P_FIRST` variant: `0x401A`, `0x48A3`, `0x5059` and `0x58E0`. With temperature first the stream is temperature (2 bytes) + CRC, pressure high (2 bytes) + CRC, pressure low (2 bytes) + CRC. With pressure first the pressure words come first. The pressure value uses the first three pressure data bytes; the last pressure byte is discarded, as the datasheet requires.

## OTP Pressure Conversion

During initialization the driver sends `0xC595`, the address `0x0066` and the CRC `0x9C`, then issues `0xC7F7` four times and reads two data bytes plus one CRC each. The four calibration values are stored as signed 16-bit integers.

Pressure is computed with the datasheet formula `A + B / (C + p_dout)` in Pa, temperature with `-45 + 175 / 65536 * t_dout` in °C. Applications can use `ICP10111_DEFAULT_SEA_LEVEL_PA` or call `icp10111_set_sea_level_pressure()` with a live reference.

## STM32 HAL

Add `port/` to the STM32Cube project and make sure `main.h` provides `I2C_HandleTypeDef`. The adapter uses `HAL_I2C_Master_Transmit()` and `HAL_I2C_Master_Receive()`, and converts the 7-bit address to the 8-bit form HAL expects.

```c
icp10111_hal_i2c_t bus;
icp10111_hal_i2c_bind(&bus, &hi2c1, 100);
icp10111_init(&sensor, icp10111_hal_i2c_write,
              icp10111_hal_i2c_read,
              icp10111_hal_delay_us, &bus);
```

See `examples/stm32f103_basic.c` for the complete example. Ultra-low-noise mode needs about 95 ms, so a main-loop period of 150 ms or more is reasonable.

## API

| Function | Purpose |
| :--- | :--- |
| `icp10111_init()` | Reset, verify the ID, read the OTP values |
| `icp10111_soft_reset()` | Soft reset |
| `icp10111_read_id()` | Read and verify the product ID |
| `icp10111_read_otp()` | Read and verify the four OTP values |
| `icp10111_measure()` | Trigger, wait, verify the CRC and convert |
| `icp10111_read_raw()` | Last raw values |
| `icp10111_read_data()` | Last compensated values |
| `icp10111_set_sea_level_pressure()` | Set the sea-level reference |
| `icp10111_calibrate_sea_level_pressure()` | Derive the reference from a known altitude |
| `icp10111_pressure_to_altitude()` | Convert pressure to altitude |

Status codes: `ICP10111_OK`, `ICP10111_ERR_PARAM`, `ICP10111_ERR_BUS`, `ICP10111_ERR_ID`, `ICP10111_ERR_CRC`, `ICP10111_ERR_STATE`, `ICP10111_ERR_CALIBRATION`.

## Build and Test

```bash
cmake -S . -B build -DICP10111_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

When the library is added as a subdirectory, tests are off by default.

```cmake
add_subdirectory(icp10111-driver)
target_link_libraries(my_app PRIVATE icp10111)
```

## Troubleshooting

- The product code in the ID register is bits 5:0, expected `0x08`. The upper bits are unspecified and vary per part.
- Every command is a 16-bit word; the read header is `0xC7` and the write header is `0xC6`.
- Two data bytes are always followed by one CRC byte, and the CRC covers only those two bytes.
- Reading before the conversion time has elapsed returns a NACK; keep the per-mode delays.
- The last pressure byte carries no information; the ADC value is `MMSB << 16 | MLSB << 8 | LMSB`.

## License

MIT

## References

- [TDK ICP-10111 datasheet (DS-000177)](https://product.tdk.cn/system/files/dam/doc/product/sensor/pressure/capacitive-pressure/data_sheet/ds-000177-icp-10111-v1.3.pdf)
- TDK ICP-101xx family datasheet DS-000186 Rev 1.2, used for the protocol, CRC and conversion verification
