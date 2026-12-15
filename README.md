# OpenAM-TX802

C++20 hardware-level emulator of the 1987-1988 Yamaha TX802 8-part multitimbral, 16-voice, 6-operator FM Tone Generator, packaged as a VST3, AU (macOS), and Standalone desktop application. It executes the original Yamaha `XB224` v1.5 6303Y firmware ROM on an emulated motherboard with a Hitachi HD63B03Y main CPU, 24 KB battery-backed SRAM, HD44780 2x40 dot-matrix LCD, Sub-CPU + YM3609 (EGM) + YM2604 (OPS2) FM synthesis engine, and Burr-Brown PCM54HP 16-bit DAC stage.

Unofficial preservation project: not made, endorsed, or supported by Yamaha Corporation.

> **OpenAM-TX802 vs. OpenAM-TX802-Classic:** OpenAM-TX802 is the C++20 MIT-licensed workstation build featuring a live 6-operator FM algorithm topology scope, per-TG strip telemetry (`TG 1-8`), 64-performance dropdown browser, stereo width knob, toggleable `PCM54HP 16-BIT` DAC quantization, and a built-in 4-octave keyboard. If you prefer a compact 2U classic hardware rack faceplate closely matching the physical 1987 unit (C++17, MPL-2.0, with Linux LV2 support), see [OpenAM-TX802-Classic](https://github.com/alanmarcero/OpenAM-TX802-Classic).

![OpenAM-TX802 studio workstation front panel](docs/screenshots/preview.png)

[Install plugins with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager-releases/releases/latest) | [All plugins at alanmarcero.com/plugins](https://alanmarcero.com/plugins)

## Bring your own ROM

No proprietary Yamaha ROM binaries are included in this repository. Supply your own legally dumped Yamaha TX802 `XB224` v1.5 Master OS EPROM (`IC6`, 27C256):

| File | Description | Size |
|---|---|---|
| `XB224` v1.5 `.bin` or `.zip` | Yamaha TX802 Master OS firmware EPROM (`IC6`, 27C256) | 32,768 bytes (32 KB) |
| IC7/IC10 Data ROM (optional) | Optional hardware companion Data/Preset ROM (a clean-room companion ROM is built in) | 32,768 bytes (32 KB) |

On startup, OpenAM-TX802 automatically searches:

1. `<Documents>/OpenAM-TX802/ROMs/`
2. `<Downloads>/` (filenames containing `tx802`, `xb224`, or `802`)
3. The plugin/executable directory

You can also click **LOAD ROM / SYX** or drag and drop a `.bin`, `.zip`, or DX7/TX802 `.syx` file directly onto the window.

## Emulated hardware architecture

| Subsystem | Emulated hardware | Implementation details |
|---|---|---|
| Main CPU | Hitachi `HD63B03Y` @ 2.0 MHz E-clock (`src/hw/HD63B03Y.h/.cpp`) | Complete 6303Y ISA (`AIM/OIM/EIM/TIM`, `XGDX`, `ABX`, `MUL`, `TRAP`), 256 B internal RAM (`$0040-$013F`), Timer 1 (`OCF1`/`TOF`), SCI 31,250 bps MIDI UART (`$10-$13`), Ports 1-6, and Port 6 CSR (`$21`) IS3F handshaking running unmodified `XB224` v1.5 (`TEST V1.5  17-JUN-88`). |
| Battery-backed SRAM | 24 KB SRAM (`IC7-IC9`, `$2000-$7FFF`) | Persisted automatically inside DAW plugin state and standalone sessions; passes Yamaha's `TEST-01 RAM` service diagnostic. |
| Display | `HD44780A00` 2x40 dot-matrix LCD (`src/hw/HD44780.h/.cpp`) | Live `$1600/$1601` command/data bus, DDRAM, custom CGRAM glyphs, and 5x8 dot-matrix rendering. |
| Sub-CPU and FM silicon | `HD63C03YP` + `YM3609` (EGM) + `YM2604` (OPS2) (`src/dsp/`) | Decodes all 38 parallel-port commands (`$00-$83`), 8 multitimbral Tone Generators (16 voices x 6 operators), all 32 DX7/TX802 FM algorithms, native `49,096.354 Hz` clock (`9.4265 MHz / 192`), 256-entry quarter-wave `logsin`/`exp` tables, 4-stage EGs, Pitch EG, Portamento, 8 independent LFOs, and active-low `$1C00/$1E00` Mix Bus I/II stereo crossbar. |
| DAC stage | Burr-Brown `PCM54HP` | Toggleable 16-bit integer DAC quantization (`PCM54HP 16-BIT`) with 4-point Hermite resampling to any host sample rate. |
| Companion Data ROM | Built-in clean-room `IC7/IC10` (`src/hw/CompanionDataRom.h/.cpp`) | Supplies synthesis lookup tables, 11 microtuning scales, LCD templates, 128 6-op FM Preset Voices (Banks A & B), and 64 stereo Factory Performances, overridable with your own IC7/IC10 dump. |

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the reverse-engineered memory map, pitch math, and Sub-CPU command protocol.

## Front panel and controls

- Unified display bay pairing the 2x40 HD44780 LCD with a live 6-operator FM algorithm topology and operator matrix scope read straight from the selected TG's live SRAM edit buffer (`$2000 + tg * $200`).
- Multitimbral TG 1-8 strips with dual hardware voice-activity LEDs (16 voices total), voice/group link indicators (`A01`, `<- TG1`), MIDI receive channel (`OMNI` / `CH1-16`), Mix Bus I/II routing badges (`I(L)`, `II(R)`, `I+II`), and per-TG peak meters.
- Full 32-key front panel matrix: left-click for momentary presses, right-click to latch/hold keys (for example, hold `ENTER` + `1-6` in Voice Edit 1 to toggle operators, or press `DIAG 8+9` to boot Yamaha's `TEST V1.5` diagnostics).
- 64-Performance dropdown browser, mouse-wheel `+1/-1` stepping over the LCD, `CHORD` audition, `PANIC`, `VOLUME` and stereo `WIDTH` knobs, spring-return Pitch Bend and Mod wheels, 4-octave velocity keyboard with drag-glissando, and QWERTY shortcuts:

| Key | Action |
|---|---|
| `0-9` | Numeric keypad (`0-9`) |
| `Enter` | Hardware `ENTER` |
| `Left` / `Right` | Cursor `<` / `>` |
| `Up` / `Down` or `+` / `-` | Data Entry `+1 (YES/ON)` / `-1 (NO/OFF)` |
| `Z, S, X, D, C, V, G, B, H, N, J, M, ,` | Audition keyboard (`C3-C4`) |
| `Esc` | MIDI Panic (All Notes Off) |

## Building from source

Requires CMake 3.22+ and a C++20 compiler (MSVC, Clang-CL, GCC, or AppleClang). Formats default to VST3 and Standalone, plus AU on macOS. JUCE 8.0.9 is fetched from GitHub unless `-DJUCE_SOURCE_DIR=/path/to/JUCE` is set.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Outputs are written under `build/OpenAM_TX802_artefacts/Release/` (`VST3/OpenAM-TX802.vst3`, `AU/OpenAM-TX802.component` on macOS, and `Standalone/OpenAM-TX802`).

### Running tests

```bash
./build/test_tx802_hw /path/to/XB224_v1.5.bin
```

Runs the 6-part hardware test suite covering CPU instructions, firmware boot, `TEST-01 RAM` diagnostics, front-panel matrix, pitch calibration, and SRAM persistence.

## License

Licensed under the [MIT License](LICENSE). Yamaha, TX802, and DX7 are trademarks of Yamaha Corporation and are used solely for factual reference.
