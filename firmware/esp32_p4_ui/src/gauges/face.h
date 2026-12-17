#pragma once

#include <elc_fonts.h>
#include <elc_gauges.h>

#include "widgets.h"

namespace gauge {

/**
 * One gauge face. paint() draws the static dial once (into an off-screen canvas, origin at the
 * square's corner); build() creates the live parts on top; update() runs every frame.
 */
class Face {
 public:
  virtual ~Face();
  virtual void paint(Canvas888 &c, const Geo &g) = 0;
  virtual void build(lv_obj_t *root, const Geo &g) = 0;
  virtual void update(const GaugeData &d, float dt) = 0;
  /** The light the painted dial is seen in; nullptr = daylight. */
  virtual const struct Glow *glow() const { return nullptr; }
  /** Shows NO DATA while the sensor link is stale. */
  virtual bool uses_sensors() const { return true; }

 protected:
  template <class T>
  T *add(lv_obj_t *root) {
    T *t = new T();
    t->attach(root);
    if (n_ < kMax) {
      shapes_[n_++] = t;
    }
    return t;
  }

 private:
  static constexpr int kMax = 32;
  Shape *shapes_[kMax] = {};
  int n_ = 0;
};

/** variant: bit 0 the right display's fuel + lamps layout, kGaugeNight lit by green bulbs under the rim. */
Face *make_classic(GaugeFace f, uint8_t variant);
Face *make_modern(GaugeFace f);
Face *make_fallout(GaugeFace f);
Face *make_hellfire(GaugeFace f);
Face *make_eighties(GaugeFace f);
/** red: rigged for red, everything in shades of red for night driving. */
Face *make_hunter(GaugeFace f, bool red);
/** night: lit by warm bulbs under the rim. */
Face *make_seventies(GaugeFace f, bool night);
Face *make_bttf(GaugeFace f);
Face *make_kitt(GaugeFace f);
Face *make_ironman(GaugeFace f);

// ---------------------------------------------------------------- small formatting helpers

/** "1:05" from seconds. */
void fmt_mmss(char *out, size_t n, float s);
/** Media title / artist with fallbacks when nothing is playing. */
const char *media_title(const GaugeData &d);
/** The radio's signal for the media face's progress bar, 0..1 (0 when not the radio or not known). */
inline float radio_signal(const GaugeData &d) { return d.media_connected && d.media_radio && d.media_signal > 0 ? d.media_signal : 0.0f; }
const char *media_artist(const GaugeData &d);
/** 12-hour clock pieces. */
int hour12(int h24);
/** "N", "NE" ... "NW" for a heading in degrees. */
const char *cardinal(float deg);
/** The date text ("Mon, Sep 28") in capitals without the comma. */
void date_caps(char *out, size_t n, const GaugeData &d);

}  // namespace gauge
