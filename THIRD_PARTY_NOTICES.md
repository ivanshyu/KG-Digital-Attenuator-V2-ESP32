# Third-party notices

The [MIT license](LICENSE) applies to original controller code, documentation and the interface drawing. Third-party material retains its own terms.

- [Espressif ESP32 Display Panel](https://github.com/esp-arduino-libs/ESP32_Display_Panel) supplies the basis for the two LVGL port files. Both carry their original 2024–2025 Espressif Systems (Shanghai) CO LTD notices and [CC0-1.0](https://creativecommons.org/publicdomain/zero/1.0/) identifiers. The local port targets this panel and display configuration.
- Build dependencies are installed separately. Check the license files for [Arduino-ESP32](https://github.com/espressif/arduino-esp32), [ESP32 Display Panel](https://github.com/esp-arduino-libs/ESP32_Display_Panel), [ESP32 IO Expander](https://github.com/esp-arduino-libs/ESP32_IO_Expander), [esp-lib-utils](https://github.com/esp-arduino-libs/esp-lib-utils) and [LVGL](https://github.com/lvgl/lvgl/tree/v8.4.0). See [build versions](docs/build.md).
- The local build rasterizes twelve characters from Montserrat Medium supplied with LVGL. The UI renders use Montserrat. See the [Montserrat font license](https://github.com/google/fonts/blob/main/ofl/montserrat/OFL.txt). Font binaries and generated numeral tables are excluded from the source tree.
- [VieweSmart](https://github.com/VIEWESMART/UEDX46460015-MD50ESP32-1.5inch-Touch-Knob-Display) provides the hardware and module reference. The adapter mapping here is specific to the tested board.
- The original attenuator is Kevin Gilmore’s design. See [Head-Case topic 9407](https://www.head-case.org/forums/topic/9407-digital-attenuator/). This project does not redistribute the PCB design, Gerbers, forum attachments or V1 reference sketches.

Firmware binaries are outside the source release. Before redistributing binaries, review the exact linked versions, their notice requirements and any corresponding source or relinking requirements.
