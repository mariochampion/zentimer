# CYD Focus Timer

A focus/break timer on an ESP32 "Cheap Yellow Display" (ESP32-2432S028R): 15/25/45 min
focus, 5/15 min breaks, a random quote shown during breaks, and chimes played on a
Bluetooth speaker picked on the device.

This file records what was set up and decided, so the same process can be repeated on
another board. Keep it current as steps are added.

## Hardware (first board, confirmed working)

| Part | Detail |
|---|---|
| Board | ESP32-2432S028R (CYD), single micro-USB |
| Chip | ESP32-D0WD-V3 rev 3.1, 4MB flash, Wi-Fi + Bluetooth Classic |
| USB-serial | WCH CH340 (USB 1a86:7523), built-in macOS driver, shows as `/dev/cu.usbserial-<n>` (`-110`, `-10`… depends on the USB socket; `platformio.ini` and the bridge auto-detect it) |
| Display | ILI9341, 320x240, works with `ILI9341_2_DRIVER` (colours/orientation confirmed correct) |
| Touch | XPT2046, read with **bit-banged SPI** (`src/touch.cpp`) so the VSPI controller is free for the microSD card |
| microSD | Slot on VSPI (CS 5, SCK 18, MISO 19, MOSI 23). FAT32. Tested with a 16 GB SDHC card |

Pins (also in `src/config.h` and `platformio.ini`):
- Display (HSPI): MISO 12, MOSI 13, SCLK 14, CS 15, DC 2, RST -1, backlight 21
- Touch: CLK 25, MOSI 32, MISO 39, CS 33, IRQ 36 (bit-banged, not a hardware SPI controller)
- microSD (VSPI): CS 5, SCK 18, MISO 19, MOSI 23
- RGB LED (active LOW): R 4, G 16, B 17
- Speaker connector ("SPEAK", 2-pin JST 1.25 mm, on-board amp): GPIO 26 = built-in DAC channel 2

Some CYD versions (e.g. ones with two USB ports) use an ST7789 panel. If colours are
inverted, the image is mirrored, or the screen stays white, change the driver flag in
`platformio.ini` first.

## Toolchain decisions

- **PlatformIO + Arduino framework.** MicroPython was ruled out because it only supports
  BLE, and Bluetooth speakers need Classic A2DP. ESP-IDF would give more control than needed.
- **PlatformIO installed in a Python venv at `~/.platformio/penv`**, not through Homebrew.
  `brew install platformio` fails on this Intel Mac: it compiles a dependency from source and
  hits `'cstdint' file not found` (broken C++ headers). Don't retry Homebrew.
