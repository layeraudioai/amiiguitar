# Riitarrd - Riitar (Relay Guitars and Wii Guitars from cfw'd ns1 to no cfw ns1/2) Research & Development

Turn a CFW Nintendo Switch (v1, v2, OLED, or Lite) into a wireless **Switch Pro Controller with WiiRemote + GH3WiiGibsonLesPaulGuitars** or **Real Guitar** over native Bluetooth.

Works with **Nintendo Switch 2**, **Nintendo Switch**, **macOS**, **Windows**, **Linux**, and **Steam Deck** as the receiver — no CFW, PC, dongle, or ESP32 required.

## Riitarrd 1.10.0

### Touchscreen fretboard

Open **Settings → Pitch mapping → Fretboard**. It is also available under **Trained positions**. No calibration is required.

![Fretboard showing A2, E3 and C4 mapped to green, blue and orange](fretboard.png)

1. Choose **Note** for one pitch or **Chord** for a shape. The high E string is on top and the low E string is at the bottom. Fret 0 is open. Tap one fret per sounding string. Tap it again in Chord mode to mute it.
2. Choose any tile below the neck. Its five slots run green, red, yellow, blue and orange from left to right. The first row contains five singles and ten pairs. The second contains ten triples, five four-color outputs and all five together. Each cell on the neck shows the individual note mapping. White cells show your selection. The outlined tile shows its custom output.
3. **Clear** deselects the shape. The arrows browse your rules. **Reset rule** removes the selected override. Return with **< Settings** and tap **Save and apply**. Cancel discards changes. Up to 256 rules are stored in audio.txt separately from the AUX training data.

All audio inputs use the same manual rules. Matching uses the exact set of detected pitches including octave. Equivalent fingerings and doubled unisons share a rule. A matching manual rule takes priority over calibration. Otherwise a recognized trained chord keeps its output. Untrained chords combine manual single-note outputs and the remaining pitches' automatic colors. Existing calibration exercises are unchanged.

Detection supports up to five distinct simultaneous pitches. Check **AUX profile → AUX maximum voices** or **Gate and notes → Maximum voices** for complex shapes. The number of output colors is independent of this limit. Missing, extra or harmonically ambiguous pitches can prevent an exact match.

### Quiet high E notes

Settings → Pitch mapping → High E sensitivity defaults to 6 dB. Try 8 dB for soft picks or reduce to 0 to disable. Save and apply. This affects all inputs, including saved AUX profiles. It detects pitches from E4 through C#6 on any string. The extra opening sensitivity requires a clear single pitch over 50 ms. It cannot separate two strings playing the same pitch or guarantee detection inside a loud chord. The high E calibration prompts accept a signal 7 dB above measured room noise while retaining the target pitch and hold checks.

### Pair a Wii guitar

1. Plug the remote into the guitar. Open **Settings → Radio and routing → Wii pairing**. Choose **1 + 2 (guest)** for the default temporary connection or **Red SYNC** for the pairing button behind the battery cover. Save and apply.
2. Tap **Find guitar**, then press the buttons for the selected mode while the scan is active. Wait for **Live**. If the first attempt expires, tap Find guitar and put the remote back into discovery.
3. When upgrading, keep your current guitar.txt, address.bin and bonds.tlv. Copy the new riitarrd.nro from the build. Do not clear receiver pairings to retry a guitar.
4. If setup fails, record the stage and hexadecimal status on screen. Exit and copy /switch/riitarrd/riitarrd.log before another launch. Include the Guitar lines and the selected pairing mode.

The Bluetooth worker keeps the PIN buffer valid for deferred sends, retries a busy pairing response and repeats extension initialization once on the same connection. Guest sessions no longer reuse a saved Wii key. SYNC can renew a rejected Wii key on the next connection. The receiver still uses its normal bond storage. The guitar.txt option is WII_PAIR GUEST or WII_PAIR SYNC.

### Settings and pitch tracking

Tap **Settings** next to Calibrate. Select **Pitch mapping**, change **Pitch engine** to **Adaptive AI**, then tap **Save and apply**. Standard remains the default. The learned classifier uses existing AUX3 profiles. If the page says **Run Calibrate**, complete the guide for personalized mappings. Phase tracking also works without a profile.

![On-device settings](settings.png)

### Touch controls

Tap a section on the left, then tap or hold the minus and plus buttons. Tap a device name for the built-in keyboard. Clear a name to restore automatic selection. **Undo all edits** restores the values from when you opened the menu. **Cancel** closes without saving. Opening settings neutralizes controller output until you return. Finish or cancel calibration before opening Settings.

Saving reloads input and guitar options, briefly reopening capture. The UART speed takes effect at the next launch. The radio page also sets the input used at launch, which defaults to Off. Current input is a session selection. Settings save in /switch/riitarrd/. Saving rewrites audio.txt, changed guitar.txt and changed uart-baud.txt using the supported options. A .previous copy of each replaced text file retains the earlier content. Back up customized files before installing an update.

