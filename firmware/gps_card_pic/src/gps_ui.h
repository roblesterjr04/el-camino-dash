#ifndef GPS_UI_H
#define GPS_UI_H

// The GPS card's menu page (the UI channel): read-only lines so the center and console show that the card is on
// the bus and what the puck is doing. Status (No puck / Searching / 2D fix / 3D fix), satellites, latitude,
// longitude. Values go out after the items, again whenever the status changes, and once a second while the page
// is open (VIEW).
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GPS_UI_GENERATION 2u  // generation 1 had no page

void gps_ui_describe(uint8_t what);
void gps_ui_transfer(uint16_t base, uint8_t src, const uint8_t *p, uint8_t n, uint8_t total, uint32_t now_ms);
void gps_ui_poll(uint32_t now_ms);

#ifdef __cplusplus
}
#endif
#endif
