# Radio card firmware, rev B (PIC18F26Q83)

For the RadioCard2 board (`RadioCard2/`): PIC18F26Q83 in a DIP-28 socket, MCP2562 CAN transceiver, 16 MHz crystal,
and the Si4737 breakout on J6 / J7.

It behaves like `tools/radio_sim.py`, the simulated radio the console and center were built against.

## What it does

- **Plays FM, AM and the NOAA weather band** through the audio card when the console picks the radio as the source:
  - The tuner runs only while the audio card's heartbeat is heard, because its reference clock and its I2S clocks
    come from the audio card on the rail.
  - Once the audio card's STATUS names this card as the source, it asks for the rail (NET RAIL). On the grant, it
    turns the RET buffer on (RA4 low).
  - If the grant is withdrawn, or the audio card's heartbeat stops for 3 s, the buffer goes off at once. It asks again
    2 s later.
  - The tuner stays muted until the rail is granted. It is also muted while the audio card is muted, and when MEDIA
    pause arrives.
- **Seek and tuning:**
  - Seek up and down with the next and prev keys. These arrive as AUDIO_CMD MEDIA from the audio card. If no audio
    card has announced itself, the card acts on the INPUT keys directly.
  - The tune up and tune down steps wrap around the band.
  - The preset next, preset prev, recall 1–12 and store actions work.
- **The menu page** on the console (UI channel):

  | Group | Items |
  |---|---|
  | Main | Radio on, Band (FM/AM/Weather), Frequency (Channel in Weather), Seek up, Seek down, Station (RDS name), Radio text, Stereo, Signal |
  | Presets | Preset (recall), Store as preset |
  | Settings | Region (US/Europe) |
  | Advanced | Seek signal min, Seek SNR min, Preset memory (12 frequencies) |

  - Frequencies are snapped to the region's grid:
    - US: FM 87.9–107.9 MHz in 0.2 steps, AM 520–1710 kHz in 10 kHz steps.
    - Europe: FM 87.5–108.0 MHz in 0.1 steps, AM 522–1710 kHz in 9 kHz steps.
  - A frequency off the grid gets result 1.
- **Weather band** (Band → Weather): NOAA channels WX1–WX7 (162.550, 162.400, 162.475, 162.425, 162.450, 162.500,
  162.525 MHz), mono, no RDS:
  - Choosing Weather, or the tuner starting in it (ignition on, the audio card back), tunes all 7 channels and keeps
    the strongest. NOW PLAYING says "Finding weather" meanwhile, and the tuner stays muted.
  - The chip has no seek in this band, so Seek up / down tunes channel by channel to the next one whose signal passes
    the seek limits, wrapping round; with none, it stays where it was. Tune up / down steps one channel, round the 7.
  - The Channel item (1–7) picks one. A weather channel can be stored as a preset; recalling it plays that channel
    as stored, without the search for the strongest.
  - NOW PLAYING's first line is "WX2 162.400". Not done: the 1050 Hz alert tone (an alert on the cluster).
- **RDS:** the station name (PS) and radio text, shown on the page and sent as NOW PLAYING. NOW PLAYING also carries
  the stereo, RDS, muted and seeking flags, the preset number and 0–5 signal bars. It goes out whenever its text
  changes, and every 2 s while the radio is the source.
- **Remembers** the station per band (the weather channel too), the presets, the region and the seek limits in EEPROM. It saves 3 s after a
  change, and at once at ignition off (SYSTEM POWER) and before a RESTART.
- **Ignition off:** mutes and stops the tuner while the audio card's clocks are still running. Ignition on starts it
  again.
- Sends the heartbeat 0x700 + node, ANNOUNCE (product 0x0009, "Radio card"), and answers QUERY, IDENTIFY (both LEDs
  flash) and RESTART.
- **LEDs:**
  - TUNED (D1): off when the tuner is off, blinking while it starts or seeks, on when tuned.
  - STEREO/RDS (D3): on for a stereo pilot or an RDS station name.

**Not included, by choice:** the J4 serial readout, SENSOR values (signal as a gauge), LOG lines and the
CAN-over-USB link.

## Files

