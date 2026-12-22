<<<<<<< HEAD
# amiiguitar 1.4 • Switch Lite controller relay

This is prepatched source. The Lite's handheld controls, multitouch surface and one directly connected Wii Remote with a Guitar Hero Les Paul share one outgoing Bluetooth Pro Controller. They work independently and together. A guitar is optional.
=======
# AmiiGuitar

Turn a CFW Nintendo Switch (v1, v2, OLED, or Lite) into a wireless **Switch Pro Controller with WiiRemote + GH3WiiGibsonLesPaulGuitars** over native Bluetooth.
>>>>>>> e049102c2dbf62548d42084b950ff57e8d86860c

## Build and install

<<<<<<< HEAD
1. Extract the whole project to a short path without spaces. On Windows with Docker Desktop in Linux container mode, run `build.cmd`. On Linux or macOS, run `sh build.sh`. From a devkitPro shell with devkitA64 and libnx, run `make -j4 package`. The first Docker run needs an internet connection to pull its image. This source archive does not include a compiler or a prebuilt NRO.
2. After a successful build, copy the **switch** folder inside **dist** to the root of the Lite SD card. The app is /switch/amiiguitar/amiiguitar.nro. The included strum-ly.txt and strum-dpad.txt are presets. To activate one, copy it to /switch/amiiguitar/guitar.txt and restart. If that file is absent, amiiguitar uses /switch/amiiguitar/guitar.txt if present, then the built-in defaults. Upgrading preserves existing guitar.txt files. Radio identity, bonds and logs remain under /switch/amiiguitar/.
3. Start amiiguitar from hbmenu. The app takes over the built-in Bluetooth radio, so Horizon and MissionControl wireless connections drop. If using a guitar, plug it into the Wii Remote, tap Find guitar and press 1 and 2 together. Watch the center status for Live. A scan window lasts about 30 seconds. You can retry at any time while idle.
4. Open Controllers → Change Grip/Order on the receiving Switch. Pair amiiguitar first and press L and R together when prompted. The receiving console determines the player number. The top status shows the receiving link separately from the guitar.
5. Pair additional compatible controllers directly to the receiving console for players 2 and up. This version exposes one Bluetooth address, one HID device and one outgoing input stream. It cannot turn several wireless inputs on a single Lite into separate player slots. It contains no generic wireless Pro Controller host.
6. Hold the top-right exit button for 1.4 seconds to close normally. If Horizon Bluetooth does not recover, reboot the Lite. For pairing issues retain /switch/amiiguitar/amiiguitar.log and previous.log.

## Controls

- Drag either stick. Each tracks its own finger, including when fingers cross. Use L3 and R3 for clicks. Touch the D-pad corners for diagonals. Buttons light up for both physical and touch input. HOME and CAPTURE are available on screen.
- Buttons combine across sources. Opposite D-pad directions cancel. Each stick axis uses the largest absolute input. No motion controls or rumble feedback are implemented.
- Green L, red R, yellow ZL, blue ZR, orange B, plus +, minus X. Strum defaults to left stick Y and whammy to right stick X. Set STRUM DPAD for digital strumming. Whammy calibration is estimated. See guitar.txt.
- No NFC reading, writing, tag emulation, tag database, catalog updater or network services. Only simple and standard controller input modes and ordinary controller replies remain.

## Verification and provenance
=======
---
>>>>>>> e049102c2dbf62548d42084b950ff57e8d86860c

Run `sh tests/run.sh` on a Linux host with GCC and sanitizer support. The host tests simulate Bluetooth traffic. Switch compilation, actual radio pairing and touch latency need hardware validation. The included preview is rendered by the same deck code with simulated status. The textures are already built. Only if changing layout, run `python3 tools/layout.py` with Pillow from this directory.

<<<<<<< HEAD
Derived from toadharvard/amiiguitar d503106ff1645ff8b3c26512600b627bf1613743 and the experimental R2 guitar relay. The UI, input merging and controller-only protocol changes are local. See LICENSE, include/references.h, the vendor licenses and original notices, and romfs/FONT-LICENSE.txt. Some historical upstream credit notices describe components removed from this distribution.
=======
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
>>>>>>> e049102c2dbf62548d42084b950ff57e8d86860c
