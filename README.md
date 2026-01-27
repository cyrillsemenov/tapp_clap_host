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

### 1. CLAP Plugin (Standalone)

You can build the signal generator as a CLAP plugin.
CLAP is supported by Reaper, Bitwig, and [other DAWs](https://cleveraudio.org/hosts-and-plug-ins/).

```bash
# Build the plugin
make plugin

# Install the plugin (defaults to ~/Library/Audio/Plug-Ins/CLAP on macOS)
make plugin-install
```

Alternatively, you can build it manually using cmake:

```bash
cd examples/clap_signal_generator
mkdir build && cd build
cmake ..
make
```

### 2. Native Emulator (Testing on PC/Mac)

Build the host app for the native TAPP emulator using the provided Makefile.

```bash
# CLAP_HEADER_ROOT and TAPP_SDK_DIR are MANDATORY
CLAP_HEADER_ROOT=path/to/clap/include TAPP_SDK_DIR=path/to/tapp/sdk make run
```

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

### 3. For `tape!` (Hardware Target)

To build the relocatable `.tapp` binary for the hardware, use the `tapp-build` tool from the SDK root.

```bash
EXTRA_CFLAGS="-Ipath/to/clap/include" ./tapp-build tapp_clap_host/app.c tapp_clap_host/examples/clap_signal_generator/plugin.c tapp_host.tapp
```

Then connect tape! to your computer and go to `settings` > `system` > `usb disk`. Create folder `apps` on the SD card and copy `tapp_host.tapp` to the `apps` folder.

## Project Structure

- `app.c`: Main host application logic (UI, Input, Audio Engine).
- `examples/`: Contains sample plugins.
- `Makefile`: Native build configuration.
