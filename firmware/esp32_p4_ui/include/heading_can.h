#pragma once

#include <elc_can_codec.h>
#include <stdint.h>

/**
 * The car's heading for the gauges, from the GPS card's motion frames (0x223), on every screen.
 *
 * A GPS only knows a course while it moves: below walking pace the last good one is kept (a standing car does not
 * turn). Without a fix it is kept for 30 s (a tunnel, a bridge), then it is unknown again.
 */

/** Feed every frame from the bus. Never claims the frame: the center's clock and position read it too. */
void heading_can_frame(const ElcCanFrame &f, uint32_t now_ms);

/** Made-up driving (the demo, test data) has no GPS course, so the screens make one up, all from the center's uptime (the
 *  one in its heartbeat) and so all the same. The center gives its own here; heading_can_frame() reads it on the others. */
void heading_can_center_uptime(uint32_t s);

/** The made-up heading: wanders around northwest. */
float heading_can_made_up();

/** The heading, 0..360 clockwise from north. False until the car has moved with a fix. */
bool heading_can_get(float *deg, uint32_t now_ms);
