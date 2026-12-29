# Build and flash

[Project overview](../README.md) · [Bench guide](bench.md)

Use Python 3.11+, Pillow (tested with 12.3.0), Arduino CLI 1.5.1 and the Espressif ESP32 board package 3.3.11. Use the supported **ESP32S3 Dev Module** configuration in `tools/build.py`. The script creates complete Arduino sketches locally. No IDE is required.

## Install the dependencies

Run the following from the repository root with Arduino CLI on your PATH. Use a dedicated Python environment if needed. The commands install packages on your machine.

```sh
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install Pillow==12.3.0
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.11 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli lib install "esp-lib-utils@0.2.3" "ESP32_IO_Expander@1.1.1" "ESP32_Display_Panel@1.0.4" "lvgl@8.4.0" --no-deps
```

The tested installation already had these packages. Check installed versions with `arduino-cli core list` and `arduino-cli lib list`. The volume build uses the Montserrat Medium font in the [LVGL 8.4.0 source tree](https://github.com/lvgl/lvgl/tree/v8.4.0). If the library package omits `scripts/built_in_font/Montserrat-Medium.ttf`, use `--lvgl /path/to/lvgl-8.4.0` for the font. Arduino CLI still needs the library installed.

## Compile

```sh
python3 tools/build.py volume
python3 tools/build.py relays
python3 tools/build.py stages
```

Alternatively run `python3 tools/build.py all`. Use `--stage-only` to inspect the prepared sketches in `build/<mode>/kg_<mode>/`. Set `ARDUINO_CLI` or pass `--cli` to choose a different executable. Use `--config-file` for an existing CLI installation. The default font lookup starts at `~/Documents/Arduino/libraries/lvgl`.

Each sketch combines [common files](../firmware/common/) with the [volume](../firmware/volume/) or [diagnostic](../firmware/diagnostics/) source. The diagnostics share one sketch. The build tool selects individual relay or four-channel stage operation. Leave the GPIO and link flags unchanged.

## Upload to this module

Disconnect V2 completely and leave only USB connected to Viewe. Check the detected board and substitute its serial device below. Back up any existing firmware and settings you need before uploading. A full upload can replace the bootloader and partition layout.

```sh
arduino-cli board list
mode=volume
port=/dev/REPLACE_WITH_YOUR_DEVICE
fqbn='esp32:esp32:esp32s3:FlashSize=16M,FlashMode=qio,PSRAM=opi,USBMode=hwcdc,CDCOnBoot=cdc,PartitionScheme=app3M_fat9M_16MB'
arduino-cli upload --port "$port" --fqbn "$fqbn" --input-dir "build/$mode/out" "build/$mode/kg_$mode"
```

Use the same CLI configuration for build and upload. Select `relays` or `stages` instead of `volume` when needed. The target uses hardware USB CDC on boot, QIO flash and OPI PSRAM. The file `kg_<mode>.ino.bin` is an application image only. Never write it at address zero. For another partition layout, verify the target and use the matching complete build.

At 115200 baud send a single `?` with no newline. In volume mode, check for `V2-VOL v1.1`, `WAIT V2`, `mute=1`, `sent=0` and `err=0` on USB alone. Diagnostic replies start with `V2-IRQ` (relays) or `V2-STAGES`. Follow the [power sequence](../README.md#first-power-up) to connect V2.

## Developer checks

```sh
sh tools/test.sh
python3 tools/check_wiring.py
```

The host tests need a C++17 compiler. They cover encoder decoding, timing, relay commands, all 65,536 start/end code pairs, acceleration, mute and failure handling. The wiring test uses KiCad CLI 10.0.8 to run ERC and compare the exported XML netlist with the expected five nets, six unused pins and two resistor values. Keep the project, symbol library and `sym-lib-table` together.

To regenerate the schematic previews with KiCad CLI and Poppler, run these commands from the repository root.

```sh
kicad-cli sch export pdf --draw-hop-over --exclude-pdf-property-popups -o hardware/wiring.pdf hardware/wiring.kicad_sch
pdftoppm -singlefile -scale-to 2450 -png hardware/wiring.pdf hardware/wiring
```
