// The band the console draws over its screen while another module takes a firmware update (fw_watch.h).
#include <stdio.h>

#include "fw_watch.h"
#include "oled_gfx.h"

/** Over the normal screen while any other module takes a firmware update (fw_watch.h): a band along the bottom with
 *  the module's name, how far it has got and a bar; two or more at once show the count and the slowest. "Updated" or
 *  "Update failed" stays 4 s after the end. The knobs keep working underneath. */
void fw_watch_draw(OledGfx &g, const FwWatch &w, const lv_font_t *font, FwNameFn name_of) {
  FwWatch::Row r[FwWatch::kMax];
  const int n = w.rows(r);
  if (!n) return;
  int receiving = 0, slowest = -1;
  for (int i = 0; i < n; i++)
    if (r[i].state == FwWatch::State::Receiving) {
      receiving++;
      if (slowest < 0 || r[i].permille() < r[slowest].permille()) slowest = i;
    }
  const FwWatch::Row &show = slowest >= 0 ? r[slowest] : r[0];
  char name[40], line[56], pct[8];
  name_of(show.node, name, sizeof(name));
  if (receiving > 1) {
    snprintf(line, sizeof(line), "Updating %d modules", receiving);
  } else if (show.state == FwWatch::State::Receiving) {
    snprintf(line, sizeof(line), "Updating %s", name);
  } else {
    snprintf(line, sizeof(line), "%s %s", name, show.state == FwWatch::State::Done ? "updated" : "update failed");
  }
  snprintf(pct, sizeof(pct), "%u%%", (unsigned)(show.permille() / 10));
  g.box(0, 48, OledGfx::W, 16, 0);
  g.box(0, 48, OledGfx::W, 1, 5);  // a rule above the band
  char fit[56];
  OledGfx::fit(line, font, 132, fit, sizeof(fit));
  g.text(fit, 2, 61, font, 13);
  if (show.state == FwWatch::State::Failed) return;
  g.text(pct, 168, 61, font, 13, TextAlign::Right);
  g.bar(172, 53, 82, 7, show.permille() / 1000.0f, 13, 3);
}
