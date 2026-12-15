# Doom preview

Runs [`firmware/esp32_p4_doom`](../../firmware/esp32_p4_doom/)'s engine build (doomgeneric, 8-bit, 320×200) and its
scaler (`src/doom_scale.c`) on the host, headless, on a virtual clock: scripted key presses go in, the round panel's
framebuffer comes out as PPM files with the glass's circle drawn. Use it to check the picture and the scaling on a
panel size without flashing a board.

## Build

Needs a C compiler, Python 3 and Pillow. doomgeneric comes from a PlatformIO build of the Doom firmware, which fetches
it into `.pio/doomgeneric`, so build that once first (or set `DOOMGENERIC_DIR` to a checkout's `doomgeneric/` folder):

```bash
cd firmware/esp32_p4_doom && pio run -e doom-waveshare3c4 && cd -
tools/doom_preview/build.sh
```

It writes the objects and `build/doom_preview` (ignored by git), recompiling only changed sources.

## Usage

```bash
python3 tools/doom_preview/preview.py freedoom1.wad doom.png                        # 800×800, fit
python3 tools/doom_preview/preview.py freedoom1.wad doom.png --panel 720 --mode fill
```

`preview.py` plays a fixed script (Esc, Enter ×3 to start E1M1 on the default skill, walk, turn, fire) and tiles six
shots. The title page times out into the attract demo at about 4.9 s: a key pressed on that tic is lost to the demo,
so the script's menu keys land well before it.

For other scripts, run the binary itself:

```
build/doom_preview IWAD PANEL_W PANEL_H fit|fill OUTDIR "MS:KEY:DOWN ..." "MS MS ..."
```

`KEY` is `up down left right fire use enter esc tab strafel strafer run` or one character; `DOWN` is 1, 0, or 2 for a tap. Each
shot `MS` writes `OUTDIR/shot_<ms>.ppm` at the first frame drawn at or after that time; the run ends after the last.
With `DOOM_WAV=file.wav` in the environment it also writes the sound effects (16 kHz mono, `src/doom_sound.c`).

| File | |
| --- | --- |
| `build.sh` | Compiles doomgeneric (without its platform back ends), `doom_scale.c` and `host.c` |
| `host.c` | The headless `DG_*` back end: virtual clock, scripted keys, PPM shots |
| `preview.py` | The default script and the contact sheet |
