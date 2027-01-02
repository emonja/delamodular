# DeLaModular Encoders — Baudot and Samuel

Two text-driven sequencers for VCV Rack 2. Each is 20 HP. Clock one unit on each rising edge. The text is the score; there is no quantizer, pitch or musical meter.

## Installation (Windows x64)

Close Rack. Copy the included `DeLaModularEncoders-2.0.1-win-x64.vcvplugin` into your Rack 2 user folder's `plugins-win-x64` directory, then restart Rack. Search the module browser for DeLaModular, Baudot or Samuel. If Rack is already open, do not overwrite its loaded DLL.

The package uses its own plugin slug, **DeLaModularEncoders**, so it does not overwrite Narrow, Ontological, Pitch or Maybe. Version 2.0.1 removes the Samuel SPACE parameter, CV attenuverter and input, with the original clock and output indices preserved. The manifest follows the existing Narrow project's proprietary license setting; distribution terms can be changed by the author.

Both modules use the author's final outlined SVG artwork. The editable Illustrator masters are unchanged.

## Shared operation

- Click in the black text display to type, select, or paste text. Multiline text is accepted.
- Input text is saved in the Rack patch.
- Edits are encoded outside the audio thread and applied at the next end-of-cycle. Before starting playback or following RESET, the newest text is used immediately.
- CLOCK IN: rising edge advances one code unit. CLOCK THRU: unchanged input voltage.
- RESET: aborts the current cycle, clears gate and triggers, and prepares the first unit for the next clock.
- TRIG, DOT, DASH and EOC are 10 V, 1 ms pulses. GATE is 0 or 10 V.
- EOC fires on the clock boundary at the end of a complete text cycle, coincident with the next cycle's first unit.
- If the clock stops while a clock-counted gate is high, it remains high until clock resumes, reset is received, or the clock cable is removed.
- The text buffer is limited to 16 KiB. Letters are folded to uppercase; common Latin accents are folded to their base letters and smart punctuation is normalized. Unsupported characters become question marks rather than disappearing.

## Baudot

The encoder uses ITA2 (International Telegraph Alphabet No. 2), five data bits transmitted LSB first, without serial start/stop bits.

- 1 bit: TRIG and GATE; 0: neither.
- Spaces are encoded as 00100, not as empty time.
- FIGS/LTRS shifts are real five-bit events. A text ending in FIGS appends LTRS so the loop starts in a consistent state.
- Newline produces CR followed by LF. Numerals and standard ITA2 punctuation are supported; ! and & use common national figure assignments. Other unsupported characters are mapped to ?.
- GATE LENGTH: 1–100% of the most recently measured clock period. Before two clock edges have been received, the initial fallback period is 250 ms.
- LENGTH CV: bipolar, additive, 1 V = 10 percentage points with amount at full positive. CV AMOUNT inverts or attenuates this contribution.
- SPLIT: each 1 gets an individually articulated gate, including adjacent ones.
- TIE: gate remains high across adjacent 1 bits (including across characters and, if text is unchanged, across the loop boundary). The final bit in a run gets the chosen percentage. TRIG still fires for every 1.
- The lower display shows the current character/shift and five data bits, with the active bit highlighted.

## Samuel

The encoder uses International Morse; one clock interval equals one dot unit.

- Dot = 1 unit, dash = 3 units, element gap = 1.
- Character gap = 3 units; word gap = 7 units. All durations are fixed and counted from the incoming clock.
- Consecutive whitespace in a text is treated as a word separator; a seven-unit word gap always follows the last character before looping.
- TRIG fires at every dot or dash onset. DOT and DASH fire only at the corresponding onset. GATE follows the exact clock-counted Morse signal.
- The lower display shows the active character, Morse elements, and current unit/segment length.

## Build

From an MSYS2 MinGW64 shell on Windows (with the VCV Rack 2 SDK installed):

```sh
make RACK_DIR=/c/VCV/sdk/Rack-SDK -j2
make RACK_DIR=/c/VCV/sdk/Rack-SDK dist
```

Alternatively, from PowerShell on Sombra use `build-windows.ps1` with the appropriate SDK and MinGW paths. This uses the native compiler and creates the Zstandard-compressed tar package directly, avoiding the MSYS shell.

For macOS, use the Rack 2 SDK matching your target architecture and build with `make RACK_DIR=/path/to/Rack-SDK dist`. Build separately for each supported architecture as needed.

## Tests

`tests/test_telegraph.cpp` checks encoding, shift codes, bit ordering, ties, fixed Morse timing, loop boundaries, and CV mappings. `tests/test_panels.cpp` checks both SVGs using the SDK's NanoSVG parser at Rack's 75 DPI.

The Windows plugin DLL was compiled and its entry point inspected against the installed Rack SDK. Both standalone tests passed, including 300 × 379.429 px panel dimensions. Interactive in-Rack operation and macOS binaries are not verified in this build.

## Standards references

- ITU-T Recommendation S.1, International Telegraph Alphabet No. 2: https://www.itu.int/rec/T-REC-S.1
- ITU-R Recommendation M.1677-1, International Morse code: https://www.itu.int/rec/R-REC-M.1677

The code implements original sequencer behavior; the tables correspond to the respective established communications alphabets.

