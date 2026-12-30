# OpenAM-TX802 changes

## 1.1.9
- Added top-level `MIDI Learn` / `Cancel MIDI Learn` and `MIDI Unlearn (CC N)` items to every parameter right-click menu (`VOLUME`, `WIDTH`, `PCM54HP 16-BIT`, and all 8 `TG` volume trims in `FM Edit`), plus an in-editor MIDI Learn status and confirmation banner (Esc or click to cancel) and live hover-bar learn status.
- Guarded Channel Mode Messages (CC 120-127) during MIDI Learn, synced learned/mapped CC changes immediately into both TX802 synth boards within the same audio block, and refreshed studio shelf and `FM Edit` controls live from active MIDI CC overrides.

## 1.1.8
- Switched Windows builds to `ClangCL` (`/O2 /clang:-O3`), added `HD63B03Y` direct ROM/RAM and banked-memory fast paths, removed 30 Hz UI timer `boardMutex_` locking in `FM Edit` overlay sync, and made `getCurrentProgram` and `getProgramName` lock-free.

## 1.1.7
- Displayed the plugin version (`v1.1.7`) in the bottom-right corner of the hover info bar, clear of the window resize grip.

## 1.1.6
- Doubled polyphony from 16 to 32 voices by default via dual stacked 16-voice TX802 motherboards with per-channel least-busy/round-robin Note On routing, exact `(channel, note)` Note Off ownership, mono-mode preservation, mirrored ROM/patch/SysEx/CC/wheel/sustain state, identical single-voice loudness, and idle sleep gating on the secondary board so it uses near-zero CPU when silent while letting release tails decay cleanly.
- Excluded `python`, `python3*`, and `pythonw` helper processes from overwriting `LastSessionState`.
- Verified the Windows VST3 binary exists and is non-empty before `pluginval` and release packaging in CI.

## 1.1.5
- Scaled the Extended Settings overlay cleanly inside compact and keyboard-hidden viewports so bottom controls never clip, and widened the `A>B` toolbar button.
- Refreshed the FM Editor overlay live at 15 Hz from host automation and MIDI CC changes, and guarded shelf and overlay buttons against right-click and Alt-click activation.
- Direct value entry parses formatted parameter values, popup menus anchor to their target controls, and resetting to default clears active MIDI CC overrides.

## 1.1.4
- Right-click and Alt-click on a toolbar button or the master volume do nothing. Before, they ran the button, moved the volume to the pointer or reset it to 0 dB.

## 1.1.3
- The portamento and pitch EG follow the firmware rate table and step laws. An octave pitch EG sweep at rate 70 took 0.034 s; it now takes the hardware time, so voices with a pitch EG move more slowly than before.
- EG rate 0 is the slowest rate, as the manual says. A rate 0 release ran faster than rates 1 and 2.
- LFO AM uses the firmware's level table and headroom clamp with the EG bias. Bias 128 at AMS 7 gave -17.7 dB instead of -8.8 dB, and full AMD with bias 255 silenced half of each LFO cycle.
- The controller pitch bias raises the pitch by the full amount (a $0555 bias now takes 440 Hz to 554.4 Hz, not 466.3 Hz).
- The FM editor and the browser fit the editor at every size, so the TG trims and the Import/Export row stay in reach. Below 800 px the toolbar scales down instead of hiding the volume slider and cutting LIM.
- The performance selector names the edit buffer that the LCD shows, and the bank list shows the patch count once.
- The data-entry legends match the panel, including ASSIGN, and key 9 reads "#&+".
- Ctrl-click on macOS opens the parameter menu, and clicks on a menu no longer change the DAC switch or the TG trims under it.
- TG trims and stereo width changes ramp over 5 ms.
- The plugin reports a 503 s tail, which covers the slowest EG release through the Post-FX rack, so offline bounces keep the whole tail.
- The SoftClip limiter passes audio below 0.70 of its ceiling unchanged, and the LIM button colour follows the limiter mode.
- Switch parameters restore as fully on or off when a session loads.
- Extended Settings no longer shows controls that the TX802 does not read.
- Standalone crash recovery checks the settings file the app writes, and validator runs no longer overwrite the last-session file.
- The README states that the ROM filename rule covers every search folder, and the Guide tab matches what the editor does.