- Pinned versions, so builds are repeatable:
  - `platform = espressif32@6.9.0` (Arduino core 2.0.17)
  - `bodmer/TFT_eSPI@2.5.43`, configured entirely through `build_flags` (no editing the library's `User_Setup.h`)
  - (`XPT2046_Touchscreen` v1.4 was used until 2026-12-05; its sampling maths now live in `src/touch.cpp`)
  - `ESP32-A2DP` from GitHub at **`v1.8.8`**. v1.8.9 needs Arduino core 3.x (`btStartMode` not declared) and won't build on core 2.0.17.
- Partition table `huge_app.csv` (3MB app + ~900KB filesystem, no OTA). Bluetooth pushes the
  firmware to about 1.2MB, more than the default 1.2MB app slot allows.
- Filesystem: LittleFS.

## Setting up a new board (steps done so far)

1. Plug in the board and find its port: `ls /dev/cu.*`. A CYD shows up as `/dev/cu.usbserial-*`.
   `platformio.ini` uses the pattern `/dev/cu.usbserial-*`, so any socket works (only one board plugged in at a time).
2. Install PlatformIO (once per Mac):
   ```bash
   python3 -m venv ~/.platformio/penv
   ~/.platformio/penv/bin/pip install --upgrade pip platformio esptool
   ```
   Optionally add `export PATH="$HOME/.platformio/penv/bin:$PATH"` to `~/.bash_profile`.
3. Check that the chip responds (it reports chip type, MAC, flash size):
   ```bash
   ~/.platformio/penv/bin/esptool.py --port /dev/cu.usbserial-110 flash_id
   ```
4. Flash the firmware: `~/.platformio/penv/bin/pio run -e cyd -t upload`
5. Upload the quotes file: `~/.platformio/penv/bin/pio run -e cyd -t uploadfs`
6. Check the boot log over serial (`pio device monitor`, or reset and read at 115200).
   It should show `[quotes] N loaded` and `[boot] focus timer ready`.
7. On the device, tap **Settings > Speaker** and pick a Bluetooth speaker that's in pairing mode.
   It's saved, and reconnects on every boot. (Confirmed working: pairing and chime playback.)
8. **Settings > Wi-Fi**: Scan, tap your network, type the password on the on-screen keyboard.
   It's only saved if the connection works.
9. **Settings > Quotes**: Edit URL, then Update from URL.
10. To send an edited `break-quotes.txt` from the Mac: run the bridge, then tap **Settings > Quotes > Update local file**:
    ```bash
    ~/.platformio/penv/bin/python scripts/quotes_bridge.py
    ```
    The bridge also prints the board's log, so it works as the serial monitor. Stop it (Ctrl+C) before flashing.
    Opening the port resets the board once (the CH340 driver on macOS toggles reset even with DTR/RTS off).

The first time, a hardware smoke test (colour bars + touch dots + LED) was flashed before
the app, to confirm the display driver and touch. Worth repeating on an unfamiliar board.

## Project layout

- `platformio.ini`: env `cyd` (normal), and `cyd-fast`, where each "minute" lasts 1 second, for testing the flow
- `src/config.h`: durations, pins, touch mapping, quotes path
- `src/main.cpp`: screens (Menu, Session, Done, Settings, Speaker, Quotes, Wi-Fi, Keyboard), touch handling, state machine
- `src/ui.cpp/.h`: all drawing (buttons, focus spiral blocks, break minute bar, word-wrapped quotes, generic "panel" screen used by all settings screens, busy screen)
- `src/keyboard.cpp/.h`: on-screen keyboard (letters with a caps toggle, symbols layer; `/ . - _` on the letters layer for URLs)
- `src/settings.cpp/.h`: NVS key/value store (`settings` namespace: `url`, `ssid`, `pass`, `qsrc`, and the
  one-shot boot flags `dl`, `wm`, `boot`)
- `src/net.cpp/.h`: Wi-Fi scan/connect/off and the HTTP(S) download into LittleFS
- `src/usb_transfer.cpp/.h` + `scripts/quotes_bridge.py`: the board asks the computer for a file over USB serial
  (`@@FILE?name` → `@@FILE:size:sum` + 256-byte chunks, each acknowledged with `@@ACK`).
  The bridge only shares the files in its `ALLOWED` set (currently `break-quotes.txt`)
- Developer serial commands (let Claude test without touching the screen; ignored during a session):
  `@@CMD:update-local`, `@@CMD:update-url` (Quotes screen buttons), `@@CMD:wifi` (open Wi-Fi setup),
  `@@CMD:wifi-scan`, `@@CMD:wifi-rejoin` (re-test the saved network), `@@CMD:wifi-back`, `@@CMD:heap` (free memory),
  `@@CMD:focus0/1/2` (pick 15/25/45 on the menu), `@@CMD:start` (press Start), `@@CMD:break` (start the chosen break directly from the menu),
  `@@CMD:quick` (the secret 30-second test focus), `@@CMD:quote-next` / `@@CMD:quote-prev` (during a break),
  `@@CMD:speaker` (open the Speaker screen), `@@CMD:vol-up` / `@@CMD:vol-down` (press + / - there),
  `@@CMD:sd` (re-scan the card), `@@CMD:chimes` (open the Chimes screen), `@@CMD:chime-next` / `chime-prev` /
  `chime-yes` (use it), `@@CMD:chime-end` (play the end-of-timer chime). Tests that press chime-yes change the
  user's saved chime: set it back afterwards.
  With `cyd-fast`, `@@CMD:start` runs the whole flow in ~35 s: focus, the 5 s done screen, break with `[quote]` logs, then the menu.
  Testing tip: ask the user not to touch the screen during a scripted run, since taps interleave with commands.
- `src/session_timer.cpp/.h`: `millis()`-based countdown with pause/resume
- `src/quotes.cpp/.h`: two sources, local `/break-quotes.txt` (from the computer) and online `/quotes-online.txt`
  (downloaded). New files land in `/quotes-incoming.tmp` and are only moved into place if they contain quotes.
  Converts smart quotes/dashes to ASCII; random pick without repeating the last one
- `src/sound.cpp/.h`: chimes + volume. Bluetooth if connected, otherwise the onboard speaker via the built-in DAC (I2S) on GPIO 26
- `src/bt_speaker.cpp/.h`: A2DP source, scan/pick/save/reconnect, synthesised bell tones
- `break-quotes.txt` (project root): one quote per line; blank lines and `#` lines are ignored.
  `scripts/sync_data.py` copies it into `data/` before each PlatformIO run, so edit the root copy.

## Design decisions

- **Not a classic pomodoro:** focus 15/25/45, breaks 5/15.
- **Flow (design v2, 2026-11-26):** on the menu you *select* a focus length and a break length (selected = white
  text, others dark), then tap **Start**. The choices are remembered in NVS (`fsel`, `bsel`). Focus ends on the
  **"Good Joy! / you get a break!"** screen, which shows the two break options (the menu choice preselected) and
  "starting in N seconds..." for 5 s, then starts the selected break. Tapping an option there changes it (no
  countdown reset). Break end: chime, then back to the menu. There's no design for a break-done screen yet.
- **Secret test mode:** hold the 15 min focus button for 3 s and it changes to "30 sec"; Start then runs a
  30-second focus (the rest of the flow is normal). A normal tap on any focus button, or a reboot, turns it off.
  It isn't saved. The hold is cancelled by sliding off the button or lifting (brief touch dropouts under
  150 ms are ignored). `@@CMD:quick` turns it on over serial. For a faster whole flow, use the `cyd-fast` build.
