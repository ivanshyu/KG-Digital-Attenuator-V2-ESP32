# Viewe controls and phone pairing

[Overview](../README.md) · [Build](build.md) · [Relay map and electrical limits](bench.md)

The volume build controls all four channels together. Levels are nominal dB relative to bypass. The display tracks commands sent to the drivers. The board has no contact feedback.

## Set a listening limit first

Boot starts muted. Once V2 is detected, the controller requests maximum attenuation before allowing playback. A relay can hold its old position through a power loss. Keep downstream equipment independently muted during startup and testing.

Hold the knob for 0.8 s or tap the bottom of the main screen. The mint frame marks the current selection or value. Turn to browse, click to edit and click again to finish. Touch users can swipe vertically, tap the neighboring rows or use the minus and plus controls. Tap the center to select. Swipe right or tap Back to leave an editor. Changes take effect immediately. Leave power on for a few idle seconds so settings can be written.

| Settings | Presets | Physical pairing |
|:---:|:---:|:---:|
| ![Settings menu](images/settings.png) | ![Preset selector](images/presets.png) | ![Example pairing code](images/approve.png) |

- **Max volume** sets the loudest allowed base level, initially 0 dB. Lowering it clamps the current level, future recalls, the knob and phone. Raising the ceiling leaves the level alone.
- **Startup** offers Last or a fixed value from −127.5 to −40 dB. Last defaults to −50 dB on a fresh device and reads the existing v1.1 saved level on upgrade. The startup ceiling is −40 dB or the lower user limit. The saved level updates after a settled change with at least five seconds since adjustment, unmuted and without Dim.
- **Encoder** defaults to Auto. The first two detents use 0.5 dB. Two consecutive intervals at most 110 ms unlock 1 dB steps. Four intervals at most 60 ms unlock 2 dB. Fast uses 1.5 and 2.5 dB for those tiers. Fine stays at 0.5 dB. Reversing or pausing resets acceleration. Upward acceleration stops at −10 dB.
- **Brightness** has ten levels. **Display off** offers always on, 15 s, 60 s (default), 3 min or 5 min. Double-tap the center to blank immediately. Tap to wake. When blanked, a short knob press mutes a playing system or wakes a muted one. Turning still adjusts the level.
- **Theme** also responds to horizontal swipes on the main screen. Classic and Vintage use rings. Analog plots the volume setting on a scale. Technical shows the last commanded bits for the two banks. Minimal uses large numerals. Stealth adds a five-second blackout.
- **Pure audio** blanks the display and switches Wi-Fi off while retaining the current level and Dim. Knob turns and short presses remain live. Hold the knob to exit. Enable Wi-Fi again manually if needed.

## Presets and Dim

Swipe up or choose **Presets**. Rotate or swipe vertically to select P1, P2 or P3 (initially −60, −45 and −30 dB). **Hold the knob or touch and hold** in the selector to save the current base level. A short click or center tap recalls immediately, including during playback. Recall while muted to check a new setting before listening. Stored levels survive a restart. Recall respects the current maximum.

Swipe down or choose **Dim 20 dB** to add 20 dB of attenuation, limited to −127.5 dB. Repeat to restore the base level. Adjusting the knob while dimmed changes the base level as well. Mute takes priority. Dim and Pure audio start off after a restart. Home Wi-Fi can reconnect automatically.

## Pair a phone

### Direct and first setup

1. Hold the screen for 0.8 s and release. With no saved network, the dial starts Direct mode. To force Direct later, hold the knob and select **Wi-Fi remote → Direct**.
2. Join **Volume-XXXXXX** using the first QR. Stay connected if your phone reports no internet. Wait for **IP OK / Tap**. Open Safari or Chrome directly and type **http://192.168.4.1/**. Alternatively tap the dial for the second QR. Stay in the same browser tab through setup. An in-app browser can have its own pairing.
3. Keep the QR screen open and tap **Pair with Viewe**. Compare the six digits and press the physical knob within 30 seconds. Tap the dial to reject. Hold the screen again if the QR times out after 90 seconds.
4. For Direct only, stop here. For Home, leave the dial on its main screen after approval. In WAIT V2 the browser shows **Set up Home Wi-Fi** immediately. With V2 connected, mute and scroll below the volume controls. Tap **Find networks** or enter the exact SSID. Choose a private 2.4 GHz WPA2 Personal network. The name supports 1–32 UTF-8 bytes and the password supports 8–63 bytes. This works in WAIT V2 with the dial alone on USB.
5. **Save and join** replaces the saved profile, closes Direct and starts Home. The dial stores the profile before it tests the password. If the browser loses the response, check the dial. Never submit the password to a site outside the dial's Direct network.

### Rename a dial (Wi-Fi 1.5.4)

After pairing over Direct or Home Wi-Fi, tap **Rename** beside the dial name in the header. Enter a label such as `Studio 300B` or `客廳` and tap **Save**. The dial stores one shared name (up to 32 UTF-8 bytes) across power cycles. Enter `Viewe` to restore the default.

The web remote and app display the full label when editing. The dial's Wi-Fi menu shortens long labels and keeps its standard heading for non-ASCII names. Renaming leaves the Direct network, `volume.local`, IP settings, trusted devices and audio settings unchanged. Earlier firmware and the BLE edition hide this control.

### Remember this device (Wi-Fi 1.5.3)

