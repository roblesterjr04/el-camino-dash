// Host renderer: draws gauge faces with the firmware's LVGL code and writes PPM images.
//   render <out.ppm> <theme 0..6> <face 0..5> <variant> [W H] [nodata] [steps]
//   PHONE="<mode>" adds the call card (`phone demo <mode>`, e.g. "active muted"), 4 min 32 s into the call.
//   MENU="<page>[:<keys>]" opens the menu on that page (0 home, 2 … 6 phone; 1 is reserved) over the face, then feeds knob keys
//   (comma separated: r<n> rotate, p press, b back); with PHONE the phone demo runs underneath.
#include <test_badge.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <lvgl.h>
#include <elc_gauges.h>
#include <phone_can.h>
#include <ui_menu.h>

void host_set_ms(uint32_t ms);
static uint16_t *g_fb;
static int W = 800, H = 800;
static long g_flushed = 0;

static void flush_cb(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *p) {
  const int w = lv_area_get_width(a);
  g_flushed += (long)w * lv_area_get_height(a);
  for (int y = a->y1; y <= a->y2; y++) memcpy(g_fb + (size_t)y * W + a->x1, p + (size_t)(y - a->y1) * w, (size_t)w * 2);
  lv_disp_flush_ready(d);
}

static GaugeData sample(int step) {
  GaugeData d;
  d.fresh = true;
  d.mph = 47 + step * 3;
  d.rpm = 2850 + step * 150;
  d.fuel_pct = 64;
  d.coolant_f = 195;
  d.oil_psi = 38;
  d.amp = 20;
  d.charging = 1;
  d.odo_valid = true;
  d.odo_mi = 96671.7f;
  d.trip_mi = 12.3f;
  d.heading_valid = !getenv("NOHEAD");
  d.heading_deg = getenv("HEAD") ? (float)atof(getenv("HEAD")) : 312.0f + (float)step;
  d.econ_valid = true;
  d.mpg_avg = 17.6f;
  d.mpg_inst = 21;
  d.dte_mi = 245;
  d.time_valid = true;
  d.hour = 10;
  d.minute = 8;
  d.second = 32;
  d.date_text = "Mon, Sep 28";
  d.place_text = "";
  d.media_connected = true;
  d.media_title = "billy";
  d.media_artist = "Stephen Wilson Jr.";
  d.media_elapsed = 83 + step;
  d.media_duration = 215;
  if (getenv("RADIO")) {  // the radio as media_can_fill_radio() fills it from the radio's NOW PLAYING
    d.media_radio = true;
    d.media_title = "101.1 FM  KGSR";
    d.media_artist = "Gary Clark Jr. - Bright Lights";
    d.media_detail = "PRESET 3 \xC2\xB7 STEREO";
    d.media_signal = 0.8f;
    d.media_elapsed = d.media_duration = 0;
  }
  if (getenv("TROUBLE")) {  // every warning at once: overheating, no oil pressure, low fuel, not charging, over the redline
    d.coolant_f = 244;
    d.oil_psi = 5;
    d.fuel_pct = 8;
    d.charging = 0;
    d.amp = -18;
    d.rpm = 5400;
    d.mph = 104;
    d.banner = "LOW OIL PRESSURE";
  }
  if (getenv("LONG")) {  // long titles, accents and a script the theme may lack
    d.media_title = "Señor Blues (Live at the Montréal Jazz Festival) – 2004 Remaster";
    d.media_artist = "Sigur Rós, Björk & Москва Symphony Orchestra";
    d.media_elapsed = 3725;
    d.media_duration = 4210;
  }
  if (getenv("BOOT")) {  // no wall time yet, no phone
    d.time_valid = false;
    d.date_text = nullptr;
    d.place_text = "Boot clock";
    d.hour = 0;
    d.minute = 3;
    d.media_connected = false;
  }
  // A synthetic 200×200 cover (sunset gradient, sun, stripes) in a 208-px stride like the P4 decoder's.
  static uint16_t art[208 * 200];
  static bool made = false;
  if (!made) {
    made = true;
    for (int y = 0; y < 200; y++) {
      for (int x = 0; x < 208; x++) {
        float r = 40 + 200 * y / 200.0f, g = 30 + 90 * (1 - y / 200.0f), b = 120 - 80 * y / 200.0f;
        const float dx = x - 100, dy = y - 120;
        if (dx * dx + dy * dy < 45 * 45) { r = 255; g = 200; b = 80; }
        if (y > 150 && ((y / 6) % 2 == 0)) { r *= 0.4f; g *= 0.4f; b *= 0.6f; }
        art[y * 208 + x] = (uint16_t)((((int)r >> 3) << 11) | (((int)g >> 2) << 5) | ((int)b >> 3));
      }
    }
  }
  if (getenv("ART")) {
    d.art_px = art;
    d.art_w = 200;
    d.art_h = 200;
    d.art_stride = 208;
    d.art_id = 1;
  }
  return d;
}