- Focus screen (design 2026-11-29, canvas row "Focus session: block timer (approved)"): "FOCUS" label, then
  **golden-ratio blocks (~1.618:1) that fill solid gold in a clockwise spiral**, always ending on the centre
  block. No digits, no bar. Layouts (absolute positions from the canvas build notes, in `ui.cpp` `LAYOUTS`;
  a block can span several tiles via `Cell.colSpan/rowSpan`):
  - **15 min** (artboard file `FocusBlocks5.dc.html`, a historical name) → 5 columns × 4 rows of 45×28 tiles at
    x 37/87/137/187/237, y 49/82/115/148. The 14 edge tiles fill clockwise from top-left (1 min each), then the inner
    3×2 is **one big centre block** (145×61 at 87,82) that fills last. The **30 s test focus** uses it too
    (2 s/block, centre "30s"). An earlier 5-block dice layout for 15 min was replaced by this design.
  - **25 min** → 5×5, 45×28 blocks, 1 min per block.  **45 min** → 3×3, 81×50 blocks, 5 min per block.
  - Empty blocks have a 1px #C0C0C0 outline, radius 3, black inside. Block k fills once (k+1)/n of the session has
    passed. The centre block shows the length (font 4, or font 2 on the 5×5) in grey #808080, turning white when it
    fills. On finish, the last block is drawn, then an 800 ms pause before the done screen. Only changed blocks are
    redrawn. Pause freezes them. The log prints `[blocks] N of M filled`.
  - **Back** (ends the session) and **Pause** (white text + "Resume" while paused) sit at **y 200–232** on both focus
    and break screens, matching the canvas and the menu's Start. All block layouts end at y 193, leaving a 7px gap
    (they touched when the buttons were at y 192). Font 8 is no longer used (removed).
- Break screen: **no countdown**, just a **per-minute block bar** (design 2026-11-28, artboards "Break session: 5 min"
  and "Break session: 15 min"): the 299×10 bar area at (10,173) is split into one block per minute (5 blocks with
  5px gaps, 15 with 3px gaps), each with a 1px #C0C0C0 outline. A block fills sage only once its whole minute has
  passed, so the first minute shows none filled. Filled blocks turn grey while paused. (The focus screen uses its own spiral blocks.)
  The log prints `[bar] N of M minute blocks filled` on each change. The quote is **auto-fitted** in a 296×140 box at (12,8), left-aligned and
  centred vertically, using the largest size that fits: font 4 (~26px, 28px lines) → FreeSans9pt (~18px, 22px) → font 2
  (~16px, 18px). Pages (with a "1/2" marker) only if even the smallest doesn't fit; current quotes all fit on one page.
  **A new quote every minute** of break time. Quotes get straight double quotes added if they don't start with one.