- **Gate and notes** sets general detection defaults. **AUX profile** and **AUX colors** override them on the headset route when a saved profile is enabled. The calibrated channel is on **Radio and routing**.
- **Guitar frets**, **Other bindings** and **Strum and whammy** cover key assignments, strum direction mappings, whammy range, lead time, minimum hold, late fret handling and queue expiry.
- **Trained positions** cycles through all 132 individual positions and four chord shapes. Change the output with the second row. Quality, levels, offsets and harmonic measurements are read-only. Recalibration replaces profile edits. Skipped chord rows need training before they can match.
- **Pitch mapping** offers phase blend, note boundary lock and minimum AI vote. See [the pitch guide](AUX.md) for details.

### Controller and calibration features

This source package updates [main at a6452bf](https://github.com/layeraudioai/riitarrd/commit/a6452bf83f95c510b8fcfd8ef0a0a591688c78a9). It includes synchronized guitar strums, more forgiving chord recognition, shorter calibration trials, brief dropout tolerance and a **Skip chords** button. See [AUX calibration](AUX.md) for setup, saved profiles and editing fret outputs.

![Optional chord calibration](chords.png)

### Strum timing

With the default settings, the Wii guitar and microphone share a four-stroke queue. Each stroke sends its fret combination first, then the strum with those frets for at least two accepted input reports. A neutral strum report separates fast strokes and can carry the next chord. The normal 15 ms report interval adds about 15 ms of lead time and gives a short tap about 30 ms of button-down time. Delays in Bluetooth transport can increase both. Replies and failed sends do not advance the sequence.

This works with D-pad and left-stick strumming. A held Wii bar stays pressed. If the bar arrives first, a fret packet within 15 ms can fill an open stroke before its first report. Disconnects clear pending strokes. At queue capacity the newest pending stroke is replaced, and events expire after 150 ms to avoid delayed playback. Touch controls, handheld controls, whammy and menu keys remain live.

## Build and install

1. Extract the entire source ZIP. On Windows, run `build.cmd` with Docker Desktop in Linux container mode. On Linux or macOS, run `sh build.sh`. A devkitPro shell with devkitA64 and libnx can run `make -j4 package`. The first Docker build needs internet access for the image.
2. After building, copy `dist/switch` to the SD root. The top-level `switch` folder only contains the source preset. The build produces `dist/switch/riitarrd/riitarrd.nro`. The bundled guitar.txt uses D-pad strumming and inverted RX whammy. Keep your existing guitar.txt if you have customized it. Both alternate presets use normal RX.
3. Launch Riitarrd in hbmenu. For a Wii guitar, connect the Wii Remote to the guitar, tap **Find guitar** and follow the selected pairing mode. For a real guitar, connect a compatible headset mic, tap **Calibrate** and follow the prompts. The app takes over the built-in radio and disconnects Horizon controllers while running.
4. On the receiving Switch, open **Controllers → Change Grip/Order** and pair. For the repository's Stage Tour setup, remap L to A, R to B, ZL to X, ZR to Y, B to ZL and X to Minus on the receiver. Select guitar controller mode in the game.
5. Hold **Hold to exit** for 1.4 seconds. Configuration, pairing data and logs live under `/switch/riitarrd/`. Copy riitarrd.log before launching again if you need to diagnose a problem.

Run `sh tests/run.sh` from a Linux shell for host checks. Actual audio and Bluetooth behavior still need console testing.

### Five-color mapping

Concert tuning uses A4 = 440 Hz. The 46 semitones run from open low E2 (82.41 Hz) to high E fret 21, C♯6 (1108.73 Hz). Before calibration the following default pattern repeats each octave.

| Pitch classes | Fret | Pro button |
| --- | --- | --- |
| E, F, F♯ | Green | L |
| G, G♯, A | Red | R |
| A♯, B | Yellow | ZL |
| C, C♯ | Blue | ZR |
| D, D♯ | Orange | B |

Audio and the Wii guitar share the digital fret and strum bindings from guitar.txt. With STRUM LY the audio downstrum takes priority on left Y for the pulse only. STRUM DPAD sends the configured DOWN button instead. Silence releases the audio contribution while physical controls stay available.

## Credits

- Pro Controller HID port from [JereDev-Source/esp32-switch-controller](https://github.com/JereDev-Source/esp32-switch-controller) (GPL-3.0)
- Bluetooth stack from [BlueKitchen BTstack](https://github.com/bluekitchen/btstack)
- Font from [Noto Sans](https://github.com/notofonts/noto-fonts) (OFL-1.1)
- Original [amiipad](https://github.com/toadharvard/amiipad) by toadharvard
- ChatGPT (https://chatgpt.com)

Licensed under **GPL-3.0**. See [LICENSE](LICENSE).