1. On your usual phone, open the same browser and address every time. For Home, use **http://volume.local/** if it resolves. A different address, in-app browser, Home Screen web app or native app may have its own storage.
2. After upgrading, refresh the page. Hold the Viewe screen until the QR appears. Leave **Remember this device** checked, tap **Pair with Viewe** and approve the matching number with the knob. Uncheck on a shared phone for a session-only pairing.
3. On the next boot or Wi-Fi restart, reopen that address after the network is ready. A saved device can reconnect without displaying the QR. If Wi-Fi was explicitly turned Off, enable Home or Direct at the dial first. Boot still starts muted.
4. To revoke access, choose **Settings → Wi-Fi remote → Forget devices** and hold the knob to confirm. Tap to cancel. This clears all four slots and ends the active session while preserving the Home network. **Forget Wi-Fi** removes the router profile only.

| Saved devices | Clear confirmation |
| --- | --- |
| ![Selected forget devices row](images/trusted.png) | ![Revocation screen](images/revoke.png) |

The dial keeps up to four public keys. Approving a fifth new identity replaces the oldest. One session controls the dial at a time. A new tab with the active identity can reclaim the session. To switch to another device while a session is active, hold the screen to display the QR, then use **Pair this tab instead** and approve on the dial. Cancellation retains the old session.

The browser keeps a per-origin signing key in local storage. Clearing site data, private browsing or blocked storage may require pairing again. The key is accessible to scripts in that origin. HTTP provides no transport protection. Use only on a trusted private LAN. A fresh signed challenge authenticates reconnection but does not encrypt the page, router setup or subsequent commands.

### Direct connection status (Wi-Fi 1.5.1 and later)

Each dial creates its own network name and password once and stores them separately from the Home profile in NVS. Use the new QR once after upgrading from 1.5. Keep it private. Reopening Direct keeps the current connection and pairing session. Off followed by Direct clears the session and keeps the credentials. Forget Wi-Fi removes the Home profile only.

| First QR footer | Next action |
| --- | --- |
| Join Wi-Fi | No phone is associated. Choose the exact name on the screen. If a saved password fails, forget that network on the phone and rescan. |
| Getting IP | A device has joined. Wait for an address with the phone's IPv4 setting on automatic. |
| IP OK / Tap | At least one connected device has a DHCP lease. Check the phone is on this dial's network, then open the second QR. First-time pairing requires the knob. |

If two devices have joined, this status may describe the other one. For an unambiguous check, connect one phone at a time. If the dial reports Wi-Fi unavailable, select Off then Direct and check the [USB diagnostics](build.md).

### Everyday use and recovery

| Network menu | Home QR with example IP and signal |
| --- | --- |
| ![Network menu](images/network.png) | ![Home network status](images/home-wifi.png) |

- Join the same LAN on the phone. Scan the new IP QR or open [volume.local](http://volume.local/) and pair the first time. Add the page to your phone’s Home Screen from the browser menu. If mDNS is unavailable, enter the displayed IP. Avoid guest isolation and duplicate dial names. The QR follows the current IP.
- Home reconnects at startup without opening pairing. Hold the screen to show the QR and allow a new pairing. A dropped link never changes the level. The dial retries roughly every 18 seconds. A saved phone can resume using the same address.
- To replace a lost session, select **Wi-Fi remote → Home Wi-Fi** again. To change credentials or recover from a wrong password, choose **Direct** and repeat setup. No automatic fallback hotspot opens.
- **Off** and **Pure audio** disable automatic connection. The dial keeps the profile. Select **Home Wi-Fi** to resume. To remove the saved entry, choose **Forget Wi-Fi** and hold the physical knob to confirm. Tap to cancel. Allow a few idle seconds before removing power.
- Use one browser tab or one app at a time. The HTTP service has no TLS. Use a trusted private LAN only, with no port forwarding. The router password is stored in device NVS without application-level encryption. It is never returned by the status API. Forgetting the profile removes the active record and does not guarantee physical flash sanitization.

<img src="images/phone.png" width="300" alt="Phone remote with level, step controls, Dim, Mute, presets and theme selector">

Use this on a private bench network. The local page uses HTTP. A random browser session key stays in the tab's session storage when available. Keep the Wi-Fi QR and password private. Avoid forwarding this service to other networks. Pairing limits access to one session. The phone's confirmation prompts are interface safeguards. The firmware enforces the volume ceiling independently.

The foreground tab polls about every 350 ms. Use ±0.5 or ±5 dB, drag the slider and release, or recall a preset. While playing, raising the level more than 5 dB or restoring Dim asks for confirmation. Tap to mute and hold for 0.85 s to unmute. A stale level change is rejected. The page disables controls offline and refreshes state on reconnection without replaying commands. Disconnecting the phone leaves the current volume in place. Use the physical knob if connectivity fails.

## Bench checks

1. With only USB connected, verify WAIT V2, muted startup and zero sent pulses. Test touch directions, menus, brightness, sleep, QR scanning and physical rejection and approval. Pairing is available here. Volume commands remain locked until the board is ready.
2. Follow the [power sequence](../README.md#first-power-up) with audio disconnected. Confirm SYNC then MUTE. Select a conservative maximum and a quiet recall level. Check knob direction, local and phone updates, Dim, preset clamping, mute and link loss. Test Pure audio and confirm the Wi-Fi network disappears.
3. Check persistence after a normal shutdown. Repeat the [DC checks](bench.md) before any listening test. Verify actual switching on the bench, including pulse timing under Wi-Fi activity. Software tests cannot establish contact position or audio transient performance.
