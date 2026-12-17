# Console firmware (ESP32-S3, CAN node 0x13)

Firmware for the RetroSound console board ([`ConsoleBoardRS/`](../../ConsoleBoardRS/)): the SSD1322 256 × 64 OLED
and two **RetroSound knobs** (left = Volume, right = Select) on RJ9 jacks, its only controls. It is the car's radio
head unit: sources, the radio, volume, the phone (calls, pairing, the paired phones) and every accessory's settings,
with no touch screen needed. Spec: [`docs/protocols/can_bus.md`](../../docs/protocols/can_bus.md), *Phone* and
*Console*.

```bash
./flash.sh --upload-port /dev/cu.usbmodem…      # build + flash over the board's USB-C
test/host/run_tests.sh                           # UI state machine tests on the Mac (no toolchain needed)
```

| File | |
| --- | --- |
| `src/console_ui.{h,cpp}` | The state machine: CAN frames and knob input in, a screen model, the soft keys and CAN commands out. No Arduino code |
| `src/console_screens.cpp` | Draws every screen into a 16-grey frame (`oled_gfx`), with the soft keys' labels in the bottom corners |
| `src/console_input.cpp` | The knobs: a 1 kHz ADC task (below), click on release, hold at 650 ms |
| `src/console_pins.h` | Pins and input build flags |
| `src/main.cpp` | CAN (`elc_can`), the loop and the serial console |
| `src/fw_watch.{h,cpp}`, `src/fw_watch_draw.cpp` | The band at the bottom of the OLED while another module takes a firmware update. No Arduino code |
| `src/fw_portal.{h,cpp}` | Firmware updates: the Wi-Fi hotspot and upload page, the console's own update, the screens' and the audio card's files sent over CAN |
| `src/web_page.h` | The web page itself: Diagnostics, Settings, Test, Firmware |
| `src/sensor_test.{h,cpp}` | The Test tab's made-up sensor readings, as CAN frames. No Arduino code |
| `src/console_web.{h,cpp}` | What its Diagnostics and Settings show and change, as JSON. No Arduino code |

## Firmware updates

