# zentimer

A cousin of the pomodoro timer for the ESP32 **"Cheap Yellow Display"** (CYD, board ESP32-2432S028R).
Pick a **15, 25 or 45 minute** focus and a **5 or 15 minute** break, tap Start. During the break, a
calming quote fills the screen and changes every minute. Chimes play on a **Bluetooth speaker** you
pair right on the device, and the quotes can be **updated from a URL over Wi-Fi** or **sent from your
computer over USB**.

Built with [Claude Code](https://claude.com/claude-code). Screens were designed in Claude Design and
implemented from there.

- [What you need](#what-you-need)
- [Quick start: 1-2-3](#quick-start-1-2-3)
- [Using the timer](#using-the-timer)
- [Quotes](#quotes)
- [How it works](#how-it-works)
- [Troubleshooting](#troubleshooting)
- [Developing](#developing)
- [Notes for Claude (and other AI agents)](#notes-for-claude-and-other-ai-agents)

---

## What you need

| | |
|---|---|
| **Board** | ESP32-2432S028R "Cheap Yellow Display": ESP32-WROOM, 2.8" 320×240 ILI9341 touchscreen, CH340 USB chip. The single micro-USB version is the one tested. |
| **Cable** | A micro-USB cable that carries **data** (some only charge). |
| **Speaker** (optional) | Any **Bluetooth Classic** speaker (A2DP), for example a JBL. BLE-only devices won't work. Without one, chimes go to the board's 2-pin `SPEAK` connector, if a small 8 Ω speaker is plugged in. |
| **Wi-Fi** (optional) | Only needed to update quotes from a URL. 2.4 GHz only (ESP32 limit). |
| **Computer** | Tested on macOS (Intel) with Python 3.11. Linux works the same way; see the port note in step 3. |

The board's own specs: ESP32-D0WD-V3, 4 MB flash, Wi-Fi + Bluetooth Classic.

## Quick start: 1-2-3

### 1. Install PlatformIO (once per computer)

PlatformIO builds and flashes the firmware. Install it into its own Python virtual environment:

```bash
python3 -m venv ~/.platformio/penv
~/.platformio/penv/bin/pip install --upgrade pip platformio esptool
```

Optionally, put it on your PATH so you can type `pio` instead of the full path:

```bash
echo 'export PATH="$HOME/.platformio/penv/bin:$PATH"' >> ~/.bash_profile
```

> **macOS + Homebrew:** `brew install platformio` failed on the Intel Mac this was built on (it compiles
> a dependency from source and hits `'cstdint' file not found`). The venv route above avoids that.

### 2. Get the code and plug in the board

```bash
git clone https://github.com/mariochampion/zentimer.git
cd zentimer
```

Plug the CYD in, then check that it shows up as a serial port:

```bash
ls /dev/cu.usbserial-*
```

You should see something like `/dev/cu.usbserial-110`. (The number depends on which USB socket you use.)
macOS has the CH340 driver built in. To confirm the chip answers, run this. It prints the chip type and `4MB` flash:

```bash
~/.platformio/penv/bin/esptool.py --port /dev/cu.usbserial-110 flash_id
```

### 3. Flash the firmware and the quotes

From the `zentimer` folder:

```bash
~/.platformio/penv/bin/pio run -e cyd -t upload
```

```bash
~/.platformio/penv/bin/pio run -e cyd -t uploadfs
```

The first command builds and flashes the firmware. The first build downloads the toolchain and libraries,
which takes a few minutes. The second command copies `break-quotes.txt` onto the board's storage.

> **Port:** `platformio.ini` looks for `/dev/cu.usbserial-*` (macOS). On Linux, add
> `--upload-port /dev/ttyUSB0` to the commands (or edit `upload_port` / `monitor_port` in `platformio.ini`).

The board restarts into the menu. **That's it.** Optional next steps, all on the touchscreen:

- **Settings → Speaker:** put your speaker in pairing mode and tap its name. It's remembered and
  reconnects on every boot. Set the chime volume here too.
- **Settings → Wi-Fi:** Scan, tap your network, type the password. It's saved only if the connection works.
- **Settings → Quotes → Edit URL**, then **Update from URL** (see [Quotes](#quotes)).

## Using the timer

```mermaid
flowchart LR
    Menu["Menu<br/>pick focus 15/25/45<br/>pick break 5/15"] -->|Start| Focus["Focus<br/>gold blocks fill in a spiral"]
    Focus -->|time's up, chime| Done["Good Joy!<br/>change break length<br/>starts in 5 s"]
    Done -->|after 5 s| Break["Break<br/>a new quote every minute"]
    Break -->|time's up, chime| Menu
    Focus -->|Back| Menu
    Break -->|Back| Menu
    Menu -->|Settings| Settings["Settings<br/>Speaker / Quotes / Wi-Fi"]
    Settings -->|Back| Menu
```

- **Pause / Resume** during focus or a break. Pausing freezes the time, the blocks and the current quote.
- Your focus and break choices are remembered across reboots.
- The RGB LED on the back: red = focus, green = break, blue = paused, white = done.

**Hidden extras** (mostly for testing):

| Gesture | Effect |
|---|---|
| Hold the **15 min** button for 3 seconds | It becomes **30 sec**: the next Start runs a 30-second focus. A normal tap (or a reboot) turns it off. |
| During a break, tap the **left / right half** of the quote | Previous / next quote. |

## Quotes

`break-quotes.txt` holds one quote per line. Blank lines and lines starting with `#` are ignored.
Curly quotes, dashes and ellipses are converted to plain ASCII, because the display fonts are ASCII only.
Quotes are sized to fit the screen automatically: short ones are big, and long ones (about 190 characters)
use a smaller font.

There are three ways to get quotes onto the board:

| How | When to use it | Steps |
|---|---|---|
| **Flash with the firmware** | First setup | `pio run -e cyd -t uploadfs` (step 3 above). This replaces everything on the board's storage. |
| **From your computer over USB** | You edited `break-quotes.txt` | Run the bridge (below), then tap **Settings → Quotes → Update local file**. |
| **From a URL over Wi-Fi** | Quotes hosted online (your site, a GitHub raw link) | Set up Wi-Fi, then **Settings → Quotes → Edit URL** and **Update from URL**. The URL must return plain text, not a web page. |

The USB bridge is a small script that answers the board's "send me the file" request. It also prints the
board's log, so it doubles as a serial monitor:

```bash
~/.platformio/penv/bin/python scripts/quotes_bridge.py
```

Stop it with Ctrl+C before flashing, because only one program can use the port at a time.

The local file and the downloaded file are kept separately on the board. The Quotes screen shows which one
is in use and how many quotes it has.

## How it works

### Code map

```mermaid
flowchart TB
    main["main.cpp<br/>screens, touch, state machine,<br/>boot modes, dev commands"]
    main --> ui["ui.cpp<br/>all drawing: buttons, focus spiral,<br/>quote auto-fit, panels"]
    main --> kb["keyboard.cpp<br/>on-screen keyboard"]
    main --> timer["session_timer.cpp<br/>millis() countdown, pause"]
    main --> quotes["quotes.cpp<br/>load, pick, install new files"]
    main --> sound["sound.cpp<br/>chimes + volume"]
    main --> net["net.cpp<br/>Wi-Fi scan/join, HTTPS download"]
    main --> usb["usb_transfer.cpp<br/>file over USB serial"]
    main --> settings["settings.cpp<br/>saved settings (NVS)"]
    sound --> bt["bt_speaker.cpp<br/>Bluetooth A2DP: scan, pair,<br/>reconnect, synthesised bells"]
    usb <-.USB cable.-> bridge["scripts/quotes_bridge.py<br/>(on your computer)"]
    quotes --> fs[("LittleFS<br/>/break-quotes.txt<br/>/quotes-online.txt")]
    net --> fs
    usb --> fs
```

| File | What it does |
|---|---|
| `platformio.ini` | Board, pinned library versions, display pins (as build flags), partition table. Env `cyd` is normal; env `cyd-fast` makes every "minute" one second, for testing. |
| `src/config.h` | Session lengths, pins, touch mapping. |
| `scripts/sync_data.py` | Runs before each build and copies `break-quotes.txt` into `data/` (the folder `uploadfs` sends). Edit the root copy. |
| `CLAUDE.md` | The full build log: every decision, measurement and gotcha. Read it before changing anything big. |

### Bluetooth and Wi-Fi share one radio (and not enough memory)

The ESP32 has one 2.4 GHz radio and about 300 KB of RAM. With a Bluetooth speaker connected, there isn't
enough memory left for an HTTPS download, which needs about 45 KB in one block. So the firmware restarts
into short-lived modes that run Wi-Fi *before* Bluetooth starts:

```mermaid
sequenceDiagram
    participant You
    participant Board
    You->>Board: Settings → Quotes → Update from URL
    Board->>Board: save "download next boot" flag, restart
    Note over Board: boot without Bluetooth (~199 KB free)
    Board->>Board: join Wi-Fi, download, check the file, Wi-Fi off
    Board->>Board: start Bluetooth, reconnect speaker
    Board->>You: Quotes screen: "Updated! … N quotes"
```

**Settings → Wi-Fi** works the same way: the screen opens after a restart with Bluetooth held off, and
**Back** restarts again to bring Bluetooth back cleanly. Each restart takes about 2 seconds.
`CLAUDE.md` has the measurements behind this.

### Saved settings

Everything you set on the device is stored in the ESP32's NVS (non-volatile storage), **not** in this repo:
the speaker, Wi-Fi network and password, quotes URL, volume and last focus/break choice. It survives reboots
and re-flashing the firmware. The Wi-Fi password is stored as plain text on the chip.

## Troubleshooting

| Symptom | Likely cause / fix |
|---|---|
| `ls /dev/cu.usbserial-*` shows nothing | The cable is charge-only, or (on older macOS, Windows) the CH340 driver is missing. |
| Upload fails with "port doesn't exist" or "busy" | Another program has the port: stop `quotes_bridge.py` or `pio device monitor`. Unplug and replug the board. |
| Screen is white, mirrored, or the colours are wrong | Your CYD has a different panel (some two-USB-port versions use ST7789). Change `-DILI9341_2_DRIVER=1` in `platformio.ini`. |
| Taps land in the wrong place | Touch calibration is approximate: adjust `TOUCH_X_MIN/MAX`, `TOUCH_Y_MIN/MAX` in `src/config.h`. |
| Speaker never shows up when scanning | It must be in pairing mode and support Bluetooth Classic (A2DP). A scan takes about 10–15 s. |
| "Download failed: connection refused" | This means "couldn't connect", not literally refused. Check the Wi-Fi network and the URL. The log (via the bridge) shows the real reason. |
| "URL gave a web page, not a text file" | The URL returns HTML: use the raw text link (for GitHub, the "Raw" button URL). |
| "No answer from computer" on Update local file | `scripts/quotes_bridge.py` isn't running. |
| Build fails in the ESP32-A2DP library with `btStartMode` not declared | You've upgraded it past v1.8.8, which needs Arduino core 3.x. Keep the pinned version. |

## Developing

Build without flashing:

```bash
~/.platformio/penv/bin/pio run -e cyd
```

Flash the fast-time build, where every minute is one second, so a whole session runs in about 35 seconds:

```bash
~/.platformio/penv/bin/pio run -e cyd-fast -t upload
```

Watch the log (the bridge does this too):

```bash
~/.platformio/penv/bin/pio device monitor
```

The firmware also accepts **developer commands** over the serial port, one per line, so flows can be tested
without touching the screen. For example, `@@CMD:start` presses Start, `@@CMD:quote-next` shows the next quote
during a break, and `@@CMD:heap` prints free memory. The full list is at `pollSerialCommands()` in
`src/main.cpp` and in `CLAUDE.md`.

Pinned versions (don't bump casually; see `CLAUDE.md` for why):
`espressif32@6.9.0` (Arduino core 2.0.17), `TFT_eSPI@2.5.43`, `ESP32-A2DP v1.8.8`. (Touch is read directly by `src/touch.cpp`, ported from XPT2046_Touchscreen.)

## Notes for Claude (and other AI agents)

If you're an agent picking this project up:

1. **Read `CLAUDE.md` first.** It's the project's memory: hardware details, why each library version is
   pinned, the Bluetooth/Wi-Fi memory measurements and the boot modes that came out of them, the design
   palette, and the dev-command list.
2. **Use the full tool paths:** `~/.platformio/penv/bin/pio` and `~/.platformio/penv/bin/esptool.py`.
   Don't try to install PlatformIO with Homebrew.
3. **You can't see the screen.** Verify through the serial log after every flash, and drive the device
   with the `@@CMD:` developer commands instead of asking for taps. Ask the person not to touch the screen
   during a scripted test, because their taps interleave with your commands. Leave visual checks to them.
4. **Only one program can hold the serial port.** Stop any running `quotes_bridge.py` or monitor before
   flashing. Opening the port resets the board once (CH340 behaviour on macOS).
5. **Keep memory in mind.** With Bluetooth connected, there's about 95 KB free. Anything new that uses
   Wi-Fi, TLS or big buffers needs the "restart with Bluetooth paused" pattern described above.
6. **Keep `CLAUDE.md` current** when you change behaviour or make a decision worth remembering.

## TODO

- Add a local speaker (the CYD doesn't ship with one) and fix the onboard-speaker fallback chime
- Keep adjusting the UI (icons, smoother fonts)
- Chime choices: play the WAVs in the microSD card's `/chimes` folder (card support is in; playback is next)
- Proper touch calibration

## Credits

Break quotes in `break-quotes.txt` are by Thich Nhat Hanh, collected from Goodreads, and included here as
samples for personal, non-commercial use. Libraries: [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI),
[XPT2046_Touchscreen](https://github.com/PaulStoffregen/XPT2046_Touchscreen) (its touch sampling is ported into `src/touch.cpp`),
[ESP32-A2DP](https://github.com/pschatzmann/ESP32-A2DP).