| File | Contents |
|---|---|
| `src/radio.c` | the card's behaviour: settings, menu page, rail, MEDIA, NOW PLAYING, LEDs (host-tested) |
| `src/si47xx.c` | the Si4737 driver: power up, properties, tune, seek, RSQ, RDS FIFO (host-tested against a fake chip) |
| `src/rds.c` | RDS decoding: PS name (0A/0B), radio text (2A/2B) (host-tested) |
| `src/main.c` | the wiring |
| `src/hw_pic.c` | the card's own pins: bit-banged I2C to the tuner, RST, INT, RET, LEDs, settings in EEPROM |
| `../pic_common/` | shared with the GPS card: channel protocol, clock, timer, slot ID, EEPROM, CAN |

## Build

You need **MPLAB XC8** (free licence) and **MPLAB X**, which provides IPE and the PIC18F-Q DFP, both from
microchip.com.

```bash
make
```

That produces `build/radio_card.hex`. The host tests need no XC8:

```bash
make test
```

They cover the tuner driver's I2C bytes, RDS decoding, and the whole card on a fake bus with a fake tuner. Every
frame the card sends is decoded with `firmware/elc_can`, the library the dash runs.

## Flash

Once per card, with a PICkit 4, PICkit 5 or MPLAB Snap on J3 (6-pin ICSP, pin 1 = MCLR, the arrow). This puts in the
CAN bootloader and the app together; after that, updates go over CAN.

1. Put the card in a main board slot, or power it from 3.3 V. **Do not let the programmer power it.**
2. Connect the programmer to J3.
3. From this folder (add `TOOL=PK5` for a PICkit 5):
   ```bash
   make flash
   ```
   Or MPLAB IPE: Device `PIC18F26Q83`, your tool, browse to `build/radio-card-full.hex`, Program.

LVP stays on, so a Snap can program it.

## Update over CAN

`make` also writes `build/radio-card.elcfw`. Send it through the console's USB port:

```bash
python3 tools/fw_update.py --usb /dev/cu.usbmodem1101 firmware/radio_card_pic/build/radio-card.elcfw
```

The app hands over to its bootloader, which takes the image a page at a time and restarts into it (about 13 s).
How it works and what is still untested: [../pic_boot/README.md](../pic_boot/README.md).

## First bench run: what to check

Nothing here has run on a chip yet, and nothing has been compiled with XC8. The open points of the GPS card's README
apply here too: config pragma names, the CAN clock and the received-length byte. They are fixed the same way, with
`make EXTRA=...`. The radio's own open points, most likely first:

1. **The audio card has to be there.** The tuner takes its reference clock (DCLK) and its sample clocks from the
   rail. With no audio card heartbeat, the tuner stays off and TUNED stays dark. That is on purpose, not a fault.
2. **The tuner does not answer** (TUNED never lights, then retries every 5 s):
   - Check JP1. 1-2 gives address 0x11, the default. For 2-3, build with `make EXTRA=-DSI_ADDR=0x63`.
   - The I2C is bit-banged on RC3 / RC4 at about 100 kHz, using the breakout's 10k pull-ups. A scope on SCLK should
     show a burst at power-up.
   - At the reset's rising edge, the bus mode is read from GPO1 (high) and GPO2 (low, its own pull-down). Nothing
     should hold RB0 high at that moment.
3. **Tuned but silent:**
   - Check the rail was granted. RA4 should be low.
   - The tuner is told to use DCLK as its reference (REFCLK 32000 × prescale 0x60). That assumes the audio card's BCK
     is 3.072 MHz (48 kHz × 64). That holds today: the audio card uses 32-bit stereo slots. If that changes, the
     prescale must change in `si47xx.c`.
   - The tuner sends 16-bit I2S samples (DIGITAL_OUTPUT_FORMAT 0) inside those 32-bit slots. That should read as the
     top 16 bits. If the audio is loud noise instead, try 24-bit output (OSIZE = 2) in `configure()`.
   - Not yet confirmed: whether the hard mute (RX_HARD_MUTE) also silences the digital output. If audio stays silent
     only while muted, that part is fine.
4. **RDS never shows:**
   - Check the GPO2 interrupt is active low. If RDS only arrives on the 40 ms poll, the code still works, just a
     little slower.
   - How the FIFO-used count is read is unconfirmed. If whole groups are missed, check `si_poll` in `si47xx.c`.
5. **Settings lost after a restart:** the EEPROM write sequence in `pic_common/pic_base.c` (NVMCON1 command 3,
   unlock 0x55/0xAA) is unconfirmed on the Q83.
   - A save writes only the bytes that changed. A full save takes about 320 ms, during which CAN receive pauses.
