#include "ui_theme.h"

#include <elc_fonts.h>

UiTheme ui_theme(uint8_t t, bool red, bool night) {
  UiTheme th{};
  if (t == 1) {
    th = {lv_color_hex(0x010a04), lv_color_hex(0x5dff8f), lv_color_hex(0x2fae5c), lv_color_hex(0x17602f),
          lv_color_hex(0xb8ffcc), lv_color_hex(0x021008), lv_color_hex(0x06200f), lv_color_hex(0x1a6a35),
          lv_color_hex(0xb8ffcc), lv_color_hex(0xffb347), &elc_vt_72, &elc_vt_56, &elc_vt_36, &elc_vt_28};
  } else if (t == 2) {
    th = {lv_color_hex(0x060708), lv_color_hex(0xf3f5f6), lv_color_hex(0x9aa4aa), lv_color_hex(0x5d666c),
          lv_color_hex(0xff7a2f), lv_color_hex(0x0b0c0d), lv_color_hex(0x171b1e), lv_color_hex(0x2b3136),
          lv_color_hex(0x45d483), lv_color_hex(0xff3b30), &elc_sa_56, &elc_sa_46, &elc_sm_28, &elc_sm_22};
  } else if (t == 3) {
    th = {lv_color_hex(0x120e0b), lv_color_hex(0xf4e8cc), lv_color_hex(0xc9bda3), lv_color_hex(0x8a7d68),
          lv_color_hex(0xf06a12), lv_color_hex(0x1c0c04), lv_color_hex(0x2a241e), lv_color_hex(0x5a5144),
          lv_color_hex(0x7fce33), lv_color_hex(0xff4a30), &elc_vt_72, &elc_vt_56, &elc_vt_36, &elc_vt_28};
  } else if (t == 4) {
    th = {lv_color_hex(0x020706), lv_color_hex(0x62f2de), lv_color_hex(0x7fbcb2), lv_color_hex(0x3f6f68),
          lv_color_hex(0xffb437), lv_color_hex(0x1c1002), lv_color_hex(0x0a2422), lv_color_hex(0x1c4a45),
          lv_color_hex(0x62f2de), lv_color_hex(0xff4a3a), &elc_sa_56, &elc_sa_46, &elc_sm_28, &elc_sm_22};
  } else if (t == 5 && red) {
    th = {lv_color_hex(0x080101), lv_color_hex(0xe23a28), lv_color_hex(0xa32a1d), lv_color_hex(0x7a1c12),
          lv_color_hex(0xff5a44), lv_color_hex(0x080101), lv_color_hex(0x1c0403), lv_color_hex(0x5c120c),
          lv_color_hex(0xc03122), lv_color_hex(0xff5a44), &elc_np_56, &elc_np_44, &elc_b_28, &elc_b_22};
  } else if (t == 6) {
    th = {lv_color_hex(0x0b0c0c), lv_color_hex(0xf7f6f0), lv_color_hex(0xa8aaa7), lv_color_hex(0x757875),
          lv_color_hex(0xff5a1e), lv_color_hex(0x120500), lv_color_hex(0x1c1e1e), lv_color_hex(0x3c3f3f),
          lv_color_hex(0x6fcf7f), lv_color_hex(0xff4436), &elc_bs_54, &elc_bs_44, &elc_b_28, &elc_b_22};
  } else if (t == 7) {
    th = {lv_color_hex(0x080a10), lv_color_hex(0xf1f3f4), lv_color_hex(0xa6aeb4), lv_color_hex(0x6d757c),
          lv_color_hex(0xffb02e), lv_color_hex(0x1a1002), lv_color_hex(0x17191c), lv_color_hex(0x3d4349),
          lv_color_hex(0x4dff6a), lv_color_hex(0xff3b2f), &elc_bc_58, &elc_bc_46, &elc_b_28, &elc_b_22};
  } else if (t == 8) {
    th = {lv_color_hex(0x070606), lv_color_hex(0xf6eeec), lv_color_hex(0xb09c98), lv_color_hex(0x6f5c59),
          lv_color_hex(0xffb21e), lv_color_hex(0x120404), lv_color_hex(0x1a1313), lv_color_hex(0x45302d),
          lv_color_hex(0x4fe04a), lv_color_hex(0xff2a1a), &elc_sa_56, &elc_sa_46, &elc_sm_28, &elc_sm_22};
  } else if (t == 9) {  // the helmet's display: cyan on near black, red and gold armour round it
    th = {lv_color_hex(0x02070a), lv_color_hex(0xe8fbff), lv_color_hex(0x7fb8cc), lv_color_hex(0x3f6a7a),
          lv_color_hex(0x6fe6ff), lv_color_hex(0x021018), lv_color_hex(0x061820), lv_color_hex(0x1f4a5c),
          lv_color_hex(0x4dffa0), lv_color_hex(0xff4a3a), &elc_sa_56, &elc_sa_46, &elc_sm_28, &elc_sm_22};
  } else if (t == 5) {
    th = {lv_color_hex(0x0d100f), lv_color_hex(0xf1efe4), lv_color_hex(0xa9b7af), lv_color_hex(0x71877b),
          lv_color_hex(0xd3a24a), lv_color_hex(0x1c1305), lv_color_hex(0x1d2321), lv_color_hex(0x3f5048),
          lv_color_hex(0x58d68a), lv_color_hex(0xff5a45), &elc_np_56, &elc_np_44, &elc_b_28, &elc_b_22};
  } else {
    th = {lv_color_hex(0x0c0b09), lv_color_hex(0xefe7d5), lv_color_hex(0xa79d88), lv_color_hex(0x6f6758),
          lv_color_hex(0xe8a33d), lv_color_hex(0x1e1405), lv_color_hex(0x1d1a15), lv_color_hex(0x3d372e),
          lv_color_hex(0x7fcf8a), lv_color_hex(0xff6a55), &elc_bc_58, &elc_bc_46, &elc_b_28, &elc_b_22};
  }
  if (night && t == 6) {  // warm bulbs
    th.text = lv_color_hex(0xffd9a3);
    th.dim = lv_color_hex(0xbd9566);
    th.faint = lv_color_hex(0x86684a);
    th.accent = lv_color_hex(0xff6a26);
    th.surface = lv_color_hex(0x1d1710);
    th.line = lv_color_hex(0x4a3a26);
  } else if (night && (t == 0 || t > 9)) {  // bulbs with green covers
    th.text = lv_color_hex(0xa9efbf);
    th.dim = lv_color_hex(0x6fae83);
    th.faint = lv_color_hex(0x4c7d5c);
    th.accent = lv_color_hex(0x8dffb4);
    th.surface = lv_color_hex(0x0f1a13);
    th.line = lv_color_hex(0x2c4a37);
    th.ink = lv_color_hex(0x06130c);
  }
  return th;
}

const char *ui_theme_name(uint8_t t) {
  static const char *const kNames[10] = {"60s", "Fallout", "Modern", "Hellfire", "80s", "Hunter", "70s", "BTTF", "KITT", "Iron Man"};
  return kNames[t < 10 ? t : 0];
}
