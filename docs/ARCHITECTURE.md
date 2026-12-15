# OpenAM TX802 Hardware Architecture

This document summarizes the hardware architecture reverse-engineered directly from the **Yamaha TX802 Master OS ROM (`XB224` v1.5, IC6 27C256)** and implemented in `OpenAM-TX802`.

## 1. Master CPU — Hitachi HD63B03Y (2.0 MHz E-Clock)

- **Reset Vector (`$FFFE`):** `$8000`
- **Timer 1 OCF1 (`$FFF4`):** `$80A0` — `OCR1` advances by `$07D0` (`2000` E-cycles = exact **1.000 ms** tick)
- **Timer 1 TOF (`$FFF2`):** `$816F` — Drives LCD blink cadence (`$E3/$E4`)
- **SCI MIDI UART (`$FFF0`):** `$8115` — 31,250 bps hardware serial port (`$10` RMCR = `$24`, `$11` TRCSR1 = `$3B`, `$12` RDR -> RX ring `$5CF0–$5E7F`, `$13` TDR <- TX ring `$5E80–$5EE3`)
- **TRAP (`$FFEE`):** `$8197` — Illegal opcode/address handler (`"Trap error! "`)
- **Internal RAM:** 256 bytes (`$0040–$013F`)

## 2. Memory Map & Bank Select (`$1200`)

| Address | Hardware | Notes |
|---|---|---|
| `$0000–$0027` | HD63B03Y On-Chip I/O | Ports 1–6, Timer 1/2, SCI UART, Port 6 CSR (`$21`) |
| `$0040–$013F` | On-Chip RAM | 256 bytes |
| `$1000` | Front-Panel Switch Matrix (Read) | Active-HIGH 8-bit column read; row selected via Port 2 (`$01/$03`: `$FE, $FD, $FB, $DF`) |
| `$1200` | Bank Select Latch (Write) | Maps `$6000–$7FFF`: `$00`=IC9 SRAM, `$10–$13`=IC7/IC10 Data/Preset ROM, `$20–$3F`=Cartridge |
| `$1600 / $1601` | HD44780 2×40 LCD | `$1600` Command/Status (bit 7 = busy), `$1601` Data (DDRAM & CGRAM read/write) |
| `$1C00` | Analog Mix Bus I Latch (Write) | Active-LOW bitmask (`bit i = 0` routes TG `i+1` to Mix Bus I / Left) |
| `$1E00` | Analog Mix Bus II Latch (Write) | Active-LOW bitmask (`bit i = 0` routes TG `i+1` to Mix Bus II / Right) |
| `$2000–$3FFF` | SRAM IC7 (8 KB) | TG 1–8 Voice Edit Buffers (`$2000 + tg*$0200`), Active Microtuning tables (`$3000–$37FF`), Active Performance (`$3800–$3991`), Internal Additional Voice Params (`$39E6–$4065`) |
| `$4000–$5FFF` | SRAM IC8 (8 KB) | 64 Internal Performances (`$4066–$5565`, 84 bytes each), System Setup (`$565C–$5669`), MIDI Ctrl/PC tables, 2 User Microtunings (`$5764–$5963`), LCD shadow (`$5C00–$5C9F`), Stack (`$5FFF`) |
| `$6000–$7FFF` | Banked Window (8 KB) | Bank `$00`: SRAM IC9 (64 Internal Packed Voices × 128 B); Banks `$10–$11`: Data Tables/Templates/Microtunings; Banks `$12–$13`: 128 Preset Voices (Bank A & B) |
| `$8000–$FFFF` | Program ROM (`XB224` IC6) | 32 KB Master OS EPROM (27C256) |

## 3. Sub-CPU Parallel Port Protocol (`$15 / $17 / $21`)

- `$D753` (Command): Waits for `$21` bit 7 (`IS3F`), clears `$15` bit 7, writes command byte to `$17`.
- `$D75E` (Data): Waits for `$21` bit 7 (`IS3F`), sets `$15` bit 7, writes data byte to `$17`.
- All 38 commands (`$00..$83`) are decoded directly in `YM2604_OPS2`:
  - Operator/Voice Upload: `$0E` (select op 0..5 = OP6..OP1), `$0F` (select TG + Osc Sync), `$00` (EG R1–R4), `$04` (EG L1–L4), `$08` (16-bit log freq, bit 0 = fixed mode), `$0A` (detune), `$0B` (carrier/AMS/KRS), `$1E/$1F` (per-voice Algorithm 0..31 & Feedback 0..7)
  - TG Parameters (`$4F` selects TG 0..7): `$20` (TG group map), `$28..$2F` (TG 1–8 front-panel LEDs), `$30/$32/$36/$38/$39/$40/$41/$4C` (LFO), `$3A` (Master Tune + Transpose), `$47/$49/$4A/$4B/$4D` (Portamento & Poly/Mono), `$50` (Pitch Bend), `$52` (Mod Wheel/Foot/Breath/Aftertouch depths), `$57` (TG Output Volume)
  - Real-Time Voice Control (`$72` selects voice 0..15): `$60/$68/$7D` (Pitch EG), `$71` (Key-Off `$42` / Fast Damp `$43`), `$73/$74` (Target & Start Pitch), `$75` (6-op Note Attenuation `0x04..0xFF`), `$7B` (Micro-Detune), `$7E/$7F` (Release/Reset), `$80/$81/$82/$83` (Key-On batch commit)

## 4. Exact YM2604 (OPS2) Frequency Calibration

- Master sample rate: $f_s = 9{,}426{,}500 / 192 = 49{,}096.354\text{ Hz}$
- Log-pitch scale: **$4096$ (`$1000`) counts per octave**
- Zero reference: $f_0 = f_s / 2^{17} = 0.374575\text{ Hz}$, yielding:
  $$f(P) = \frac{f_s}{2^{17}} \cdot 2^{P / 4096}$$
- Verified constants from `XB224`:
  - Fixed 1.000 Hz = `$16AC` (`+ $3526` per decade = $\log_2(10)\cdot 4096$)
  - Ratio 1.00 base offset = `$232C`, Master Tune center (`$40`) = `$1558`, A4 (MIDI 69) note pitch = `$6AA8` -> sum = `$A32C` = **440.0 Hz**
- Output stage: 256-entry Yamaha quarter-wave `logsin` and `exp` lookup tables -> per-TG **Burr-Brown PCM54HP** 16-bit integer DAC quantization -> `$1C00/$1E00` stereo Mix Bus I/II crossbar -> 4-point Hermite resampler to host sample rate.
