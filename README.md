# amiiguitar 1.5 • Switch Lite controller relay

This is prepatched source. The Lite's handheld controls, multitouch surface and one directly connected Wii Remote with a Guitar Hero Les Paul share one outgoing Bluetooth Pro Controller. They work independently and together. A guitar is optional.

## Build and install

1. Extract the whole project to a short path without spaces. On Windows with Docker Desktop in Linux container mode, run `build.cmd`. On Linux or macOS, run `sh build.sh`. From a devkitPro shell with devkitA64 and libnx, run `make -j4 package`. The first Docker run needs an internet connection to pull its image. This source archive does not include a compiler or a prebuilt NRO.
2. After a successful build, copy the **switch** folder inside **dist** to the root of the Lite SD card. The app is /switch/amiiguitar/amiiguitar.nro. The included strum-ly.txt and strum-dpad.txt are presets. To activate one, copy it to /switch/amiiguitar/guitar.txt and restart. If that file is absent, amiiguitar uses /switch/amiiguitar/guitar.txt if present, then the built-in defaults. Upgrading preserves existing guitar.txt files. Radio identity, bonds and logs remain under /switch/amiiguitar/.
3. Start amiiguitar from hbmenu. The app takes over the built-in Bluetooth radio, so Horizon and MissionControl wireless connections drop. If using a guitar, plug it into the Wii Remote, tap Find guitar and press 1 and 2 together. Watch the center status for Live. A scan window lasts about 30 seconds. You can retry at any time while idle.
4. Open Controllers → Change Grip/Order on the receiving Switch. Pair amiiguitar first and press L and R together when prompted. The receiving console determines the player number. The top status shows the receiving link separately from the guitar.
5. Pair additional compatible controllers directly to the receiving console for players 2 and up. This version exposes one Bluetooth address, one HID device and one outgoing input stream. It cannot turn several wireless inputs on a single Lite into separate player slots. It contains no generic wireless Pro Controller host.
6. Hold the top-right exit button for 1.4 seconds to close normally. If Horizon Bluetooth does not recover, reboot the Lite. For pairing issues retain /switch/amiiguitar/amiiguitar.log and previous.log.

## Audio guitar quick start

1. Connect a guitar audio source to the Switch running amiiguitar. The receiver only needs the usual Pro Controller connection. No Wii Remote is required for audio play. The **Find guitar** button is for the wireless Wii Remote only.
2. Tap **Audio off** at the top of the screen to cycle through **AUX mic**, **Line-in**, **USB-C mic**, and **Off**. Capture starts disabled on every launch. Only live pitch and level data drive the controller. Audio stays in memory and is neither recorded to disk nor sent to the other console.
3. Mute the strings. Use the small **Audio gate** −/+ buttons to put the white marker above idle noise. Play softly and check that the level crosses it. The big −/+ buttons remain controller buttons. A red meter tip means the input is hot. Reduce source gain if it clips.
4. The five lights under Capture and Home show the detected frets. Play F2 and expect green plus a short downstrum. Open A2 and low-E fret 5 both produce red. Hold the sound to sustain frets and mute to release. A new note, added pitch or sufficiently strong re-pick triggers a new strum. A clean mute between identical notes is most reliable.
5. For an optional check, play tests/fret-check.wav from another device into your audio setup. Expect green, red, yellow, blue, orange, green one octave higher, green+red, then green+red+blue. The gap after each sound should release every audio button.

### Input routing

- **AUX mic** requests the built-in headset microphone path on a compatible four-pole CTIA connection.
- **Line-in** searches for a line or AUX capture endpoint. If none is listed, it tries the headset input. This selects a software route and cannot change the electrical characteristics of the jack. Use a compatible input or appropriately matched audio interface for a guitar pickup or line-level source.
- **USB-C mic** requests a USB audio capture endpoint such as Uac. A USB adapter must provide input and be exposed by Horizon. An output-only dongle cannot capture audio.
- The current implementation accepts 48 kHz signed 16-bit PCM with one or two channels. If the status shows an error, reconnect the device, cycle the audio selector, and check /switch/amiiguitar/amiiguitar.log for available inputs, requested name, actual name and result code. For unusual names, set JACK_NAME, LINE_NAME or USB_NAME in audio.txt. Select CHANNEL 1 or 2 for an interface wired on one side or to avoid stereo cancellation.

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

### Tuning

Copy /switch/amiiguitar/audio-example.txt to /switch/amiiguitar/audio.txt and restart to change persistent settings. Touch adjustments last until exit. Default opening threshold is −32 dBFS. Once open, the gate closes after 20 ms below −41 dBFS. The strum lasts 40 ms while held frets stay pressed. Change OPEN_DB, HYST_DB, CUT_MS and STRUM_MS to suit your instrument. BANDS is a 12-character pattern from E through D♯. POLY 1 favors single-note runs.

The detector uses 10 ms blocks and up to 80 ms of pitch history. It needs at least 60 ms of stable signal for a new attack, plus capture, Bluetooth and game latency. For best results use a clean, isolated guitar signal. Harmonic suppression can miss quieter octave notes or close chords. Distortion, room noise and backing tracks can cause extra frets. Notes sharing one color collapse onto one button. The calibration tests use synthesized tones, not live recordings. Actual Switch audio endpoints, levels, latency and real guitar tracking need hardware testing.

## Controls

- Drag either stick. Each tracks its own finger, including when fingers cross. Use L3 and R3 for clicks. Touch the D-pad corners for diagonals. Buttons light up for both physical and touch input. HOME and CAPTURE are available on screen.
- Buttons combine across sources. Opposite D-pad directions cancel. Each stick axis uses the largest absolute input except during the audio downstrum. No motion controls or rumble feedback are implemented.
- Green L, red R, yellow ZL, blue ZR, orange B, plus +, minus X. Strum defaults to left stick Y and whammy to right stick X. Set STRUM DPAD for digital strumming. Whammy calibration is estimated. See guitar.txt.
- No NFC reading, writing, tag emulation, tag database, catalog updater or network services. Only simple and standard controller input modes and ordinary controller replies remain.

## Verification and provenance

Run `sh tests/run.sh` on a Linux host with GCC and sanitizer support. The host tests simulate Bluetooth traffic. Switch compilation, actual radio pairing and touch latency need hardware validation. The included preview is rendered by the same deck code with simulated status. The textures are already built. Only if changing layout, run `python3 tools/layout.py` with Pillow from this directory.

Derived from toadharvard/amiiguitar d503106ff1645ff8b3c26512600b627bf1613743 and the experimental R2 guitar relay. The UI, input merging and controller-only protocol changes are local. See LICENSE, include/references.h, the vendor licenses and original notices, and romfs/FONT-LICENSE.txt. Some historical upstream credit notices describe components removed from this distribution.
