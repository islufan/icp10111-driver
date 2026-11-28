# Changelog

All notable changes to this project are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.0.0] - 2026-11-28

First public release. The public API is stable from this version on.

### Added

- Platform-independent bus: write, read and microsecond-delay callbacks injected by the caller
- Command-based protocol on the fixed address `0x63`, with the write header `0xC6` and the read header `0xC7`
- Four measurement modes (LP / N / LN / ULN), each with a temperature-first and a pressure-first command
- Product ID read-out and verification against the `0x08` product code
- OTP calibration read-out (`0xC595` / `0x0066` / `0xC7F7`) with CRC on every value
- CRC-8 (polynomial `0x31`, init `0xFF`, no reflection, no final XOR) over all three data segments
- Datasheet pressure conversion `A + B / (C + p_dout)` with the OTP-derived `s1`, `s2`, `s3` auxiliary values
- Temperature conversion `-45 + 175 / 65536 * t_dout`
- Altitude conversion and sea-level pressure calibration from a known altitude
- STM32 HAL I2C adapter in `port/`
- STM32F103 example in `examples/`
- Mock-bus unit tests covering CRCs, the 9-byte layout in both orders, the OTP conversion, mode validation and parameter guards
- GitHub Actions workflow building and testing on Ubuntu

### Fixed

- `(uint8_t)0xC595` style casts truncated a constant and trip MSVC `C4310`, which is an error under `/W4 /WX`. The byte extraction now masks explicitly with `0xFF`.

### Notes

- The driver is not thread-safe; guard a shared `icp10111_t` instance if several tasks use it.
- Business-level filtering such as a rolling pressure average is deliberately left to the application.
