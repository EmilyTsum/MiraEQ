# MiraEQ for Linux

MiraEQ runs as an LV2 plugin in PipeWire’s filter-chain or another LV2 host.
The default preset, `j813-rich`, is tuned for the MacBook Air M5 (J813).
Use `urn:j813:miraeq:2ch` for stereo or `urn:j813:miraeq:12ch` for a 12-channel graph.

## Install

Download the [Linux archive](https://github.com/EmilyTsum/MiraEQ/releases/tag/linux-v0.1.0) for your CPU. From the extracted directory, run:

```sh
mkdir -p ~/.lv2
cp -R lib/lv2/j813-miraeq.lv2 ~/.lv2/
```

Rescan plugins in your host and select **j813 MiraEQ speaker engine (2 ch)** for stereo.
Installing the bundle leaves system audio routing unchanged. If your distribution
already supplies this plugin, use only one copy of the bundle to avoid duplicate URIs.
Keep your device’s speaker protection and crossover in place.

## Build and test

From the repository root, with a C11 compiler, CMake 3.16+, pkg-config,
LV2 headers (`lv2-dev` on Ubuntu, `lv2` on Arch Linux) and Python 3 for tests:

```sh
cmake -S linux -B build/linux -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_LIBDIR=lib
cmake --build build/linux
(cd build/linux && ctest --output-on-failure)
cmake --install build/linux --prefix "$PWD/build/stage"
```

Use `build/stage` in place of the extracted directory above. The JSON files
under `share/j813/miraeq` describe the ports and presets. Defaults are compiled
into the plugin. After editing `linux/schema/controls.json` or `linux/presets/`,
run `python3 linux/gen-lv2.py` and rebuild.

To compare the shared DSP stages with the Swift sources in this checkout,
install Ninja and Swift for Linux, then run:

```sh
SWIFTC="$(command -v swiftc)" linux/test/compare.sh
```
