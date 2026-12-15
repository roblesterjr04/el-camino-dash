#pragma once

/**
 * Instrument lighting after dark: small bulbs hidden under the rim shine in across the dial. The painted dial is relit in
 * one pass (relight()), and the parts that move take the same light through lit(), so nothing on the face is left in
 * daylight colours.
 */

#include "widgets.h"

namespace gauge {

struct Glow {
  Rgb light;         // the bulbs' colour on something white
  float rim;         // where they sit, design units from the centre
  float reach;       // how far the light carries inward (it falls to 1/e)
  float middle;      // what is left of it at the centre, 0..1
  float haze;        // how strongly the black dial itself glows next to the rim
  int bulbs;         // the rim is a little brighter at each
};

/** 60s: bulbs with green covers. */
extern const Glow kGreenGlow;
/** 70s: plain warm light bulbs. */
extern const Glow kBulbGlow;

/** The colour `c` in that light at design radius r. What is red stays red: it has to keep meaning danger. */
Rgb lit(const Glow &g, Rgb c, float r);

/** The whole painted dial, in place. */
void relight(Canvas888 &c, const Geo &geo, const Glow &g);

}  // namespace gauge
