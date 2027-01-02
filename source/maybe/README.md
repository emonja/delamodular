# De la Modular / MAYBE 2.0.0
10 HP. Windows x64, tested against VCV Rack Free 2.6.6 on Sombra.

## Installation
Close Rack and run Install-Maybe.cmd from the extracted folder. It checks the package hash and copies only MAYBE. Alternatively, put the unopened .vcvplugin from packages into %LOCALAPPDATA%\Rack2\plugins-win-x64 and launch Rack. Search for MAYBE.

## Playing
Patch one clock or gate into 01. Each unpatched row receives the nearest patched gate above it. A new cable starts a new group. Inputs are monophonic. A gate rises at 1 V and releases at 0.1 V. Accepted outputs follow the incoming voltage for the gate duration. A short pulse stays short. LEDs fade so you can see it.

IND (up) makes five independent decisions on rising edges. Row probability equals row chance times master chance. Both default to 50% and 100% respectively.
EXCL (down) draws at most one winner from rows rising on the same sample. Master sets the probability of making a draw. Row chance sets the relative weight. A single eligible row with positive weight wins every draw. Zero weight excludes a row. All zero means silence. A winner holds the slot until its gate ends. New edges during that time are discarded. Mode and knob changes apply to future decisions. Previously accepted gates finish normally.

Each CV input adds 10 percentage points per volt to its knob, limited to 0-100%. Set the knob to 50% for full travel from -5 to +5 V.

## Maybe-Memory.vcv
Needs Pitch 2.0.1, Narrow 2.0.3 and standalone Ontological 2.0.3. Save your current patch first. Hold Pitch AUDITION for 15-30 seconds or feed Narrow a live signal. Monitor Narrow MIX OUT at low gain through your own audio module. No audio device is selected in the patch.
Ontological POS 1 feeds MAYBE 01, giving longer recording windows than the metronome's 1 ms clock. CLK OUT advances Narrow. MAYBE 01-04 control Narrow REC CV. Output 05 stays unplugged. Each time 05 wins, none of the four buffers gets new audio from this draw. Playback continues. Try switching to IND or turning master chance down to zero to freeze the current memories.

## Source
Use the Rack 2 SDK with RACK_DIR set, then make -j3 dist inside DeLaModularMaybe. The Windows test in tests/check-win.cpp loads the extracted plugin DLL from DeLaModularMaybe/plugin.dll. Run with the Rack installation on PATH. The panel is outlined, with the pig clipped to the artboard. The original Illustrator export is unchanged.