int main(int argc, char **argv) {
  if (argc < 5) { fprintf(stderr, "usage\n"); return 1; }
  if (argc >= 7) { W = atoi(argv[5]); H = atoi(argv[6]); }
  const bool nodata = argc >= 8 && atoi(argv[7]);
  const int steps = argc >= 9 ? atoi(argv[8]) : 0;
  lv_init();
  g_fb = (uint16_t *)calloc((size_t)W * H, 2);
  static lv_disp_draw_buf_t db;
  static lv_color_t *strip = (lv_color_t *)malloc((size_t)W * 48 * 2);
  lv_disp_draw_buf_init(&db, strip, nullptr, (uint32_t)W * 48);
  static lv_disp_drv_t dd;
  lv_disp_drv_init(&dd);
  dd.hor_res = W; dd.ver_res = H; dd.flush_cb = flush_cb; dd.draw_buf = &db; 
  lv_disp_drv_register(&dd);
  lv_obj_t *scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  const int size = W < H ? W : H;
  gauges_begin(scr, (W - size) / 2, (H - size) / 2, size);
  gauges_show((GaugeTheme)atoi(argv[2]), (GaugeFace)atoi(argv[3]), (uint8_t)atoi(argv[4]));
  uint32_t ms = 1000;
  GaugeData d = sample(0);
  d.fresh = !nodata;
  host_set_ms(ms);
  gauges_update(d, ms);
  lv_refr_now(nullptr);
  fprintf(stderr, "paint %u ms, first frame %ld px\n", gauges_last_paint_ms(), g_flushed);
  for (int s = 1; s <= steps; s++) {
    // settle smoothing, then move one step
    d = sample(s);
    d.fresh = !nodata;
    for (int k = 0; k < 40; k++) { ms += 16; host_set_ms(ms); gauges_update(d, ms); g_flushed = 0; lv_refr_now(nullptr); }
  }
  if (steps) {
    d = sample(steps + 1);
    d.fresh = !nodata;
    ms += 16; host_set_ms(ms); g_flushed = 0; gauges_update(d, ms); lv_refr_now(nullptr);
    fprintf(stderr, "one step later: %ld px redrawn (%.1f%% of screen)\n", g_flushed, 100.0 * g_flushed / (W * H));
    for (int k = 0; k < 60; k++) { ms += 16; host_set_ms(ms); gauges_update(d, ms); lv_refr_now(nullptr); }
  }
  if (const char *mn = getenv("MENU")) {
    static uint8_t s_th;
    s_th = (uint8_t)atoi(argv[2]);
    static UiMenuHost host;
    host.theme = []() { return s_th; };
    host.red_mode = []() { return (uint8_t)(gauges_red() ? 1 : 0); };
    host.set_red_mode = [](uint8_t) {};
    static ElcCanTime s_tm;  // a fixed UTC-4 until a zone is picked: "UTC-4"
    s_tm.utc = 1790712987u;
    s_tm.offset_min = -240;
    s_tm.flags = ELC_CAN_TIME_VALID;
    host.time = []() { return s_tm; };
    host.set_time_zone = [](uint8_t z) {
      s_tm.zone = z;
      s_tm.offset_min = z == 1 ? -240 : -300;
    };
    ui_menu_begin(&host);
    if (const char *ph = getenv("PHONE")) {
      char cmd[64], reply[1024];
      snprintf(cmd, sizeof(cmd), "phone demo %s", ph);
      phone_can_command(cmd, reply, sizeof(reply));
    }
    auto run = [&](int frames) {
      for (int k = 0; k < frames; k++) {
        ms += 16;
        host_set_ms(ms);
        phone_can_poll(true, ms);
        lv_timer_handler();
      }
    };
    ms += 25000;  // 25 s into the demo (the pairing countdown shows 1:35)
    host_set_ms(ms);
    run(5);
    ui_menu_open((UiMenuPage)atoi(mn));
    run(40);
    for (const char *k = strchr(mn, ':'); k && *k; k = strchr(k, ',')) {
      k++;
      if (*k == 'r') ui_menu_rotate(atoi(k + 1));
      if (*k == 'p') ui_menu_press();
      if (*k == 'b') ui_menu_back();
      run(40);
    }
    lv_refr_now(nullptr);
    char m[64], sb[64];
    ui_menu_describe(m, sizeof(m), sb, sizeof(sb));
    fprintf(stderr, "menu: \"%s\" / \"%s\"\n", m, sb);
  } else if (const char *ph = getenv("PHONE")) {
    char cmd[64], reply[1024];
    snprintf(cmd, sizeof(cmd), "phone demo %s", ph);
    phone_can_command(cmd, reply, sizeof(reply));
    ms += 272000;
    host_set_ms(ms);
    phone_can_poll(true, ms);
    g_flushed = 0;
    lv_refr_now(nullptr);
    phone_can_describe(reply, sizeof(reply));
    fprintf(stderr, "%s\n", reply);
  }
  if (getenv("BADGE")) {  // the TEST DATA badge of made-up sensor readings
    test_badge_poll(true);
    lv_timer_handler();
    lv_refr_now(nullptr);
  }
  FILE *f = fopen(argv[1], "wb");
  fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (int i = 0; i < W * H; i++) {
    uint16_t c = g_fb[i];
    unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
  return 0;
}
