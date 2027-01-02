# EspOS

A reusable base for ESP32, ESP32-S3 and ESP32-P4: a Unix-like shell over USB and on the screen, WiFi, a web page, a graphical interface, Bluetooth LE keyboards, mice and gamepads, and apps run from the flash or the SD card. Version 0.21.0.

*Français : [README.fr.md](README.fr.md). The interface is in English; see [Languages](#languages).*

![The interface in the emulator](docs/ecran.png)

**What has been tested.** The shell, files, SD card, web page, apps, interface and keyboard layout are tested in Espressif's ESP32 emulator (`tests/test_qemu.py`). The emulator has no radio: WiFi is replaced by a simulated network, and the M5Stack firmware stops there when WiFi starts. Its screen, buttons and faces don't exist in it either. On real hardware, an M5Stack Core (4 MB) and an Open Nextion ONX2432G028 have been tried, with WiFi, the web page, the SD card, apps and the face keyboard. Bluetooth has been seen to receive on the ONX, but pairing with a real device has not been tried. The LilyGO T-HMI has been started, with its screen and its battery. The ONX3248G035, the 16 MB M5Stack and the generic ESP32-S3 are only compiled. So are the two ESP32-P4 boards (Guition JC1060P470C and JC4880P443C), which no emulator covers: only the interface at their sizes has been seen, on the ESP32 one.

## Install from the browser

On a computer with Chrome or Edge: <https://lstux.github.io/EspOS/>. The page installs the stable version or a test version, keeps the settings on an update, and has a serial terminal to type commands.

GitHub works in two steps, both in the Actions tab:

- **Validation**, on every push to `main` or to a pull request: runs all the tests, and builds one board per chip (`"quick"` in `site/devices.json`). If everything passes, the firmware joins the flash page as a test version, under the name of the pull request or of `main`. To try another board, run it by hand ("Run workflow") on the branch, with the names of the boards, for example `t_hmi onx3248g035`, or `all`.
- **Publication**, run by hand on `main`: builds all the boards, runs the tests, and creates a [release](https://github.com/lstux/EspOS/releases), which becomes the stable version of the flash page.

## Install on an M5Stack Core with esptool

You need Python and `pip install esptool`. Replace `PORT` with the serial port (`COM5`, `/dev/ttyUSB0`, `/dev/cu.usbserial-…`). Old versions of esptool write the commands with underscores (`flash_id`, `write_flash`).

1. Read the size of the flash:

       esptool --port PORT flash-id

   "Detected flash size: 16MB": take `espos-m5stack_core.bin`. 4MB: take `espos-m5stack_core_4mb.bin`.

2. Optional: back up the current firmware, which will be replaced (several minutes):

       esptool --port PORT read-flash 0 ALL backup.bin

3. Install EspOS. This also erases the settings of a previous version:

       esptool --port PORT --baud 460800 write-flash 0 espos-m5stack_core.bin

4. Unzip `sd.zip` at the root of a FAT32 SD card, then insert it with the board off.

5. Open a serial terminal at 115200 baud (PuTTY, `screen PORT 115200`, `python -m serial.tools.miniterm PORT 115200`) and press the reset button. At the first start, the `/data` partition is formatted, then the web password is shown.

## Check on the board

| Command | Expected result |
|---|---|
| `info` | model, flash, free RAM. **Send me this text**, especially the "App code" line |
| `ls /sd/bin` | `hello.elf`, `hello.bin`, `keys.elf` and `snake.elf` |
| `snake` | the game on the screen, moving without traces or flicker; long press on the middle button to quit |
| `mkdir -p /sd/t/a`, `cp /sd/bin/hello.elf /sd/t/a`, `rm -r /sd/t` | no error |
| `wifi scan` | the 2.4 GHz networks around |
| `wifi connect "Network name" "password"`, then `wifi status` | an IP address |
| `reboot`, then `wifi status` after a few seconds | reconnected by itself |
| `http://IP_ADDRESS/` in a browser | asks for the `admin` account and the password (`passwd` shows it again) |
| `hello one two` | "Hello from…", then back to the shell |
| `app run /sd/bin/hello.bin` | copies the image, restarts on the app; a reset brings back EspOS |
| the screen | the home menu appears, with normal colours (black background, green selection) |
| the 3 buttons | left and right move the selection, the middle one validates. Long press: back on the left, home in the middle, recent apps on the right |
| `keys`, with a face plugged in | "Face keyboard" for the keyboard and the calculator, "Face gamepad" for the gamepad |

With no saved network, or after 5 failed connections, the board creates its own network `EspOS-XXXX`. Its password is the one of the web page.

The web page of the board (`http://IP_ADDRESS/`) sets the WiFi, the name, the time and the free pins, manages the files of `/data` and `/sd` (upload, download, edit a text, rename, delete, create a folder) and runs the apps of `/data/bin` and `/sd/bin`, showing their text. An app run from the page receives nothing on its standard input; it reads the keys of the board. It cannot be stopped from the page.

It is also at `http://espos.local/`, unless the name has been changed. The time comes from `pool.ntp.org` as soon as the board has Internet.

| Command | Effect |
|---|---|
| `gpio` | the usable pins; those of the display, the SD card, the faces and the flash are refused |
| `gpio 26 up`, `gpio 26 down` | output, high or low |
| `gpio 26 in`, `gpio 26 in up`, `gpio 26 in down` | input, with no pull, or pulled to 3.3 V or to ground |
| `gpio 26 pwm 7.5 50` | PWM: duty in %, then frequency in Hz (1000 by default) |
| `gpio 26 off` | releases the pin; a restart releases them all |
| `wget https://example.org/file.txt` | downloads the file into the current directory, over http or https, with the certificate checked. Ctrl+C or Esc stops. Not in the 4 MB M5Stack firmware |
| `wget -O /data/bin/game.elf URL`, `wget -O - URL` | chooses the file, or prints the content |
| `ping example.org`, `ping -c 10 192.168.1.1` | tests that a host answers (4 tries by default, `-c 0` until stopped, `-W` sets the timeout in ms). Ctrl+C or Esc stops |
| `nmap`, `nmap -p 22,80,443` | lists the hosts of the local network (ARP, so also those that ignore ping), with their MAC address; `-p` also tests TCP ports on each one (at most 16). The /24 around the board's address at most |
| `hostname lounge` | changes the name: `http://lounge.local/` |
| `ntp SERVER`, `ntp off` | changes the time server, or stops the synchronisation |
| `timezone CET-1CEST,M3.5.0,M10.5.0/3` | changes the time zone (Paris by default) |

The screen does the same: Settings, "GPIO" lists the free pins with their state, and opens one to make it an input, an output or a PWM. For PWM, the duty starts at 0 % and moves by steps of 10 %, or can be typed, like the frequency.

![The pins on the screen](docs/gpio.png)

Apps have the same functions: `components/eos_gpio/include/eos_gpio.h`.

The page is served over HTTP: the password travels unencrypted on the local network. Do not expose it to the Internet.

## The screen and the faces

The interface follows Android's: a status bar at the top (time, SD card, WiFi level, battery), a home screen with icons, and a navigation bar just above the three buttons. The symbols ◁ ○ ▢ are the long press, the grey text the short press. ▢ opens the recent apps and the quick settings (WiFi, brightness). The address and the password of the web page are in Settings, "About the board". An app marked with a round arrow is a full image: it restarts the board.

**Files and text editor.** "Files" on the home screen lists the folders of the board, opens a text file or makes a new one; `edit notes.txt` in a shell opens it on the screen too. Type with a face, a Bluetooth keyboard or a finger; with the buttons, left and right change line and OK opens the keyboard on the screen. "Back" offers to save the changes, and a touch screen also has a button for it. Going home does not lose them: "Files" shows the file first. The screen takes UTF-8 texts up to 8 KB, because each key goes through the whole text; the web page takes them up to 256 KB. The ends of lines (Windows or Unix) are kept.

![The files and the editor](docs/editeur.png)

**Calculator and minesweeper.** Both are part of the system: in "Apps", and on the home screen when there is room. They keep their state when they are left, until the board restarts.

- Calculator: `×` and `÷` come before `+` and `-`, brackets are allowed, and `50+10%` gives 55. It takes the keys of a keyboard or of the calculator face too.
- Minesweeper ("Mines"): the grid fills the screen, in three levels. The first square is never next to a mine. With a finger, a touch opens a square and a long touch puts a flag; with the flag button on, a short touch puts flags too. With the buttons, left and right move, OK opens, and OK held down puts a flag, or leaves the game from an open square. With a keyboard, `F` puts a flag and `N` starts again. OK on an open number whose flags are all there opens the squares around it.

![The calculator and the minesweeper](docs/calculette-demineur.png)

**Pictures.** On the large displays with PSRAM (the ESP32-P4 boards): the JPEG and BMP files of the SD card and of `/data`, fitted to the display, turned as the camera says. Swipe, touch a side or use the arrows for the next one, touch the middle to hide the name. Opening one from "Files" goes through those of its folder. Progressive JPEG and PNG files are not shown, nor files over 16 MB.

**Paint.** A drawing board for the touch screens, in "Apps". It needs PSRAM for the picture (two copies, one for undo), so it only appears on the boards that have it, such as the ESP32-P4 ones. Nine colours, three brush sizes, an eraser, one level of undo, and "Clear" (which can be undone). "Save" writes a 24-bit BMP, `paint-YYYYMMDD-HHMMSS.bmp` (`paint-001.bmp`... when the clock isn't set), in `/sd/paint`, or in `/data/paint` without an SD card; the web page downloads it. The picture stays when the app is left, until the board restarts.

Without a keyboard, OK on a text field opens an AZERTY keyboard on the screen. `screen 0` to `screen 100` sets the brightness.

| | Move | Validate | Back | Home | Recent apps |
|---|---|---|---|---|---|
| Buttons, in the interface | left, right | middle | left, long press | middle, long press | right, long press |
| Buttons, in an app or on the on-screen keyboard | left, right (they repeat) | middle | middle, long press | | |
| Keyboard | Fn + K, M, N, $ | Enter | Alt + delete | | |
| Gamepad | d-pad | A | B | Start | Select |

**Touch screen** (Open Nextion). The symbols ◁ ○ ▢ are the buttons, and touching the status bar opens the quick settings. Touching a text field opens the keyboard. In the terminal, dragging scrolls the text and a touch shows or hides the keyboard, whose arrows recall the previous commands. In apps, a touch is OK, a drag is an arrow and a long press is back; an app can also read the position with `eos_touch_read()`. The BOOT button goes back to the home screen, or opens the recent apps with a long press. `touch` shows the touched positions.

![The touch interface at 480x320](docs/tactile.png)

**Portrait.** On the touch screens, Settings, "Orientation" chooses landscape or portrait, and so does `screen portrait` followed by `reboot`. The board restarts to turn the screen; with an unsaved text in the editor, Settings asks to save it first. The calibration of a resistive screen holds in both. In portrait, the left side of the landscape image is at the top. Apps that use `eos_gfx_width()` and `eos_gfx_height()` follow. The M5Stack stays in landscape, because its buttons would be on the side.

![In portrait, at 240x320](docs/portrait.png)

**Battery.** The percentage is estimated from the voltage on the Open Nextion boards and the T-HMI. On USB power, the T-HMI can't measure its battery: a USB symbol replaces the level. On the M5Stack it moves in steps of 25 %, and appears only if the charging chip answers (not all series do).

**Bluetooth.** EspOS connects to Bluetooth LE keyboards, mice and gamepads (not to classic Bluetooth devices). Settings, "Bluetooth", or `bt scan` then `bt connect 1`, with the device in pairing mode. Some keyboards ask to type the code that is shown. The device then reconnects by itself; four can be saved, and three connected at the same time.

- Keyboard: AZERTY, or QWERTY with `bt layout qwerty`. The Windows key alone goes back to the home screen.
- Mouse: left click to validate, right click to go back, wheel to scroll. In an app, the click is OK.
- Gamepad: like the M5Stack gamepad (d-pad or stick, A, B, Select, Start).

On the M5Stack, Bluetooth takes memory from the apps: it is off at first (`bt on`, then `reboot`). The 4 MB flash version has no Bluetooth.

**Colours.** Settings, "Colours" offers eight colours and a dark or light background. The `theme` command does the same and accepts any colour, for example `theme light #C04020`. The choice is saved. Apps that draw keep their own colours.

![Three themes](docs/themes.png)

The interface adapts to the size of the screen, with four levels (`eos_ui_layout()` in `components/eos_ui/eos_ui.c`):

| Level | Screen | Home |
|---|---|---|
| small | short side under 200 pixels, like 160x160 | the four system icons |
| standard | like 320x240 | plus the time, the date and a row of apps, or several in portrait |
| large | from 480x320 | plus the state of the network and the memory, and more apps |
| huge | from 800x480 | large icons and texts, a home screen with pages to swipe and a wallpaper, and the settings next to their list in landscape |

![The home screen at the three sizes](docs/tailles.png)

![The home screen and the settings at 1024x600](docs/huge.png)

The fourth level is only compiled for the boards that need it (`EOS_UI_HUGE`), because of its fonts. Its wallpaper needs PSRAM.

`qemu_small`, `qemu_large`, `qemu_huge` (1024x600) and `qemu_huge_800` (800x480) are the emulator with a small, a large and two huge screens.

In the terminal, the left and right buttons scroll the text. Fn + K and Fn + M recall the previous commands.

**AZERTY keyboard.** The original keyboard sends QWERTY codes. If the key marked A types "q", type `keys layout azerty` over USB. For the other keys:

1. `keys test` shows the code of each key pressed and what it gives.
2. `keys map 0x24 é` changes the meaning of a code. It also works with special keys, for example `keys map 0x24 up`.
3. `keys map 0x24` undoes that change, `keys reset` undoes them all.

Alt + letter types the accents: a à, z â, e é, r è, t ê, u ù, i î, o ô, c ç.

**Calculator.** It cannot be told from a keyboard. `keys face calculator` turns on its special keys: AC goes back and +/- types "-". A long press on = sends Enter. `keys face auto` goes back to detection.

## LilyGO T-HMI

Its touch screen is resistive. At the first start, touch the centre of the four crosses, with the stylus. To do it again: `calibrate`, Settings, or hold OK while the board starts. `poweroff`, also in Settings, switches the board off on battery. On USB it sleeps until OK is pressed.

## Guition JC1060P470C and JC4880P443C (ESP32-P4)

Two touch screens, 7 inch (1024x600) and 4.3 inch (800x480). The ESP32-P4 has no radio: an ESP32-C6 next to it does the WiFi and the Bluetooth, with the ESP-Hosted firmware that it comes with.

**Chip revision 3.0 or later.** The ESP32-P4 changed with its revision 3.0, and a firmware for one kind does not start on the other. The flash page and the releases only have the firmware for revision 3.0 and later, `jc1060p470_rev3` and `jc4880p443_rev3`. Read the revision first:

    esptool --port PORT chip-id

For "revision v1.3", or anything below 3.0, build the firmware yourself with `jc1060p470` or `jc4880p443`, as shown under "Build". GitHub no longer checks that these two compile.

| Command | Use |
|---|---|
| `screen panel 1`, then `reboot` | JC1060P470C: the board was sold with two panels. EspOS expects the one with "V2" on the label at the back. If the image is white or full of noise, type this over USB for the other one. `screen panel 2` goes back |
| `screen flip` | turns the image and the touch upside down. `screen portrait` also works on both boards |
| `info` | the "WiFi chip" line gives the version of ESP-Hosted in the ESP32-C6, or "no answer" |

The BOOT button goes back to the home screen. Camera, microphone, Ethernet, RS485 and the battery level are not used yet.

**Sound.** The speaker goes through the ES8311 codec. The volume has a slider in the quick settings (swipe down from the top) and in the settings, next to the brightness, and is kept. In the shell:

| Command | Effect |
|---|---|
| `sound`, `sound volume 40` | shows the state, sets the volume (0 to 100) |
| `sound tone 440 1000` | a test tone, in Hz and ms |
| `sound play /sd/music.mp3` | plays an MP3, AAC (.aac, .m4a) or 16-bit PCM WAV file, or an address; a number of seconds after it starts there (MP3, .m4a). Ctrl+C or Esc stops |

MP3 is decoded by [minimp3](https://github.com/lieff/minimp3) (CC0), AAC by [FAAD2](https://github.com/knik0/faad2) (GPL-2.0 or later), the icons and covers by [stb_image](https://github.com/nothings/stb) (public domain): Code from FAAD2 is copyright (c) Nero AG, www.nero.com

**Music.** In "Apps": the MP3 and WAV files of the SD card and of `/data`, with previous, play or pause, stop, next and the volume. It goes on when the app is left, and to the next file at the end of one. Opening such a file from "Files" plays it.

**Alarm clock.** "Alarm" in "Apps" (boards with sound): a time, the days, and what to play, a station, a file of the card or beeps, louder little by little. It rings over whatever is shown, with stop and nine more minutes; a station that gives nothing is replaced by the beeps. In the shell: `alarm 7:30`, `alarm off`. The board has to stay on and to know the time.

**Weather.** An app of the store on the large displays: now, the next hours and six days for a town, Lyon until another is searched for, from [Open-Meteo](https://open-meteo.com).

**Moving the icons.** On the large displays, a long press on an icon of the home screen starts the editing: drag it to any place, hold it at a side for the next page, or drop it in the bin, which uninstalls an app of the card and hides what is part of the system ("Show all" brings it back).

**Updates over Wi-Fi.** On the 16 MB boards, "Update" in the settings, or `update` then `update install` in the shell, brings the version published for the board, checked against its SHA-256, and restarts on it. It is written beside the one that runs: should it not start, the board goes back by itself. A board flashed before this needs one more flash by USB, which keeps the settings and the SD card but empties `/data`.

**Store.** The minesweeper of the large displays is one of its apps. `store` lists the apps that can be installed over the network, `store install snake` installs or updates one, `store remove` removes it; on the large displays, "Store" in "Apps" does the same by touch. The catalog of the board is published with each release (`store/apps.json`, `tools/store.py`), over https, and every file is checked against its SHA-256. Apps run with all the rights of the system: `store url` is for tests.

**Audio.** "Audio" in "Apps" holds three tabs, the music of the card, the web radios and the podcasts, over one bar: what plays, previous, play and pause, stop, next, volume. It goes on when the app is left. Beside the list, a spectrum moves with the sound: a touch changes it to the VU meter, flying stars or the halo.

**Web radios.** In the "Radio" tab: MP3 streams, with stop and a volume slider. It goes on when the app is left. The stations are those of `radios.txt` on the SD card (or in `/data`), one `name | address | icon` a line (the icon is optional: an address or a file, JPEG, PNG or GIF); without it, a few public ones from Radio France and from the Slovak radio. MP3 and AAC streams; HLS and playlists are not followed. In the shell, `sound play http://...` does the same.

**Podcasts.** In the "Podcasts" tab: the feeds of `podcasts.txt` on the SD card (or in `/data`), one `name | address of the RSS feed` a line, with `| cover` after it if wanted (without the file, a few from Radio France; a cover not given is that of the feed, once it was opened). The icons and covers are kept, reduced, in `/sd/.cache/art`, then the 30 latest episodes, played as they download (MP3, or AAC in .m4a as Radio France publishes them). Play and pause, stop, volume. An episode left before its end is taken up where it was (MP3 and .m4a), and a button starts it over.

## Build

With ESP-IDF 5.5 active (`. $IDF_PATH/export.sh`):

    tools/build.sh os m5stack_core                       # or m5stack_core_4mb, esp32s3, onx3248g035, onx2432g028, t_hmi, jc1060p470_rev3, jc4880p443_rev3, qemu
    tools/build.sh os m5stack_core -p PORT flash monitor
    tools/build.sh elf m5stack_core apps/hello           # module, run by the shell
    tools/build.sh standalone m5stack_core apps/hello    # full image

The results are in `build/<board>/`. A new board is described in `configs/` and `components/eos_core/eos_board.c`. To publish it, also add it to `site/devices.json`.

Tests in the emulator (needs Espressif's `qemu-system-xtensa` and `mtools`): build `os` for `qemu`, `qemu_small`, `qemu_large` and `qemu_huge`, `standalone` (`apps/hello`, `apps/snake`) for `qemu`, `elf` of `apps/hello`, `apps/keys`, `apps/snake` and `tests/drawing` for `m5stack_core`, then run `python tests/test_qemu.py`.

In the ESP32-S3 emulator, `tests/test_s3.py` checks downloads and images. The builds it needs are at the top of the file.

## Languages

The screen interface and the web page are in English. A build in another language is chosen when compiling; nothing is translated while the board runs, and the builds published by GitHub are in English only.

    EOS_LANG=fr tools/build.sh os m5stack_core           # French (builds in build/<board>/os-fr)

A language is:

- `components/eos_ui/lang/xx.h`: the texts of the screen interface, as `#define TXT_… "…"`. A text that the file leaves out stays in English. `lang/en.h` lists them all, with a comment on the placeholders (`%s`, `%d`) that a translation must keep in the same order.
- `components/eos_web/lang/xx.json`: the dictionary of the web page, from the English text to its translation, with `{names}` for what varies.
- a choice in `components/eos_core/Kconfig` and a file `configs/lang_xx.defaults`.

If the emulator build for French exists (`EOS_LANG=fr tools/build.sh os qemu`), `tests/test_qemu.py` also checks it. The fonts cover the Latin alphabet with accents; another alphabet needs other fonts. The on-screen keyboard stays AZERTY.

## Write an app

See `apps/hello/hello.c`. The same source gives both forms:

- **`.elf` module**: small, loaded in RAM, gives the shell back. On the classic ESP32, the code must fit in the free executable RAM ("App code" line of `info`).
- **`.bin` image**: contains the EspOS libraries, copied to the `app` partition then started. It can also be flashed on its own. Run from EspOS, any reset brings back EspOS.

`apps/keys/keys.c` shows how to read the keys and the gamepad (`eos_input.h`). An app prints text, with `printf`, in the terminal it is run from.

![The Snake game](docs/snake.png)

**LVGL in an app.** On the boards with a large display, an app can build its screen with LVGL instead: `eos_lv.h` gives it one, drawn and touched through the system, which lends the code (the functions listed in `components/eos_app/eos_app_symbols_lv.c`, with cJSON for data). `apps/lvgl/lvgl.c` is the smallest example. An app brings its own fonts when it needs other letters.

**Drawing on the screen.** `apps/snake/snake.c` is a complete game, playable with the buttons, the keyboard and the gamepad. The functions are in `eos_gfx.h`: rectangles, lines, circles, text in three sizes and images.

    if (eos_gfx_begin() != ESP_OK) return 1;    // board without a screen
    eos_gfx_fill(0, 0, eos_gfx_width(), eos_gfx_height(), EOS_BLACK);
    eos_gfx_text(10, 10, "Hello", EOS_FONT_BIG, EOS_RGB(43, 176, 138), EOS_BLACK);
    eos_key_t key;
    eos_key_read(&key, 60000);
    eos_gfx_end();

Between `eos_gfx_begin` and `eos_gfx_end`, the app has the whole screen and all the keys. The EspOS interface comes back afterwards. Drawing goes straight to the screen, with no copy in memory: to avoid flicker, redraw only what changes. An app run from a USB shell or from the web page also takes the screen.

**Downloads and JPEG images.** `eos_http_get()` and, straight into a file, `eos_http_download()` (`eos_http.h`) download over HTTP or HTTPS, with the certificate checked, and can call the app meanwhile to draw the progress. `eos_jpeg_decode()` (`eos_image.h`) turns a baseline JPEG into pixels for `eos_gfx_bitmap()`. Downloads are left out of the 4 MB M5Stack firmware, which has no room for them. Example: `tests/download/download.c`.

A module can only reach the functions listed in `eos_app_symbols.c` (and part of the libc). If one is missing, the shell shows its name.

A module is not isolated: if it crashes, the board restarts.

## Licences

Third-party code is included, with its licences: commands from BreezyBox (MIT, `components/eos_shell/breezybox`), and `mdns`, `elf_loader`, `cmake_utilities`, `littlefs` and `lvgl` (MIT) in `third_party`, with `esp_hosted` and `esp_wifi_remote` (Apache 2.0) for the ESP32-P4. The JPEG decoder of LVGL has been changed, to reduce images. The start-up sequence of the M5Stack display comes from M5GFX (FreeBSD), those of the Guition boards from ESPHome. The fonts are Montserrat and Font Awesome (OFL), and DejaVu Sans Mono (`components/eos_display/fonts`). EspOS itself is under GPL v3 (`LICENSE`).
