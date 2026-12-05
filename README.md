# Amiipad

Turn a CFW Nintendo Switch (v1, v2, OLED, or Lite) into a wireless **Switch Pro Controller with virtual NFC (amiibo)** and **6-axis gyro/IMU** over native Broadcom Bluetooth UART.

Works with **Nintendo Switch 2**, **Nintendo Switch**, **macOS**, **Windows**, **Linux**, and **Steam Deck** — no PC, dongle, or ESP32 required.

## Screenshots

| Dark Theme & 3D Acrylic Standee | Light Theme |
| :---: | :---: |
| ![Dark Theme](docs/screenshots/main-dark.png) | ![Light Theme](docs/screenshots/main-light.png) |

| Game Compatibility Filter (4×2 Covers) | Virtual NFC Beam Animation |
| :---: | :---: |
| ![Game Filter](docs/screenshots/games-grid.png) | ![NFC Transfer](docs/screenshots/nfc-transfer.png) |

---

## Features

- **Native Bluetooth Pro Controller (`057E:2009`):**
  - Full passthrough in **Play** mode: all buttons, both analog sticks, 6-axis gyro/accelerometer (IMU) from the console's own sensors, and real battery level.
  - `Capture` short press takes a screenshot on the target console. HOS keeps `HOME` and long `Capture` to itself, so **Play** mode shows touch buttons for them: **HOME** (held while touched, so a long touch opens Quick Settings) and **Video** (saves the last 30 seconds).
  - Supports **Switch Lite**, **Switch v1/v2/OLED** handheld, detached **Dual Joy-Con**, and **Pro Controller**.
  - In **Menu** mode, `HOME` and `Capture` are never intercepted — your console behaves normally.
- **Wii U / 3DS + Liquid Glass UI:**
  - Light & Dark themes (auto-detected from system settings, toggleable anytime) and automatic **Russian / English** localization.
  - **3D Acrylic Standee** showcase driven by the console's gyroscope.
  - Procedural Wii U / 3DS-style polyphonic UI sound effects via SDL2 Audio.
  - **Game compatibility filter** with 4×2 cover grid, instant search (`Y`) for both games and amiibo, favorites (`X`), and recent list (`ZR`).
  - Touchscreen remains active in **Play** mode — scan amiibo directly without disconnecting or switching controller modes.
  - **Screen-off** button for distraction-free play.
- **Physical amiibo reader & auto-dump (v1.1.0):**
  - Tap any physical amiibo to the right stick (Switch Lite or attached right Joy-Con) at any time — Amiipad reads the 540-byte NTAG215 dump directly via `nfc:sys`, names it automatically, and saves it to `sdmc:/switch/amiipad/amiibo/` (no `key_retail.bin` needed).
  - In **Play** mode, tapping a physical amiibo also sends it straight into the connected game over Bluetooth.
- **Every amiibo in the catalog, no dumps needed (v1.2.0):**
  - Pick any of the 852 amiibo and press **Scan**: Amiipad creates a fresh, never-used tag signed with your console's own amiibo keys and saves it to `sdmc:/switch/amiipad/amiibo/`.
  - Keys are derived on the console the same way Lockpick_RCM does it (via `spl`, or from `sdmc:/switch/prod.keys`) and checked against the known hash. No keys or dumps are bundled.
- **Lean binary (~10 MB) + Updates:**
  - Background artwork cache: amiibo art (`cache/amiibo/`) and game covers found by name on Nintendo's catalog (`cache/games/`), visible items first.
  - On launch, Amiipad syncs the Switch / Switch 2 game compatibility list from AmiiboAPI, downloads a newer `amiipad.nro` from GitHub Releases if there is one, and offers to restart into it. The **Update** button does the same on demand.

---

## Installation

1. Download `amiipad.nro` from [Releases](https://github.com/toadharvard/amiipad/releases/latest).
2. Copy it to `sdmc:/switch/amiipad/amiipad.nro`.
3. Tap physical amiibo on the right stick to dump them automatically, or copy your own NTAG215 `.bin` files (540 or 572 bytes) into `sdmc:/switch/amiipad/amiibo/`.
4. Launch **Amiipad** from hbmenu or a forwarder.
5. On the target console, open **Controllers → Change Grip/Order** to pair.

All runtime data is stored cleanly inside `sdmc:/switch/amiipad/` (`amiipad.log`, `address.bin`, `bonds.tlv`, `favorites.txt`, `theme.txt`, `cache/`, `amiibo/`).

---

## Building

Requires [devkitPro `devkita64`](https://devkitpro.org/) (or Docker):

```bash
docker run --rm --network none -v "$PWD":/work -w /work devkitpro/devkita64:latest make -j4
```

Output: `amiipad.nro`.

---

## Credits & Licenses

- Pro Controller HID & NFC protocol port: [JereDev-Source/esp32-switch-controller](https://github.com/JereDev-Source/esp32-switch-controller) (GPL-3.0)
- Bluetooth stack: [BlueKitchen BTstack](https://github.com/bluekitchen/btstack)
- Amiibo metadata & compatibility API: [N3evin/AmiiboAPI](https://github.com/N3evin/AmiiboAPI)
- Font: [Noto Sans](https://github.com/notofonts/noto-fonts) (OFL-1.1)

Licensed under **GPL-3.0** — see [LICENSE](LICENSE).
