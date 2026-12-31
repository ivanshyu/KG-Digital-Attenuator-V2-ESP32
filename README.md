# Digital Attenuator V2 · ESP32-S3

A rotary volume controller for Kevin Gilmore’s **four-channel V2 relay attenuator**. A VieweSmart MD50ET combines the encoder, push button, ESP32-S3 and round AMOLED display. Four wires connect it to the attenuator. Two resistors bias chip select.

**[Viewe v1.5.5 Beta](https://github.com/ivanshyu/KG-Digital-Attenuator-V2-ESP32/releases/tag/v1.5.5-beta)** · [Install](docs/build.md) · [Pair a phone](docs/remote.md#pair-a-phone) · [Bench results](docs/verification.md)

The controller now reads all three control lines together at startup. If the dial stops with ERR 3, [recover with the knob](#link-stop-recovery-wi-fi-155) after switching off V2. The firmware includes the browser remote. No phone app is required.

Use Direct for setup, Home Wi-Fi for everyday control, or Off for local operation. Wi-Fi starts off on first use. The dial remembers Home after setup and starts muted on every boot.

Open [volume.local](http://volume.local/) on the same private network or scan the IP QR on the dial. The phone browser and the optional iOS and Android apps share one physical pairing slot. See the [setup and recovery guide](docs/remote.md#pair-a-phone).

Earlier firmware was used for relay and DC spot checks on one build. The images below are LVGL renders. Repeat the bench checks before using the new controls with audio. Switching transients, power faults and long-term driver margins still need bench work.

| Volume | Mute |
|:---:|:---:|
| ![Volume at −23.5 dB](docs/images/volume.png) | ![Muted with the recall level visible](docs/images/mute.png) |

## Check your hardware first

- **Attenuator** — one V2 board with four MAX4820 drivers and sixteen Omron G6KU-2F-Y DC4.5 single-coil latching relays. My board has 51 Ω drive resistors. The V1 PCF8574A / ULN2803A design is incompatible.
- **Controller** — VieweSmart UEDX46460015-MD50ET, ESP32-S3, 16 MB flash, 8 MB OPI PSRAM. I identified the GPIOs on the blue USB-test-MD50-V5.1 adapter. Verify other revisions separately.
- **Bench supply** — USB-C for the Viewe, a separate current-limited 5 V supply for V2. Leave J2 pin 1 open. The control grounds share a return. Keep amplifiers, headphones and sources disconnected during bring-up.

> **Before applying power**, read the [driver current estimate and startup limits](docs/bench.md#limits). The estimated pulse current exceeds the MAX4820’s guaranteed minimum sink capability. A latching relay can retain a loud setting while the controller is off. Keep downstream equipment muted independently.

## Choose a build

| Build | When to use it | What happens at startup |
|---|---|---|
| `volume` | Adjust all four channels together | After CS settles, commands all 16 relays to maximum attenuation |
| `relays` | Check individual relays in both directions | Waits for a deliberate hold |
| `stages` | Check one bit, a combination or any code from 000 to 255 | Waits for a deliberate hold |

[Build and flash](docs/build.md) · [Bench tests and relay map](docs/bench.md) · [Offline QA checklist](docs/qa.html) (download and open locally)

## Four-wire interface

Count J2 from the **5V** end. SP1 numbers below are positions counted from **+5** on my board. Follow the silk labels, especially on a different revision.

| Viewe J2 | Adapter marking | ESP32-S3 | V2 SP1 |
|---|---|---|---|
| 3 | GND | Ground | 2 · GND |
| 4 | IO8 | GPIO40 | 3 · SCLK |
| 5 | NC/IO18 | GPIO39 | 5 · DIN |
| 6 | RX | GPIO44, open drain | 4 · `CS*` |

Connect **4.75 kΩ** from V2 `+5` to `CS*` and **6.98 kΩ** from `CS*` to control GND. The divider gives about 2.98 V unloaded. Firmware also reads this node to detect the idle bias. Never pull RX directly to 5 V. Keep both resistors in place.

[KiCad project](hardware/wiring.kicad_pro) · [Schematic](hardware/wiring.kicad_sch) · [Printable PDF](hardware/wiring.pdf)

![Four control wires, separate supplies and CS bias resistors](hardware/wiring.png)

## First power-up

1. With V2 off and disconnected, flash the Viewe over USB. Disconnect USB before wiring. Connect the four control wires and divider with both boards unpowered.
2. Power the Viewe first. Look for `WAIT V2` in volume mode or `WAIT CS` in diagnostics. Enable V2 at 5.00 V. My bench limit was 130 mA on the V2 branch only.
3. In volume mode, wait for `SYNC` and then `MUTE`. A short sequence of relay clicks is expected. Turn the knob while muted to choose a quiet level. Short-press to apply it.
4. Turn V2 off first. Let it discharge before removing USB. Disconnect V2 before flashing or resetting the Viewe. If you see `STOP`, sustained current limiting or repeated unexpected switching, switch V2 off and investigate.

### Link stop recovery (Wi-Fi 1.5.5)

If the screen shows **STOP / ERR 3**, switch off V2 and let it discharge. Keep the amplifier disconnected. Check the wiring before trying again. Leave the Viewe running for recovery if no wiring changes are needed. Power down both boards before changing any connections.

1. With V2 off, release the physical knob. Wait for **Hold knob 2s**.
2. Hold the knob without turning until **Release knob**, then release. Expect **WAIT V2**. No pulse is sent by this gesture.
3. Only then power V2 back on. Check for **SYNC** and **MUTE**. If the fault recurs, leave V2 off and inspect the control wiring.

The prompt checks for low logic levels on CS, SCLK and DIN. It cannot verify the supply voltage. Other stop codes stay locked.

## Using the controller

Clockwise raises volume. **Short-press** to mute or recall. Turn while muted to choose the recall level. Mute requests code 255 (−127.5 dB nominal). Always check the indicated level before unmuting.

| From the main display | Action |
|---|---|
| Hold the knob for 0.8 s or tap the bottom | Settings, including maximum volume and startup level |
| Swipe down | Toggle Dim (20 dB extra attenuation) |
| Swipe up | Select a preset. Click to recall or hold to overwrite |
| Swipe left or right | Cycle themes |
| Double-tap the center | Blank the screen |
| Hold the screen for 0.8 s and release | Open phone pairing |

| Analog | Vintage | Minimal | Technical |
|:---:|:---:|:---:|:---:|
| ![Pointer scale](docs/images/theme1.png) | ![Amber dial](docs/images/theme2.png) | ![Large numerals](docs/images/theme3.png) | ![Commanded relay bits](docs/images/theme4.png) |

Classic appears at the top of this page. Stealth uses the Minimal layout and blanks after five seconds. See [all settings, presets and phone controls](docs/remote.md).

## Credits and scope

Thanks to Kevin Gilmore and the builders in the [original Head-Case thread](https://www.head-case.org/forums/topic/9407-digital-attenuator/) and the [group buy](https://www.head-case.org/forums/topic/12282-group-buy-digital-attenuator-kevin-gilmore/). See the [V1/V2 discussion](https://www.head-case.org/forums/topic/9407-digital-attenuator/page/17/) before choosing firmware.

This independent project covers the controller and its wiring. The original attenuator PCB, manufacturing files and other builders’ controller code are outside this repository. Original contributions are covered by the [MIT license](LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md).
