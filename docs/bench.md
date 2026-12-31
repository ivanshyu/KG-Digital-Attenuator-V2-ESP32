# Bench guide

[Wiring and power sequence](../README.md#four-wire-interface) · [Sketch selection](build.md) · [Offline test sheet](qa.html)

## Limits

The 5 V control supply and the Viewe USB supply are separate. On this adapter RX acts as an open-drain chip select. The bias resistors provide the idle high level and let the firmware detect a missing bias. V2 power is inferred from that level. There is no independent power monitor or contact feedback.

My board uses 51 Ω pull-ups on both ends of each single-coil latching relay. For a 194 Ω winding and an assumed 2 Ω switch resistance, the on-state estimate is 5 V divided by 2 Ω plus the parallel combination of 51 Ω and 245 Ω. That gives roughly **113 mA at the driver output** for the pulse, including current through the local pull-up. The pulse current has yet to be measured. The [MAX4820 data sheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX4820-MAX4821.pdf) guarantees 70 mA minimum sink capability. Operation at this estimated load needs further characterization. The 130 mA supply setting does not limit instantaneous discharge from the board capacitors.

The target pulse is 12 ms. See the [Omron G6K data sheet](https://omronfs.omron.com/en_US/ecb/products/pdf/en-g6k.pdf) for winding and pulse specifications. The firmware commands one output at a time and clocks in zeros to release it. Losing control during a pulse can still leave a driver active. Keep the bench attended. Turn V2 off immediately on a fault, heating, supply collapse or sustained current. Do not increase the current limit to clear a fault.

The relays retain their last positions without power. Code 255 is maximum attenuation and the signal path stays connected. The previous position can pass audio before synchronization. A common 5 V rail, automatic power sequencing, hot plugging, audio transients and long-term operation have not been qualified.

## Relay map

These are local identifiers for the tested layout. T and B identify the two PCB faces. SP1 DIN enters driver B, then D, A and C. In the firmware’s 32-bit word the least significant byte belongs to B. The word goes out most significant bit first. Within a byte bit 0 drives OUT1.

| Test order | Relay IDs in order | Channels | Series bits in order | Driver | Word bits | Insert / bypass |
|---|---|---|---|---|---|---|
| 01–04 | T8 T7 T6 T5 | 3, 4 | 3 2 1 0 | B | 0–7 | B / A |
| 05–08 | T4 T3 T2 T1 | 1, 2 | 3 2 1 0 | A | 16–23 | B / A |
| 09–12 | B8 B7 B6 B5 | 3, 4 | 4 5 6 7 | D | 8–15 | A / B |
| 13–16 | B4 B3 B2 B1 | 1, 2 | 4 5 6 7 | C | 24–31 | A / B |

For each row the four A/B output pairs are 1/8, 2/7, 3/6 and 4/5 respectively. A always means the lower output number. The contact sense reverses between faces. See [the lookup table](../firmware/common/relay_probe.h) and [direction selection](../firmware/common/stage_test.h).

## Two diagnostic builds

**Individual relays** (`relays`). Select a relay with the knob. Wait for `A HOLD 2s`, hold until `A SENT`, then release. When prompted, repeat for B. After `AB SENT`, release and turn to select the next relay. Holding for three seconds after release restarts the same pair. A relay already latched in the requested direction can be silent. Check switching in both directions before diagnosing a bad joint.

**Attenuation codes** (`stages`). Short-press to select COMBO, ALL CODES or STAGES. Turn to select a code. Clockwise increases attenuation in this diagnostic build. When prompted, hold for two seconds, release at `SENDING` and leave the knob alone until `16 SENT`. A new press or turn during a batch stops it. The previous relay positions are not restored. COMBO visits 000, 001, 003, 007, 015, 031, 063 and returns to 000. STAGES isolates one bit at a time.

The commands report what the MCU sent. For either build, power V2 down and investigate `STOP` or `GPIO ERROR` before another attempt.

## Volume mode link checks (1.5.5)

For each idle decision the firmware reads GPIO39, GPIO40 and GPIO44 together. With SCLK and DIN low, either CS level is valid. A low sample restarts the one-second settling period. A high clock or data line outside transmission still triggers ERR 3. A failed relay transaction remains an ERR 2 stop.

[Recover an ERR 3 stop](../README.md#link-stop-recovery-wi-fi-155) only after turning off V2 and checking wiring. Recovery requires one second of low samples with the knob released, a new two-second physical press and a debounced release. Any observed high line or encoder step cancels the gesture. Check that the sent counter stays unchanged until a fresh sync. The retained relay positions are unknown until sync, even if the software shows mute.

## DC spot checks

On my bench I used the stage test with the amplifier disconnected. After each code I removed V2 power, let the supply discharge and disconnected the control harness before moving the supply to the passive audio side. With the supply off, I connected 5 V through **33 kΩ** to one input. I used its adjacent audio ground as the return and read the matching output relative to the same audio ground. I removed the injection leads with power off before reconnecting controls. Check the lettering carefully. The two pairs of channels are mirrored. Never use the resistance range on an energized circuit.

One earlier single-channel run gave the following readings. The channel number was not recorded. Resistors on this build include nearby substitutions. Input loading and the changing bypass reading limit the precision of this comparison.

| Code | Nominal level | Output |
|---|---:|---:|
| 000 | 0 dB | 1.156 V |
| 001 | −0.5 dB | 1.093 V |
| 003 | −1.5 dB | 0.977 V |
| 007 | −3.5 dB | 0.778 V |
| 015 | −7.5 dB | 0.500 V |
| 031 | −15.5 dB | 0.199 V |
| 063 | −31.5 dB | 0.030 V |
| 000 | 0 dB | 1.130 V |

I also spot-checked all four channels. A solder fault on channel 2 affected codes 015 and 031. After rework the spot check passed, but I did not record a fresh four-channel sweep. These readings predate the v1.1 packaging. They do not establish channel matching, THD, noise or full-range accuracy.

## If a check fails

| Symptom | First checks with power removed |
|---|---|
| WAIT V2 or WAIT CS persists | Check control return, V2 supply wiring and both CS resistors. On this adapter the RX label is GPIO44. |
| A and B are both silent | Compare a neighboring relay. Inspect both coil joints, the corresponding driver pair and the two 51 Ω resistors. |
| Only one channel misses a bit | Check the mirrored connector first, then the affected relay contact joints, series resistor and shunt connection. A working partner channel helps isolate the fault. |
| Both channels miss the same bit | Check the shared relay and coil drive, then the output pair and serial chain. |
| Unexpected startup click | Keep audio disconnected. Distinguish the planned volume sync from any movement before sync or in idle diagnostics. Stop on unexplained operation. |

In volume mode, USB `?` returns `code` (preset), `target` (including mute), `busy`, `known` and `commanded` for both banks. Error codes 1–4 indicate GPIO setup, relay pulse, link and control task faults respectively. `memory=1` means no storage error has been detected.
