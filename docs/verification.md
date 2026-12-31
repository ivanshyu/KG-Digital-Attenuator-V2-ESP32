# Viewe v1.5.5 Beta verification

## Checked on one Viewe MD50ET

The ESP32-S3 application was written to app0 on a previously configured 16 MB board. A separate esptool verify-flash matched the application image. With USB only, the serial reply identified v1.5.5 and reported WAIT V2, mute enabled, zero relay commands, no controller or storage errors, Wi-Fi ready and one saved trust entry. This checks the isolated controller startup.

## Local checks

| Check | Result |
| --- | --- |
| Arduino CLI volume build | 1,531,567 bytes of program storage and 53,032 bytes of static RAM. The flashable image is 1,531,712 bytes. |
| Controller tests | All 65,536 level transitions, pulse ordering, startup, mute, input, presets, storage and pairing checks passed. |
| Link tests | The old two-read logic reproduced ERR 3 with a simulated CS rise between reads. The new code passed the edge regression and all eight GPIO combinations. |
| Recovery tests | Passed interrupted and early holds, changes during release, timer wrap, other fault lockouts and muted resynchronization. |
| Display and browser | LVGL rendered the recovery prompts. Browser tests passed for controls, reconnect, setup, remembered pairing, rename and revocation using simulated hardware. |
| Wiring | KiCad ERC reported zero violations. The netlist matched the five expected nets, six unused pins and both resistor values. |

## Still to check

The original hardware fault could also involve a transient on SCLK or DIN. Repeated V2 power cycles, recovery with a real fault, relay timing under radio traffic, switching transients and listening tests remain open. Prior [DC readings](bench.md) came from an earlier build. Keep audio disconnected during the [bench sequence](remote.md#bench-checks).
