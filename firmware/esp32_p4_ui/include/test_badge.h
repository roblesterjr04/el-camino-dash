#pragma once

// "TEST DATA" over the face while the gauges show made-up readings (SensorLink::testing()).

/** Call every loop pass after the gauges are updated, before p4_screen_frame(). */
void test_badge_poll(bool on);
