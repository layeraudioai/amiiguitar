# AmiiGuitar

Turn a CFW Nintendo Switch (v1, v2, OLED, or Lite) into a wireless **Switch Pro Controller with WiiRemote + GH3WiiGibsonLesPaulGuitars** over native Bluetooth.

Works with **Nintendo Switch 2**, **Nintendo Switch**, **macOS**, **Windows**, **Linux**, and **Steam Deck** — no PC, dongle, or ESP32 required.

---

## Features

- **Native Bluetooth Pro Controller (`057E:2009`):**
- **Gibson Les Paul Wii Guitar forwarding from NS1 with CFW to any Pro Controller compliant device**

## Installation

1. Download `amiiguitar.nro`
2. Copy it to `sdmc:/switch/amiiguitar/amiiguitar.nro` with guitar.txt to switch/amiiguitar/ also.
3. Boot it on ns1 press sync on wii remote in the guitar
4. Tap the B Button/Play Button
5. On the target console, open **Controllers → Change Grip/Order** to pair.
6. Goto button mapping on target console and do the following:
L/L1->A R/R1->B ZL/L2->X ZR/R2->Y B->ZL/L2 X->Minus/- and also make sure guitar.txt is set to DPAD not LY axis
7. Use the stick on the guitar with the fret buttons to navigate also strum and whammy
8. Boot stage tour into guitar controller mode
9. profit?
10. net loss 404M$USD

---

## Building
`make`

---

## Credits & Licenses

- Pro Controller HID & NFC protocol port: [JereDev-Source/esp32-switch-controller](https://github.com/JereDev-Source/esp32-switch-controller) (GPL-3.0)
- Bluetooth stack: [BlueKitchen BTstack](https://github.com/bluekitchen/btstack)
- Amiibo metadata & compatibility API: [N3evin/AmiiboAPI](https://github.com/N3evin/AmiiboAPI)
- Font: [Noto Sans](https://github.com/notofonts/noto-fonts) (OFL-1.1)
- Amiipad toadharvard (https://github.com/toadharvard/amiipad)

Licensed under **GPL-3.0** — see [LICENSE](LICENSE).
