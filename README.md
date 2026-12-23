# Riitarrd - Riitar (Relay Guitars and Wii Guitars from cfw'd ns1 to no cfw ns1/2) Research & Development

Turn a CFW Nintendo Switch (v1, v2, OLED, or Lite) into a wireless **Switch Pro Controller with WiiRemote + GH3WiiGibsonLesPaulGuitars** or **Real Guitar** over native Bluetooth.

Works with **Nintendo Switch 2**, **Nintendo Switch**, **macOS**, **Windows**, **Linux**, and **Steam Deck** as the receiver — no CFW, PC, dongle, or ESP32 required.

## Audio guitar quick start

- **Native Bluetooth Pro Controller (`057E:2009`):**
- **Gibson Les Paul Wii Guitar forwarding from NS1 with CFW to any Pro Controller compliant device**
- **Foward real guitars to Pro Controller protocol**

## Installation

1. Download `riitarrd.zip`
2. Extract it to `sdmc:/switch/riitarrd/riitarrd.nro` with guitar.txt to switch/riitarrd/ also.
3. Boot it on ns1 press sync on wii remote in the guitar then find guitar on ns1 OR switch to aux mic and plug your amp audio output into aux jack
4. If using a Wii Guitar Goto button mapping on target console and do the following: L/L1->A R/R1->B ZL/L2->X ZR/R2->Y B->ZL/L2 X->Minus/-
5. If using a real guitar tap calibrate and follow on screen instructions
6. On the target console, open **Controllers → Change Grip/Order** to pair.
6. Boot stage tour into guitar controller mode or whatever

### Five-color mapping

Concert tuning uses A4 = 440 Hz. The 46 semitones run from open low E2 (82.41 Hz) to high E fret 21, C♯6 (1108.73 Hz). The following pattern repeats each octave.

| Pitch classes | Fret | Pro button |
| --- | --- | --- |
| E, F, F♯ | Green | L |
| G, G♯, A | Red | R |
| A♯, B | Yellow | ZL |
| C, C♯ | Blue | ZR |
| D, D♯ | Orange | B |

Audio and the Wii guitar share the digital fret and strum bindings from guitar.txt. The audio downstrum takes priority on left Y for the pulse only. STRUM DPAD sends the configured DOWN button instead. Silence releases the audio contribution while physical controls stay available.

- Pro Controller HID & NFC protocol port: [JereDev-Source/esp32-switch-controller](https://github.com/JereDev-Source/esp32-switch-controller) (GPL-3.0)
- Bluetooth stack: [BlueKitchen BTstack](https://github.com/bluekitchen/btstack)
- Amiibo metadata & compatibility API: [N3evin/AmiiboAPI](https://github.com/N3evin/AmiiboAPI)
- Font: [Noto Sans](https://github.com/notofonts/noto-fonts) (OFL-1.1)
- riitarrd toadharvard (https://github.com/toadharvard/riitarrd)
- ChatGPT (https://chatgpt.com)
Licensed under **GPL-3.0** — see [LICENSE](LICENSE).
