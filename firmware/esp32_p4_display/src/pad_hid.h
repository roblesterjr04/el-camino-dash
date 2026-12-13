#pragma once

// A Bluetooth (HID over GATT) gamepad's reports, read through its HID report descriptor.
//
// Plain C++ with no Arduino or ESP-IDF headers: test/host/test_pad_hid.cpp runs it on a PC.
//
// The descriptor says where each control sits in which report; PadHid keeps those positions for the controls a
// gamepad has (sticks, triggers, hat, buttons 1-16, the Home key) and turns each report into a PadReport. Button
// numbers are the HID ones (1-based). Xbox Series / One pads on BLE and most others in their "Android" or
// "Xbox" mode (8BitDo...) use: 1 A, 2 B, 4 X, 5 Y, 7 LB, 8 RB, 11 View / Select, 12 Menu / Start, 13 Home,
// 14 left stick, 15 right stick.

#include <stddef.h>
#include <stdint.h>

struct PadReport {
  float lx = 0, ly = 0;  // left stick, -1..1 (+ right / down)
  float rx = 0, ry = 0;  // right stick
  float lt = 0, rt = 0;  // triggers, 0..1
  int8_t hat = -1;       // d-pad: -1 centred, 0 up, 1 up-right ... 7 up-left
  uint16_t buttons = 0;  // bit n-1 = button n
  bool home = false;     // button 13, or the Consumer page's AC Home key (Xbox pads send it in its own report)
  bool home_key = false; // the AC Home key alone (kept between reports)
};

class PadHid {
 public:
  /** Reads a report map (characteristic 0x2A4B). False if it describes no stick, hat or button. */
  bool parse(const uint8_t *desc, size_t len);
  /** Applies one input report (without its report ID byte when it comes through a Report characteristic: pass the
   *  ID from its Report Reference descriptor). Fields in other reports keep their last values. False if the report
   *  carries no gamepad field. */
  bool apply(uint8_t report_id, const uint8_t *data, size_t len, PadReport &state) const;
  bool uses_report_ids() const { return _ids; }

  enum Slot : uint8_t { X, Y, Z, RX, RY, RZ, HAT, BRAKE, ACCEL, HOME, BUTTON1, NUM_SLOTS = BUTTON1 + 16 };
  struct Field {
    bool present = false;
    uint8_t report_id = 0;
    uint8_t size = 0;  // bits
    uint16_t bit = 0;  // offset in the report, after the ID byte
    int32_t min = 0, max = 0;
  };
  const Field &field(Slot s) const { return _f[s]; }

 private:
  Field _f[NUM_SLOTS];
  bool _ids = false;
};
