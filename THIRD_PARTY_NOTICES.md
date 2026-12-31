# Third-party notices

The [MIT license](LICENSE) applies to original controller code, documentation and the interface drawing. Third-party material retains its own terms.

- [Espressif ESP32 Display Panel](https://github.com/esp-arduino-libs/ESP32_Display_Panel) supplies the basis for the two LVGL port files. Both carry their original 2024–2025 Espressif Systems (Shanghai) CO LTD notices and [CC0-1.0](https://creativecommons.org/publicdomain/zero/1.0/) identifiers. The local port targets this panel and display configuration.
- Build dependencies are installed separately. Check the license files for [Arduino-ESP32](https://github.com/espressif/arduino-esp32), [ESP32 Display Panel](https://github.com/esp-arduino-libs/ESP32_Display_Panel), [ESP32 IO Expander](https://github.com/esp-arduino-libs/ESP32_IO_Expander), [esp-lib-utils](https://github.com/esp-arduino-libs/esp-lib-utils) and [LVGL](https://github.com/lvgl/lvgl/tree/v8.4.0). See [build versions](docs/build.md).
- The volume UI uses the [LVGL 8.4 QR code module](https://github.com/lvgl/lvgl/tree/v8.4.0/src/extra/libs/qrcode), including Project Nayuki’s MIT-licensed QR Code generator. Keep the associated notices with redistributions.
- The local build rasterizes twelve characters from Montserrat Medium supplied with LVGL. The UI renders use Montserrat. See the [Montserrat font license](https://github.com/google/fonts/blob/main/ofl/montserrat/OFL.txt). Font binaries and generated numeral tables are excluded from the source tree.
- [VieweSmart](https://github.com/VIEWESMART/UEDX46460015-MD50ESP32-1.5inch-Touch-Knob-Display) provides the hardware and module reference. The adapter mapping here is specific to the tested board.
- The original attenuator is Kevin Gilmore’s design. See [Head-Case topic 9407](https://www.head-case.org/forums/topic/9407-digital-attenuator/). This project does not redistribute the PCB design, Gerbers, forum attachments or V1 reference sketches.

The Wi-Fi application is distributed separately in the Beta release. Download the accompanying support archive for license texts and the Arduino-ESP32 sources used by this build. Arduino-ESP32 3.3.11 is available under LGPL-2.1-or-later. The [build guide](docs/build.md) explains how to rebuild the controller against modified libraries. Third-party components retain their own licenses.

### Bundled Wi-Fi signer

The offline client includes @noble/curves 1.9.7 and @noble/hashes 1.8.0 under their MIT license, reproduced in the inline script. To reproduce the VolumeSigner script, install those exact versions and esbuild 0.25.12 in an isolated working directory, save the following as signer.js and run `esbuild signer.js --bundle --platform=browser --format=iife --global-name=VolumeSigner --minify --outfile=signer.min.js`. Keep the license comment when replacing the bundle.

```js
import {p256} from '@noble/curves/nist.js';
import {bytesToHex,utf8ToBytes} from '@noble/hashes/utils.js';
export function generate(){return bytesToHex(p256.utils.randomPrivateKey())}
export function pub(secret){return bytesToHex(p256.getPublicKey(secret,false))}
export function proof(secret,nonce,key){
  const signature=p256.sign(utf8ToBytes('Volume-v1|'+nonce+'|'+key),secret,{prehash:true});
  return 'resume '+pub(secret).slice(2,34)+' '+signature.toCompactHex();
}
```