- **Hidden quote browsing:** during a break, tap the left half of the quote area (above the progress bar, y < 170)
  for the previous quote and the right half for the next. Nothing is drawn for these zones. Next steps forward
  through history first, then picks a new random quote. History is per break (up to 30), cleared when a break starts.
  The automatic once-a-minute change still happens and adds to the same history. Tap zones were chosen over
  swipes because swipes are unreliable on the resistive panel.
- The built-in TFT fonts are ASCII only, so UTF-8 punctuation is converted when quotes load.
- **Button states** (from the canvas notes): on top-level screens (Menu, Focus, Break, Done, Settings) the fill stays
  and only the text changes: white = selected/pressed, dark green-grey (#192E25 actions, #3D5248 unselected
  options) = unselected; taps flash white (`ui::flash`). On nested screens (Speaker, Quotes, Wi-Fi), rows are grey
  #404040 when unselected and sage #7BAF97 when selected (active quotes source, saved network, speaker being
  connected), with white text either way. Their bottom buttons are sage with dark text. Keyboard keys: all sage, white text.
- Palette (`ui.h`): GOLD #E7B718 (titles, labels, Start, focus blocks, Done text), GREEN #38D875 (focus-length buttons,
  status lines), SAGE #7BAF97, NEUTRAL #404040, LIGHT #C0C0C0, BT_BLUE #2864E0 (menu "BT" marker only).
