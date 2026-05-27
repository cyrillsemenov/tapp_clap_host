# TAPP CLAP Host

A simple CLAP host implementation for the `tape!`.

## Overview

The host currently supports:
- Plugins are statically linked.
- Stereo audio support with sample-accurate parameter modulation.
- MIDI Note On/Off events are translated to CLAP note events.
- Automatic parameter discovery.
- Real-time parameter value display.

## Example Plugin: Signal Generator

Included is a sample plugin `clap_signal_generator` located in `examples/`.
It is a simple synthesizer featuring:
- **Oscillators**: Sine, Triangle, Sawtooth, Square.
- **Parameters**:
    - `Frequency`: Oscillator pitch (automatable).
    - `Shape`: Waveform selection.
    - `Width`: Pulse width / timbre control.
    - `Amplitude`: Output level.

## Building

```bash
./sdk/tapp-build app.c examples/clap_signal_generator/plugin.c tapp_clap_host.tapp
```

Then connect tape! to your computer and go to `settings` > `system` > `usb disk`. Create folder `apps` on the SD card and copy `tapp_clap_host.tapp` to the `apps` folder.

CLAP headers are vendored under `clap/`.

**Controls:**
- **Encoder**: Adjust Parameter Value.
- **Btn 5 (Right)**: Select Next Parameter.
- **Btn 4 (Left)**: Select Previous Parameter.
- **Btn 2 + 3**: Reset parameter value to default.
- **Btn 1**: Fine adjust parameter value.

**Parameter Handling:**
- **Stepped/Enum**: Adjusted in integer steps (1 click = 1 step).
- **Periodic**: Values wrap around (e.g. Phase).
- **Hidden**: Automatically filtered from list.
- **ReadOnly**: Visible but locked.

## Project Structure

- `app.c`: Main host application logic (UI, Input, Audio Engine).
- `clap/`: Vendored CLAP API headers (from free-audio/clap).
- `examples/clap_signal_generator/plugin.c`: Sample synth plugin compiled into the .tapp.
- `sdk/`: TAPP SDK (submodule).
