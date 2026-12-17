#pragma once

/**
 * Gauge faces for all three displays (speedometer, center, right), drawn with LVGL.
 *
 * Every face is vector: the static dial (scale, numerals, chrome, brushed metal) is painted once in
 * software when the face is shown and kept as an image; needles, arcs, lamps and readouts are live
 * LVGL objects that repaint only what moved. Faces are designed on an 800-unit square and scale to
 * the panel.
 *
 * Loop contract: fill a GaugeData from the sensor link (and clock/media where relevant), then call
 * gauges_update() every frame before p4_screen_frame().
 */

#include <lvgl.h>
#include <stdint.h>

/** Same numbering as the cluster bus theme register. The names on the screens are in ui_theme.h (Classic is "60s",
 *  Eighties is "80s", Seventies is "70s", BackToFuture is "BTTF", IronMan is "Iron Man"). */
enum class GaugeTheme : uint8_t { Classic = 0, Fallout = 1, Modern = 2, Hellfire = 3, Eighties = 4, Hunter = 5, Seventies = 6, BackToFuture = 7, Kitt = 8, IronMan = 9 };
/** How many there are. A number from the bus that is not below this is shown as Classic. */
constexpr uint8_t kGaugeThemes = 10;

enum class GaugeFace : uint8_t {
  Speedo,  // left display
  Tach,    // center views
  Clock,
  Media,
  Econ,
  Right,   // right display: fuel / oil / temp / charge (Classic has two layouts, see variant)
};

struct GaugeData {
  /** A sensor frame arrived recently. When false, sensor faces rest at zero and show NO DATA. */
  bool fresh = false;
  float mph = 0;
  float rpm = 0;
  float fuel_pct = 0;     // 0..100
  float coolant_f = 100;  // °F
  float oil_psi = 0;
  float amp = 0;          // -100..100 (charge meter)
  /** 1 charging, 0 not charging (warning), -1 key off / unknown. */
  int8_t charging = -1;
  bool odo_valid = false;
  float odo_mi = 0;
  float trip_mi = 0;
  /** Where the car points, from the GPS card (heading_can.h): 0 = north, clockwise. Invalid until it has moved. There
   *  is no gear here on purpose: nothing in the car measures it, and no face may show a guess. */
  bool heading_valid = false;
  float heading_deg = 0;
  bool econ_valid = false;
  float mpg_avg = 0, mpg_inst = 0;
  float dte_mi = 0;
  float tank_gal = 20;    // gallons; the sensor card's Tank capacity when it has sent one (gauge_fill_sensors)

  /** Wall time from GPS; when false the clock shows time since boot. */
  bool time_valid = false;
  int hour = 0, minute = 0;
  float second = 0;
  const char *date_text = nullptr;   // e.g. "Mon, Sep 28"
  int year = 0;                      // 0 = not known
  const char *place_text = nullptr;  // line under the clock: the time source ("Boot clock") or empty

  bool media_connected = false;
  const char *media_title = nullptr;
  const char *media_artist = nullptr;
  float media_elapsed = 0, media_duration = 0;
  /** The radio is the source: the title is the frequency and station, the artist line the radio text,
   *  media_detail (in the track time's place) the preset, stereo, muted, and the progress bar the signal
   *  (media_signal 0..1, < 0 = not known), as the console's five bars. */
  bool media_radio = false;
  const char *media_detail = nullptr;
  float media_signal = -1;
  /** Loudness now in three bands (low, voice, high), 0..10, from the audio card; zeros while it is quiet or not heard. */
  uint8_t media_level[3] = {0, 0, 0};
  /** The car's volume, 0..15; -1 = not known. */
  int media_volume = -1;
  /** Album art, RGB565 with rows of art_stride pixels; nullptr when there is none. art_id changes with
   *  every new image (the face copies and scales it once). */
  const uint16_t *art_px = nullptr;
  int art_w = 0, art_h = 0, art_stride = 0;
  uint32_t art_id = 0;

  /** Short text for the speedometer's odometer slot (sensor-pack messages); nullptr = odometer. */
  const char *banner = nullptr;
};

/**
 * Create the gauge layer under `parent` (a full-screen container). The round glass is the square of
 * `size` px at (x, y) — for a 1024×600 panel, the centred 600×600 square.
 */
void gauges_begin(lv_obj_t *parent, int x, int y, int size);

/** Switch face / theme. The dial is painted (once, then cached) when a face is first shown. variant:
 *  right display Classic layout (0 = four gauges, 1 = fuel with warning lamps); any Hunter face: 1 = rigged for red; any
 *  Classic or Seventies face: + kGaugeNight = lit from the rim, for when the dash lights are on. */
constexpr uint8_t kGaugeNight = 2;
/** Night backlight for those two, % of the other themes' (elc_backlight_set_night_pct): old bulbs were dim. */
constexpr uint8_t kBulbNightPct = 60;
void gauges_show(GaugeTheme theme, GaugeFace face, uint8_t variant = 0);

/** The themes lit by bulbs under the rim when the dash lights are on (kGaugeNight). Their backlight also goes lower then. */
inline bool gauges_bulb_lit(GaugeTheme t) { return t == GaugeTheme::Classic || t == GaugeTheme::Seventies; }

/** Feed the latest values; animates needles toward them. Call every frame. */
void gauges_update(const GaugeData &d, uint32_t now_ms);

/** Hide the whole gauge layer (e.g. behind a full-screen page) without losing the face. */
void gauges_set_hidden(bool hidden);

GaugeTheme gauges_theme();
GaugeFace gauges_face();
/** The face showing is Hunter rigged for red: the menu and the call card follow. */
bool gauges_red();
/** The face showing is lit by the bulbs under its rim (60s, 70s with the dash lights on): the same. */
bool gauges_night();

/** Milliseconds the last dial paint took (shown by the `perf` console commands). */
uint32_t gauges_last_paint_ms();
