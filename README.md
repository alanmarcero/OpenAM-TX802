# OpenAM TX802

A cycle-accurate, hardware-level software emulation of the **Yamaha TX802 FM Tone Generator** (1987–1988), built as a cross-platform **VST3** instrument and **Standalone** desktop application using C++20 and JUCE.

![OpenAM TX802](docs/screenshots/preview.png)

> **Important:** No proprietary Yamaha ROM images are distributed in this repository. To run the emulator, supply your own legally obtained **Yamaha TX802 XB224 v1.5** firmware ROM (`32 KB` `.bin` or `.zip`).

---

## Hardware Architecture Emulated

OpenAM TX802 executes the real Yamaha **XB224 v1.5** (`TEST V1.5  17-JUN-88`) 6303Y firmware on an emulated motherboard rather than approximating menus or behavior in high-level code:

- **Main CPU (`HD63B03Y` @ 2.0 MHz E-clock):** Full Hitachi 6303Y instruction set (`AIM/OIM/EIM/TIM`, `XGDX`, `ABX`, `MUL`, `TRAP`), 256-byte internal RAM (`$0040–$013F`), Timer 1 (`OCF1`/`TOF`), SCI 31,250 bps MIDI UART (`$10–$13`), Ports 1–6, and Port 6 CSR (`$21`) IS3F handshaking.
- **24 KB Battery-Backed SRAM (`IC7–IC9`):** Full `$2000–$7FFF` memory space persisted automatically in DAW project state (`.vst3` chunk) and standalone sessions, passing the real firmware's `TEST-01 RAM` hardware diagnostic.
- **Display (`HD44780A00` 2×40 Dot-Matrix LCD):** True `$1600/$1601` command/data bus, DDRAM, custom CGRAM glyphs, and authentic 5×8 electroluminescent dot-matrix rendering.
- **Sub-CPU (`HD63C03YP`) + FM Synth Silicon (`YM3609` EGM + `YM2604` OPS2):** Full decoder for all 38 parallel-port commands (`$00–$83`), 8 multitimbral Tone Generators (2 voices each = **16 voices × 6 operators**), all 32 DX7/TX802 FM algorithms, native `49,096.354 Hz` clock (`9.4265 MHz / 192`), 256-entry quarter-wave `logsin`/`exp` silicon lookup tables, 4-stage EGs, Pitch EG, Portamento, 8 independent LFOs, and active-LOW `$1C00/$1E00` Mix Bus I/II stereo crossbar.
- **DAC Stage (`Burr-Brown PCM54HP`):** Toggleable authentic 16-bit integer DAC quantization (`PCM54HP 16-BIT`) with 4-point Hermite resampling to host sample rate.
- **Clean-Room Companion Data ROM (`IC7/IC10`):** Built-in clean-room synthesis lookup tables, 11 preset microtuning scales, LCD templates, 128 6-operator FM Preset Voices (Banks A & B), and 64 stereo Factory Performances—plus optional override if you load your own IC7/IC10 data ROM.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the complete reverse-engineered memory map, pitch math, and Sub-CPU command protocol.

---

## Features & Controls

- **Unified Studio Display Bay:** Authentic 2×40 HD44780 backlit LCD paired with a live **6-Operator FM Algorithm Topology & Operator Matrix Scope** read directly from the selected TG's live SRAM edit buffer (`$2000 + tg*$200`).
- **Multitimbral TG 1–8 Strips:** Dual hardware voice-activity LEDs (16 voices total), voice code / group link (`A01`, `<- TG1`), MIDI receive channel (`OMNI` / `CH1–16`), live Mix Bus I/II routing badges (`I(L)`, `II(R)`, `I+II`), and segmented per-TG peak meters.
- **Complete 32-Key Front Panel Matrix:** Left-click for momentary presses, **right-click to latch/hold** keys (e.g., hold `ENTER` + `1–6` in Voice Edit 1 to toggle operators, or boot into Yamaha's `TEST V1.5` diagnostics via `DIAG 8+9`).
- **Quick-Browse & Live Audition:** 64-Performance dropdown browser, mouse-wheel `+1/-1` stepping over the LCD, `CHORD` audition, `PANIC` (All Notes Off), spring-return Pitch Bend & Mod wheels, 4-octave velocity-sensitive keyboard with drag-glissando, and QWERTY piano (`Z..M`).
- **Drag-and-Drop ROM & SysEx Loading:** Drop a TX802 XB224 `.bin`/`.zip` ROM or DX7/TX802 `.syx` bank straight onto the faceplate.

### ROM Setup

OpenAM TX802 automatically searches for a Yamaha TX802 XB224 v1.5 ROM (`.bin` or `.zip`) on startup in:
1. `~/Documents/OpenAM-TX802/ROMs/`
2. `~/Downloads/` (matching filenames containing `tx802`, `xb224`, or `802`)
3. Next to the plugin/executable

You can also click **LOAD ROM / SYX** or drag-and-drop the ROM file directly onto the window.

### Keyboard Shortcuts

| Key | Action |
|---|---|
| `0–9` | Numeric Keypad (`0–9`) |
| `Enter` | Hardware `ENTER` |
| `Left` / `Right` | Cursor `<` / `>` |
| `Up` / `Down` or `+` / `-` | Data Entry `+1 (YES/ON)` / `-1 (NO/OFF)` |
| `Z, S, X, D, C, V, G, B, H, N, J, M, ,` | Audition Piano (`C3–C4`) |
| `Esc` | MIDI Panic (All Notes Off) |

---

## Building from Source

### Prerequisites
- **CMake 3.22+** and a C++20 compiler (MSVC / Clang-CL / GCC / AppleClang)
- **JUCE 8** (fetched automatically via CMake `FetchContent`, or pass `-DJUCE_SOURCE_DIR=/path/to/JUCE`)

### Configure & Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Outputs:
- **VST3:** `build/OpenAM_TX802_artefacts/Release/VST3/OpenAM TX802.vst3`
- **Standalone:** `build/OpenAM_TX802_artefacts/Release/Standalone/OpenAM TX802.exe`
- **Hardware Verification Suite:** `build/test_tx802_hw` (pass path to your XB224 v1.5 `.bin` ROM to run all 6 CPU, firmware boot, `TEST-01 RAM` diagnostics, front-panel matrix, pitch calibration, and SRAM persistence tests)

---

## License

MIT License — see [LICENSE](LICENSE).

*Yamaha, TX802, and DX7 are trademarks of Yamaha Corporation. OpenAM TX802 is an independent clean-room hardware emulation project not affiliated with or endorsed by Yamaha Corporation.*