- "Good Joy!" uses FreeMonoBold24pt7b and the subline FreeMono12pt7b, standing in for the canvas's Roboto Mono.
  GFX free fonts come in via `TFT_eSPI.h` (don't `#include` them again). After drawing with one, call
  `setTextFont()` (see `resetFont()` in `ui.cpp`), or built-in font 1 keeps drawing in the free font.
- LED: red = focus, green = break, blue = paused, white = done, off = menu.
- **Bluetooth:** nothing saved → the radio stays off until the Speaker screen opens, then scans.
  Saved → reconnect on boot. "Change" forgets the speaker and **restarts the board** into the
  picker. This is deliberate: the library can't switch from reconnecting back to scanning without
  a restart. Tapping a found device cancels the current scan so it's found again and connects sooner.
- Saved speaker lives in NVS (Preferences namespace `speaker`: `addr`, `name`, one-shot `picker`).
- **Settings screen** (button top-right of the menu) → row 1 **Speaker | Chimes** (half width each), then
  Quotes, then Wi-Fi. A small blue "BT" next to the Settings button on the menu means a speaker is connected.
- **Chimes screen** (2026-12-07): "<" / ">" buttons (48×80, sage) either side of a card showing the chime's name
  (file name without .wav, with - and _ as spaces), its length, "N of M", and a green "current chime" line.
  **Back | Yes** at the bottom; Yes has white text when the shown chime is the current one. The list is
  **"Built-in bell" first**, then the *playable* WAVs in `/chimes`, sorted by name. Landing on an entry with
  </> plays it; tapping the card plays it again. **Yes** saves it (NVS `chime` = file name, "" = built-in bell)
  as the **one chime for both the end of focus and the end of a break**, and the status line shows "Chime: <name>".
  With no card, or no playable WAVs: "No chimes found. Load 44kHz, 16-bit, mono .wav files into the microSD
  card's chimes folder." and only Back. If the chosen file is missing at a timer's end, the built-in bell plays.
- **WAV playback** (`sound.cpp`): a reader task (core 1, priority 3, 4KB stack) streams the file's samples, mixed to
  mono, into an 8KB FreeRTOS stream buffer. Whichever output is active **pulls** from it, with volume applied in
  `pull()`. Bluetooth (via `bt::setPcmSource`, called in the A2DP callback) takes 44.1 kHz. The onboard DAC task
  takes 22.05 kHz, so 44.1k files are averaged in pairs and 22.05k files are repeated for Bluetooth. The target
  (Bluetooth if connected, else DAC) is fixed when playback starts. A synth chime stops any WAV. Playback never
  blocks the UI. Verified: files stream completely in real time (gong 5.9 s, mozart 3.2 s); free heap ~139KB after
  (no Bluetooth). The buffer and reader task are created on first use and kept.
- **Wi-Fi is configured on the device**, not in a `secrets.h` file, so the timer can travel. The password
  is stored in NVS as plain text (readable by anyone with the board and a USB cable). Wi-Fi is only
  switched on for a scan, a join test or a download, then off again.
- **Quotes screen** status reads "Using local|online file '<name>' with N quotes". The online name is the
  last part of the URL. Buttons: Update local file (from the computer over USB), Update from URL, Edit URL.
  The active source is highlighted green.
- **USB transfers need per-chunk ACKs:** without them bytes were lost, because flash writes briefly stall
  the board's UART (the 128-byte hardware FIFO overflows). Serial RX buffer is set to 4096.
- **Quotes from a URL:** downloaded into a separate file, so the USB-uploaded local file is never overwritten.
  The download is rejected if it's HTML (e.g. an error page), over 128KB, or has no quotes. HTTPS doesn't
  check certificates (`setInsecure`): it's public text, and bundling CA certificates is a lot of setup.
  `pio run -t uploadfs` wipes the whole filesystem, including the online copy.
- **HTTPS downloads can't run alongside Bluetooth** (diagnosed 2026-11-25). With Bluetooth connected, about
  95KB is free; Wi-Fi takes ~54KB, leaving ~41KB with a largest block of ~27KB, and the mbedTLS handshake
  fails (`-32512 SSL - Memory allocation failed`, which HTTPClient reports as "connection refused").
  Turning Wi-Fi off beside Bluetooth also leaks ~17KB per attempt (`wifi:timeout when WiFi un-init`).
  **Fix: download mode.** Update from URL sets NVS flag `dl`=1 and restarts. On the next boot the download
  runs *before* Bluetooth starts (~199KB free, ~110KB largest block), then Bluetooth starts and the Quotes
  screen shows the result. The flag is cleared before downloading, so a crash can't loop. With no
  speaker saved, Bluetooth is off, so it downloads directly with no restart.
- **Wi-Fi setup mode**, same idea: opening Settings > Wi-Fi while Bluetooth is on sets NVS flag `wm`=1 and
  restarts. That boot shows the Wi-Fi screen with Bluetooth held off (~199KB free). Scan and join there don't
  leak (verified: 182.8KB before and after a re-join). **Back restarts again**, with one-shot NVS `boot`=`settings`,
  so it lands on Settings, rather than starting Bluetooth in place. The Wi-Fi driver keeps ~20KB even when off,
  and an in-place start left Bluetooth with ~75KB instead of ~95KB. After the restart, free memory matches a clean boot.
- After a download-mode boot, Bluetooth *is* started in place (to show the result without a third restart), so
  free memory is ~13KB lower until the next reboot. Fine so far; switch to restart-after-download if memory gets tight.
- Diagnosing network failures: the log shows DNS result, free heap and largest block before the GET, and the
  TLS library's own error on failure. Developer command `@@CMD:update-url` runs Update from URL over serial.
- **Volume** (Settings > Speaker, **always shown**, 2026-12-05): "VOLUME" label with a % readout at y 146, then
  sage "-" / "+" buttons either side of a slider track (sage fill, white knob) at y 164–196, just above
  Back / Test / Change (y 200). It can be tapped or dragged. The device list (max 3 rows of 28px) or a hint sits
  between the status line and the volume control. **Test** is always there; Change only when a speaker is saved.
  11 levels, 0 (muted) to 10, default 6. Saved in NVS (`vol`), on each +/- tap or when a drag is released (not
  during the drag). Each change plays a test ding. It's software gain on the synthesised samples, applied to
  **both** outputs: `gain = 0.9 × (level/10)²` (squared so steps sound even; max 0.9 never clips).
  A Bluetooth speaker's own volume buttons still apply on top.
- **microSD** (2026-12-05): the slot is wired to VSPI's pins, which the touch controller used to own. Touch is
  now **bit-banged** (`src/touch.cpp`, a straight port of XPT2046_Touchscreen v1.4's `update()`: same commands,
  Z threshold 400, best-two-of-three averaging, rotation 1), so raw coordinates and the `TOUCH_*` calibration are
  unchanged (confirmed on the device 2026-12-05). The library dependency was removed. `src/sdcard.cpp` mounts the card at boot
  (`SD.begin` on VSPI at 10 MHz) and scans **`/chimes`**: it walks each WAV's RIFF chunks (skipping LIST/metadata)
  and marks it playable if it's PCM 16-bit, mono or stereo, 44.1 or 22.05 kHz. It skips macOS `._` files.
  `@@CMD:sd` remounts and re-lists. Card format: **FAT32** (exFAT isn't supported).
  Recommended chime files: WAV, 16-bit PCM, mono, 44,100 Hz, 1–5 s, peaks normalized to -1 dB, silence trimmed,
  short fade-out. The user's card has 5 (gong, mozart, two triangles, wind chimes; 3.2–6.3 s), all playable.
  **Memory:** mounting the card costs ~28KB (free heap 189KB → 161KB at boot without Bluetooth). With Bluetooth
  on, that leaves noticeably less than the ~95KB measured before; if memory gets tight, unmount between uses.
- **Onboard speaker** (2026-12-05; the user has a speaker on the SPEAK connector): the same bell chimes as Bluetooth,
  played through the built-in 8-bit DAC on GPIO 26 by I2S0 with DMA (`sound.cpp`), at 22.05kHz. A background task
  (core 1, priority 2) streams continuously: mid-scale silence (no pop at the start of a chime) or tones, so chimes
  never block the UI. Only DAC channel 2 is enabled (`i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN)`). **Never call
  `i2s_set_pin(NULL)`**: it enables both channels, and channel 1 is GPIO 25, the touch controller's clock.
  It costs ~10KB of RAM. It replaced Arduino `tone()`, which had no volume and logged `LEDC is not initialized`.
  Chimes go to Bluetooth if a speaker is connected, otherwise to the onboard speaker.
  The 8-bit DAC makes the lowest levels coarse (level 1 is ~1 DAC step); retune the curve if level 1–2 sound wrong.
- Chime audio, for later: the A2DP stream is 16-bit PCM, 44.1kHz stereo. WAV (PCM) files from
  LittleFS are simple to play; MP3/AAC would need a decoder library (more RAM and CPU).

## Working notes

- Use the full venv path for tools: `~/.platformio/penv/bin/pio`, `~/.platformio/penv/bin/esptool.py`.
- Verify through the serial log after each flash. Claude can't see the screen, so visual
  checks need the user.
## Design canvas (Claude Design)

- All screens are mocked at actual size (320×240) on a Claude Design canvas:
  https://claude.ai/artifact/AKKaL4FsWpZXxbuARvJ7t3 (private to the user unless they share it).
- Artboards: Menu, Focus session, Break session, Session done, Settings, Speaker, Quotes, Wi-Fi, Keyboard,
  plus a yellow note listing the hardware limits.
- Round trip: the user iterates on the canvas, then brings the link back. Read `project/canvas.json` and each
  changed `project/*.dc.html` with the Artifact tool's read action, then implement in `src/ui.cpp` / `src/main.cpp`.
- Mapping from canvas to TFT: 13px text ≈ font 2 (16px), 22px ≈ font 4 (26px), 11px ≈ font 1 (8px),
  49px/22px Roboto Mono → FreeMonoBold24pt / FreeMono12pt. Colours: see the palette
  above (RGB565 values in `ui.cpp`). Any new font size or icon in a design means converting it for TFT_eSPI
  (a GFX free font, smooth font or bitmap).
- Design v2 implemented 2026-11-26 from canvas version 1795715742-3da4.

## Next steps (planned)

- Settings > Speaker: maybe a choice of chimes (WAV files). (The volume control was added to the canvas's
  Speaker artboard on 2026-11-26, matching the firmware layout; it has a "level" tweak to preview levels.)
- Chimes: maybe separate "focus done" / "break done" chimes later (today one chime serves both). Maybe quotes on the card too.
- Visual refinements: icons, nicer (smooth) fonts, more UI elements
- Maybe move quotes to JSON/YAML
- Proper touch calibration (matters more now that the keyboard has small keys)
