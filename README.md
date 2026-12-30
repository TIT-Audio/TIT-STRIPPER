# TIT STRIPPER

**Download all TIT Audio plugins / Descarga todos los plugins de TIT Audio: <https://tit-audio.github.io/>**

**Free channel strip (VST3 for Windows and macOS, AU for macOS)** with three modules in one plugin: **Gate/Expander**, **TIT COMP** (the compressor with all its modes) and **TIT Q** (the 32-band dynamic equaliser with spectral dynamics). Reorder the modules as you like and save the whole strip as a preset. No registration, no ads, no limits.

![TIT STRIPPER, compressor module](docs/tit-stripper-comp.jpg)

![TIT STRIPPER, gate / expander module](docs/tit-stripper-gate.jpg)

## How it works
- The top bar shows the three modules in chain order. Each has an **On/Off** button, a name button that shows its window and two arrows **< >** to move it in the chain. All six orders are allowed.
- **Presets** of the whole strip (three modules, On/Off and order): drop-down, *Save* button and the `...` menu to save or load anywhere (USB drive, cloud) or open the presets folder (`Documents/TIT STRIPPER/Presets`, `.titstrip`). "Initialize" restores factory values. Each module keeps its own presets too.
- **Sidechain**: one external sidechain input per instance, shared; the gate, the compressor and the dynamic EQ bands each choose internal or external.
- Every control of the three modules can be automated from the DAW (names start with `Gate`, `Comp`, `EQ`).
- The latency reported to the DAW is the sum of the active modules (oversampling, lookahead).

## Start-up settings (config file)
The `...` menu has **Start order for new instances**, **Use the current order as start order** and **Open the settings file**. They are saved in `config.txt`, which you can also edit by hand:

    order = EQ, GATE, COMP

- `order`: order of the three modules for a new instance (`GATE`, `COMP`, `EQ`, left to right). If the line is missing or invalid, the default `GATE, COMP, EQ` is used.

Location: Windows `%APPDATA%\TIT Audio\TIT STRIPPER\`, macOS `~/Library/Application Support/TIT Audio/TIT STRIPPER/`. Existing projects keep their own saved order and state.
Factory start: Gate and Comp off, EQ on (no bands, transparent), order Gate > Comp > EQ.

## Modules
- **Gate/Expander**: threshold, range (up to 90 dB), ratio (1:1 to infinity = hard gate), attack, hold, release, hysteresis, lookahead (up to 10 ms), high-pass and low-pass detection filters with slopes from 6 to 96 dB/oct, 3-band graphic EQ with spectrum analyser, stereo link, internal/external sidechain and **SC Listen**. Curve display with the working point and a reduction meter.
- **TIT COMP**: modes Clean, VCA, FET, FET B, TUBE, FAIR, MU, DXX, DIGITAL, UPWARD, SL and AP, each with its own measured saturation and colour (no switch), plus an **Input** knob (-20 to +20 dB, before everything; Autogain listens before it, Auto Threshold after it), Autogain, Auto Threshold, A/B, undo/redo, a sidechain EQ with RTA or FFT meter and an editable knee graph (no text on it). FAIR starts with Input Gain at 0 and Time Constant 1. Knobs with fixed positions (VCA attack, release and ratio; FET ratio; FAIR time constant; AP ratio) only take the values of the reference. In VCA with ratio 2:1 and a slow attack, the slope and knee follow the threshold as measured (close, not identical). See the TIT-COMP repository.
- **TIT Q**: 32 dynamic bands (gain and dynamic range up to ±30 dB), spectral dynamics (SP) with a level line on the THR knobs (its refresh speed is set in Settings), character bands (the SP of BOOBTEC follows the real curve, including the dip in the mids), mouse-wheel slope on Low/High Cut and minimum / linear / mixed phase. The band **Solo** has almost vertical sides and follows the Q over its whole range, curves with their own shape (shelves, tilt, BOOBTEC, TIT SKY) are heard with their shape, and a **Solo gain** box (-30 to +30 dB: wheel, one click to type, double-click for 0) sets the listening level. The interface runs at 30 frames per second by default (30 or 60 in Settings), the spectrum opacity can be changed in Settings and the analyser no longer stalls when the host renders faster than real time. See the TIT-Q repository.

## Install
Download the latest build from *Actions* → artifact `TITSTRIPPER-all`, copy `TIT STRIPPER.vst3` to your VST3 folder and rescan in your DAW.
Unsigned macOS builds: `xattr -cr "TIT STRIPPER.vst3"` (or `.component`).

## Build from source
`cmake -B build && cmake --build build --config Release --target TITSTRIPPER_VST3`. Needs CMake 3.22+ and a C++17 compiler; JUCE 8 is downloaded automatically.
Layout: `strip/` chain and window, `gate/`, `comp/`, `q/` modules, `common/` shared code, `tests/` core tests (no JUCE) and `tests/headless/` a JUCE test of the full chain, compiled by hand.

## License
Free software under the **GNU AGPLv3** (see `LICENSE`), built with JUCE 8. The source code is in this repository.
All trademarks belong to their owners; TIT STRIPPER is not affiliated with or endorsed by anyone.

---

## Resumen en español
TIT STRIPPER es un channel strip gratuito (VST3 y AU) con Gate/Expander, TIT COMP (doce modos) y TIT Q (32 bandas) en un solo plugin, con el orden de los módulos configurable y presets de todo el conjunto. El módulo TIT Q incluye las novedades de TIT Q: Solo de banda con lados casi verticales y ganancia de escucha, SP de BOOBTEC que sigue la curva real, 30 fps por defecto y opacidad del espectro en Ajustes. El menú `...` permite elegir el orden con el que arrancan las instancias nuevas (se guarda en `config.txt`). Licencia AGPLv3.