**Menu → Service → Firmware update** opens a Wi-Fi hotspot, `ElCamino-XXXX`, with a
password made up each time and shown on the OLED. On a phone or laptop, join it, open http://192.168.4.1 and upload
`.elcfw` files one at a time. The console writes its own file into its spare app slot and restarts. It sends a
screen's file over CAN to every screen of that build, which shows its progress and restarts, and the audio card's file to the audio card. The OLED shows the
progress and then each screen's result. Back on the right ring, or a hold on either knob, closes the hotspot (not while
a file is still going or a phone or laptop is joined). So does Menu or Left on the IR remote, joined or not. It also closes after 10 minutes without a request: the page asks every 2 s while it is in front on the phone, so it stays open then. With no CAN bus (the
OLED says WAITING FOR CAN), a hold on the right knob opens the same hotspot. The console
takes its own update over CAN too, from `tools/fw_update.py`. A new image is kept after 20 s; a reset before that brings
the old one back. Steps and safeguards: [the top README](../../README.md#firmware-updates-without-usb).

Whenever another module takes a firmware update over CAN, whoever sends it (`tools/fw_update.py` through this console's
USB, or another adapter on the bus), a band along the bottom of the OLED shows the module's name, the percent and a bar,
over whatever page is up; the knobs keep working. Two or more at once show "Updating N modules" and the slowest one's
progress. The console follows the receivers' own BULK INFO / WANT / END, so it needs no part in the transfer
(`src/fw_watch.{h,cpp}`, drawn by `src/fw_watch_draw.cpp`). "Updated" or "update failed" stays 4 s after the end; a
module that goes quiet for 10 s is dropped. Preview: `tools/console_preview/build/render update 0 out.pgm` (also
`update-many`, `update-done`, `update-failed`).

### Diagnostics, Settings and Test on the same page

The page opens on **Diagnostics**: active warnings (the ones the boards publish on ALERT; the console's own when the
center publishes none), every board on the bus with when its firmware was built (cards that do not say show their firmware number) and how long it has been up or silent, CAN
counters, sensor readings, GPS and clock, audio, and the console's last restart and memory. It refreshes every 2 s.

**Settings** has everything on the OLED menu's Display page, time zone included, and the audio card's equaliser. A
change goes out the same way as one made with the knobs, so the center (or the audio card) saves it and all the screens
follow. Settings the center keeps are greyed while it is not heard. Both stop while a file uploads.

**Test** sends made-up sensor readings: pick an example (overheating, low oil pressure, every gauge sweeping ...) or move
the sliders, then Start. Every screen shows them over the real sensors with a TEST DATA badge
([how](../../docs/protocols/can_bus.md#test-sensor-data)). It stops on Stop, when the page has not been in front for
30 s, when a file uploads or when the hotspot closes, and does not start while the car moves. From a computer:
`tools/can_test.py`.

| Request | What |
| --- | --- |
| `GET /diag`, `GET /settings`, `GET /test` | JSON for the sections |
| `POST /set` (`id`, `v`) | one change, by its id in `/settings` (`theme`, `zone`, `eq`, `eq0`..`eq9` ...) or `/test` with `t.` in front (`t.on`, `t.scene`, `t.speed` ...); 400 and the reason when refused |
| `GET /status`, `POST /update` | the firmware upload |

To work on the page without a console: `python3 tools/console_preview/web.py`, then http://localhost:8064 (the
firmware's own `console_web.cpp` with a simulated car).

## Controls

Each knob has a turn (in clicks), a push and an outer ring that pushes left or right and springs back. Three rules:

- **The left knob is the audio, on every screen** (the menu too): it never moves a selection.
- **The right knob moves through what is on the screen**: it tunes or skips at rest, moves the highlight in a list or
  changes a value. Its push is **OK** (at rest: the **menu**), its hold the **voice assistant**.
- **The right ring is two soft keys.** Their labels sit in the screen's bottom corners and change with what is on the
  screen: push the ring toward a label to use it. The **right one is yes / the main action / forward** (Answer, Pair,
  Done, Yes, OK, the next page), the **left one is no / back / the second action** (Decline, Reject, Undo, No, Back,
  Presets, Redial). The labels light up for a couple of seconds after any control is touched, and stay lit while something
  waits for an answer (a call, a pairing code, a warning).

Every push and the right ring have a click (on release) and a hold (`CONSOLE_HOLD_MS`, 650 ms); a soft key with no
hold of its own does its click when held. The left ring acts once per flick.

### The knobs

| | Left knob (Volume) | Right knob (Select) |
| --- | --- | --- |
| Turn | volume (the call's volume in a call) | at rest: tune one grid step (radio) / next or previous track (Bluetooth). In a list: the highlight. In an editor: the value |
| Push | mute (radio, aux in) / play-pause (Bluetooth); audio on when it is off; the microphone in a call | **OK**: at rest the menu; in a list pick the row; in an editor done; in the preset list tune to the one highlighted. A ringing call: answer; in a call: its audio to the phone / back to the car |
| Hold | the next source, round Bluetooth → Radio (when heard) → Aux in (when the audio card has it) → Off → Bluetooth | **the voice assistant** (radio or Bluetooth); in the menu: leave it |
| Ring left / right | seek down / up (radio), previous / next track (Bluetooth), on every screen | the soft keys, below |

### The soft keys (the right ring)

| Screen | Left | Right |
| --- | --- | --- |
| Drive page, radio | Presets (the preset list; hold: store in the next free slot) | the next page's name: Trip → Engine → Clock → Radio / Media (hold: next center-screen view) |
| Drive page, a phone connected for calls | Redial (play / pause is the left knob's push) | next page |
| Drive page, no phone for calls | Phone (the phone page: pair, connect) | next page |
| Drive page, audio off | Audio on | next page |
| Trip page | Reset (hold; a click says so) | next page |
| Preset list | Close (without changing the station) | Store (hold: into the slot highlighted) |
| Warning | | OK (acknowledge) |
| Menu, top page | Exit | |
| Menu, deeper | Back (hold: Exit) | Exit |
| Equalizer | Back (hold: Exit) | Presets (the preset list) |
| Editor | Undo | Done |
| Confirmation | No | Yes |
| Incoming call | Decline | Answer |
| Call waiting | Ignore | Answer (holds the active call) |
| In a call | End | Mute / Unmute |
| Call on hold | End | Swap |
| Dialing | End | |
| Pairing code | Reject | Pair |

In reverse both keys are blank and only the volume works. Bluetooth commands go to the audio card as AUDIO_CMD MEDIA /
VOLUME; a separate audio bridge (one at another node than the audio sink) gets the old phone commands (`0x215`) as
well, but the audio card, which is both, gets each command once. Radio commands go to the audio card, which forwards
them to the radio (`docs/protocols/can_channels.md`, AUDIO_CMD). With aux in playing the right knob and the left ring
do nothing. The rest lives in the menu.

**The preset list** (Presets, the right ring left, with the radio playing): the twelve presets, four by three, with their
frequencies; the one playing is outlined. Turning moves the highlight only; the push tunes to the preset highlighted
and closes the list (AUDIO_CMD MEDIA 13, recall). Close shuts it without changing the station; left alone for 4 s it
closes by itself.

**The menu** (right knob push at rest) is drawn on the OLED itself; the touch screens' menu is not mirrored here.

**The Equalizer** (Sound → Equalizer): ten bars, 31 Hz to 16 kHz, on a 0 dB line, -12 to +12 dB. The right knob moves
along the bands; its push edits the one highlighted, and turning then changes it live (each detent a UI SET, so it is
heard as it turns); push again or Done keeps it, Undo puts it back. Presets (the right ring right) opens the preset
list: Flat, Bass, Treble, Vocal, Rock, Jazz, Custom. Moving a band on a preset makes it Custom (the audio card keeps the
Custom curve while another preset plays). The values are the audio card's own items
(`docs/protocols/can_channels.md`, *The sink's page*).

| Page | What it holds |
| --- | --- |
| Source | Bluetooth, Radio (when a radio card is heard), Aux in (when the audio card has one), Off (no source: Bluetooth paused, the radio muted; chimes still sound) |
| Radio | the radio card's own page from the UI channel: on / off, band, frequency, seek, presets, region… |
| Phone | the connected phone, Pair new phone / Stop pairing, voice assistant, redial, the paired phones (Connect or Disconnect, Forget with a confirmation) |
| Sound | the audio card's page (its preset shows on the row): chime volume, fader, balance, and the **Equalizer** |
| Accessories | every accessory's page from the UI channel (the audio card, GPS, the gateway…) |
| Display | center view, theme, brightness, dim with lights, menu screen, media screen, right layout, time zone (by name, with its daylight saving rule; sent on OK), OLED contrast (the grey levels: Auto follows the cluster brightness, Bright, Night), OLED drive (the panel current, 10-100 % of the SSD1322's maximum in 5s, default 60 %: up for daylight behind a smoked cover, at the cost of panel life). All but the time zone live, undone with Undo |
| Trip | Trip A, and resetting it |
| Service | the center, the sensors, the audio bridge, the audio card and its source, the radio, the channel nodes, Firmware update, and every board's firmware version (when it was built) |

## The knobs

Each RetroSound knob has two analog lines on its RJ9 jack (33k pull-ups, ADC1;
[`ConsoleBoardRS/README.md`](../../ConsoleBoardRS/README.md#knobs-rj9)): the encoder (open → 82k → 30k → 47k →
open, detents at open and 30k, two steps per click) and the switches (open, 6.8k ring left, 22k ring right, 0 Ω
push). A task on core 0 reads all four lines every millisecond (each sample the mean of 4 `analogReadMilliVolts`
reads) and keeps a line's level once it has read the same band three times running, so the RC's settling and contact
bounce never count.

On the bench the levels read ~0.1 V under the nominal ones with ~±90 mV of noise, so the encoder's 30k detent
(1.35-1.55 V) overlaps the ring-right level (22k, 1.15-1.25 V). Each line is therefore read only against its own
levels (`console_pins.h`, all overridable with -D):

| Line | Levels (mV, measured) |
| --- | --- |
| encoder | 30k ~1450 < 1630 < 47k ~1850 < 2000 < 82k ~2200 < 2700 < open ~3150 |
| switches | push 0 < 280 < ring left ~480 < 940 < ring right ~1200 < 2300 < open ~3150 |

The pair swaps (a reversed phone cord) only on a level its line could never make, held 20 ms: the switch line at
1.65-2.65 V (the encoder's 47k / 82k) or the encoder line under 1.0 V (a push or ring left). At power-up a line below
open with the other open is taken as the encoder parked on its 30k detent. A step missed in a quick turn counts the
way the knob was already going.

`knobs` on the serial console shows each line's voltage, band and role; `knobs log on` prints every level change
(raw and debounced, with mV and how long the last level held) and each step and click decoded, which is how the
levels above were measured. Set `CONSOLE_SEL_REVERSE` / `CONSOLE_VOL_REVERSE` if a knob turns the wrong way.

## The IR remote

An optional 38 kHz IR receiver on J6 (a TSOP38438 or TSOP4838: OUT to GPIO 39 (`CONSOLE_IR_PIN`, -1 = none), GND,
VS on **3.3 V**) takes two NEC remotes (`src/ir_remote.cpp`): the classic Apple remote, white or aluminum (Apple's
0x87EE, any pairing ID), and the old Sirius radio remote (address 0x01). Their buttons do what the knobs do:

| Button (Apple / Sirius) | Click | Hold |
| --- | --- | --- |
| Up / Down (▲ / ▼) | the right knob's turn: up the list in the menu and the preset list; at rest and in an editor Up is clockwise (tune up, next track, more). Held: repeats | |
| Select | the right knob's push (OK) | the right knob's hold (voice assistant; in the menu, leave it) |
| Left / Right (CATEGORY ◄ / ►) | the left / right soft key | the soft key's hold |
| Menu / MENU | at rest the menu; in it the left soft key (Back, Undo, No, Exit, Close) | leave the menu |
| Sirius + / − | the left knob's turn (volume). Held: repeats | |
| Sirius SEL | in the menu, an editor, the preset list or a call: the right knob's push (OK); otherwise the left knob's push (play / pause, mute) | in the menu: leave it; otherwise the next source |
| Play (aluminum) / Sirius MUTE | the left knob's push (play / pause, mute) | |
| Sirius BAND | the left knob's hold (the next source) | |
| Sirius power | the audio off (as the Source page's Off); off already: the source it had back | |
| Sirius DISPLAY | the next drive page (Media, Trip, Engine, Clock) | the next center-screen view |
| Sirius 1-9 | recall that radio preset, on any screen (an empty slot, or the radio not playing, only says so) | |

The Sirius remote's MEMO, PREV and 0 do nothing yet. A remote never says a button is up: it is
let go 200 ms after its last repeat, so clicks land then. The DevKitC's RGB LED (`CONSOLE_IR_LED_PIN`, 48; free on the
console board) flashes blue for any IR and green for a known remote's button. On the serial console `ir` shows the
last code heard and the button down, `ir log on` prints every burst's marks and spaces (us) and what it decoded to,
and `remote KEY [hold]` presses a button without a remote.

### Doom (with the opt-in center firmware)

A 3 s hold on the speedometer starts it, not the console
([`../esp32_p4_display/README.md`](../esp32_p4_display/README.md#doom-on-the-center-screen-opt-in)). While the
center's status says a game has its screen (`0x213` bit5), the console does nothing with its knobs and remote and
sends them to the center in `0x4C0` every 50 ms instead (`src/console_game.cpp`, host-tested). Holding the right
knob ends the game.

## Build flags

| Flag | Default | |
| --- | --- | --- |
| `CONSOLE_SEL_REVERSE` / `CONSOLE_VOL_REVERSE` | 0 | 1 = the knob counts the wrong way |
| `CONSOLE_KNOB_STABLE_SAMPLES` | 3 | 1 ms samples a knob line must hold its band to count |
| `CONSOLE_HOLD_MS` | 650 | a push or the right ring held this long is its hold action |
| `ELC_CAN_TX_PIN` / `ELC_CAN_RX_PIN` | 5 / 6 | TWAI to the MCP2562 (`-1` = CAN off) |

## Serial console (USB, 115200)

For the bench, without knobs wired: `help`, `state` (CAN, phone, the audio card's source and what plays, cluster),
`chan` (the channel node's announced nodes and accessory pages), `keys` (what the two soft keys say now),
`key left|right [hold]` (the right ring), `left +N|-N|click|hold|ringl|ringr`, `right +N|-N|click|hold`, `knobs` (the
knob lines), `demo on` (a pretend center, sensors and phone), `fw` (app slots, an update in progress, the last upload),
`fw start|stop` (the update hotspot, as the menu does), `fw good` (keep a new image now). Every
command the console sends is logged as `tx 0x215 phone ANSWER arg 0 slot 0 list 3`.

The console follows the first audio bridge it hears: a node whose heartbeat says audio bridge (node type 1). Its
node follows its card slot (`0x14` for the audio card in slot 1). Until a bridge is heard, phone commands are not
sent at all, and frames in another card's message range are ignored.
