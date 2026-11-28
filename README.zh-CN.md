# ICP-10111 驱动

[English](README.md) | **简体中文**

[![ci](https://github.com/islufan/icp10111-driver/actions/workflows/ci.yml/badge.svg)](https://github.com/islufan/icp10111-driver/actions/workflows/ci.yml)

面向嵌入式 C99 的 ICP-10111 高精度气压与温度传感器驱动。ICP-10111 使用命令型 I2C 协议，器件地址为 `0x63`，驱动通过可注入的发送、接收和延时回调与平台解耦。协议常量、测量命令、CRC 和 OTP 压力换算依据 TDK 官方数据手册实现。

## 特性

- 固定 7 位 I2C 地址 `0x63`
- 支持低功耗、普通、低噪声和超低噪声四种测量模式
- 支持温度优先和压力优先两种输出顺序
- 读取并校验产品 ID 和四个 OTP 校准参数
- 校验温度、压力高位和压力低位三段 CRC-8
- 按 OTP 完成压力补偿，输出 Pa、℃ 和海拔 m
- 可设置或根据已知海拔校准海平面压力
- STM32 HAL I2C 适配层
- 不需要硬件的 mock 单元测试

## 项目结构

```text
src/       平台无关驱动
port/      STM32 HAL I2C 适配层
examples/  STM32F103 使用示例
tests/     mock 单元测试
```

原 STM32 工程把软件 I2C、串口打印和历史平均放在同一个传感器文件中。新工程只保留传感器协议和物理量换算，压力历史平均等业务滤波由应用层决定，避免驱动固定占用 20 个浮点历史样本。

## 快速开始

ICP-10111 不是按寄存器地址读写的器件。总线回调直接发送或接收 I2C 数据帧，返回 `0` 表示成功，非 `0` 表示失败。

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
        /* data.pressure_pa、data.temperature_c、data.altitude_m */
    }
}
```

初始化会执行软复位、读取产品 ID 和 OTP 校准参数。每次测量发送一个 16 位命令，等待对应模式的转换时间，再读取 9 字节结果并完成三段 CRC 校验。

## 测量模式

| 模式 | 命令 | 典型转换时间 | 噪声与功耗取向 |
| :--- | :--- | :--- | :--- |
| `ICP10111_MODE_LOW_POWER_T_FIRST` | `0x609C` | 约 2 ms | 低功耗 |
| `ICP10111_MODE_NORMAL_T_FIRST` | `0x6825` | 约 7 ms | 平衡 |
| `ICP10111_MODE_LOW_NOISE_T_FIRST` | `0x70DF` | 约 24 ms | 低噪声 |
| `ICP10111_MODE_ULTRA_LOW_NOISE_T_FIRST` | `0x7866` | 约 95 ms | 最低噪声 |

每种模式都有 `_P_FIRST` 版本，命令分别为 `0x401A`、`0x48A3`、`0x5059` 和 `0x58E0`。温度优先结果顺序为温度两字节、CRC、压力高两字节、CRC、压力低两字节、CRC。压力优先时压力数据在前，温度数据在后。压力原始值使用压力高 3 个数据字节，最后一个压力低字节按照数据手册规定忽略。

## OTP 压力换算

初始化阶段按数据手册顺序发送 `0xC595`、地址 `0x0066` 和 CRC `0x9C`，随后四次发送 `0xC7F7` 并读取两个字节和一个 CRC。四个校准值保存为有符号 16 位整数。

驱动使用数据手册中的 `A + B / (C + p_dout)` 公式计算 Pa，温度使用 `-45 + 175 / 65536 * t_dout` 公式计算摄氏度。应用可以使用 `ICP10111_DEFAULT_SEA_LEVEL_PA` 作为标准海平面压力，也可以调用 `icp10111_set_sea_level_pressure()` 设置实时参考值。

## STM32 HAL

将 `port/` 加入 STM32Cube 工程，并确保 `main.h` 能提供 `I2C_HandleTypeDef`。适配层使用 `HAL_I2C_Master_Transmit()` 和 `HAL_I2C_Master_Receive()`，地址会自动从 7 位格式转换为 HAL 所需的 8 位格式。

```c
icp10111_hal_i2c_t bus;
icp10111_hal_i2c_bind(&bus, &hi2c1, 100);
icp10111_init(&sensor, icp10111_hal_i2c_write,
              icp10111_hal_i2c_read,
              icp10111_hal_delay_us, &bus);
```

完整示例见 `examples/stm32f103_basic.c`。超低噪声模式转换约 95 ms，主循环周期可以设置为 150 ms 或更长。

## API

| 函数 | 作用 |
| :--- | :--- |
| `icp10111_init()` | 复位、校验 ID、读取 OTP |
| `icp10111_soft_reset()` | 执行软复位 |
| `icp10111_read_id()` | 读取并校验产品 ID |
| `icp10111_read_otp()` | 读取并校验四个 OTP 参数 |
| `icp10111_measure()` | 触发测量、等待、CRC 校验和物理量换算 |
| `icp10111_read_raw()` | 获取最近一次测量的原始值 |
| `icp10111_read_data()` | 获取最近一次测量的补偿数据 |
| `icp10111_set_sea_level_pressure()` | 设置海平面参考压力 |
| `icp10111_calibrate_sea_level_pressure()` | 使用已知海拔校准海平面压力 |
| `icp10111_pressure_to_altitude()` | 将压力换算为海拔 |

## 构建和测试

```bash
cmake -S . -B build -DICP10111_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

作为子目录集成时，测试默认关闭。

```cmake
add_subdirectory(icp10111-driver)
target_link_libraries(my_app PRIVATE icp10111)
```

## 许可

MIT

## 参考资料

- [TDK ICP-10111 数据手册（DS-000177）](https://product.tdk.cn/system/files/dam/doc/product/sensor/pressure/capacitive-pressure/data_sheet/ds-000177-icp-10111-v1.3.pdf)
- TDK ICP-101xx 系列数据手册 DS-000186 Rev 1.2（协议、CRC 与换算公式的核对依据）
