#include "pad_hid.h"

#include <string.h>

namespace {

constexpr int kMaxIds = 16;   // report IDs tracked for bit offsets
constexpr int kMaxUsages = 32;

int32_t item_signed(uint32_t v, int size) {
  if (size == 1) return (int8_t)v;
  if (size == 2) return (int16_t)v;
  return (int32_t)v;
}

int slot_for(uint16_t page, uint16_t usage) {
  if (page == 0x01) {
    switch (usage) {
      case 0x30: return PadHid::X;
      case 0x31: return PadHid::Y;
      case 0x32: return PadHid::Z;
      case 0x33: return PadHid::RX;
      case 0x34: return PadHid::RY;
      case 0x35: return PadHid::RZ;
      case 0x39: return PadHid::HAT;
      default: return -1;
    }
  }
  if (page == 0x02) {
    if (usage == 0xC5) return PadHid::BRAKE;
    if (usage == 0xC4) return PadHid::ACCEL;
    return -1;
  }
  if (page == 0x09 && usage >= 1 && usage <= 16) return PadHid::BUTTON1 + (usage - 1);
  if (page == 0x0C && usage == 0x223) return PadHid::HOME;
  return -1;
}

int64_t extract(const uint8_t *data, size_t len, uint16_t bit, uint8_t size, bool is_signed) {
  uint64_t v = 0;
  for (int i = 0; i < size; i++) {
    const uint32_t b = bit + i;
    if (b / 8 >= len) return INT64_MIN;
    if (data[b / 8] & (1u << (b % 8))) v |= (uint64_t)1 << i;
  }
  if (is_signed && size < 64 && (v & ((uint64_t)1 << (size - 1)))) v |= ~(uint64_t)0 << size;
  return (int64_t)v;
}

float axis(const PadHid::Field &f, int64_t v) {  // -1..1
  if (f.max <= f.min) return 0;
  float t = ((float)(v - f.min) / (float)(f.max - f.min)) * 2.0f - 1.0f;
  return t < -1 ? -1 : (t > 1 ? 1 : t);
}

float trigger(const PadHid::Field &f, int64_t v) {  // 0..1
  if (f.max <= f.min) return 0;
  float t = (float)(v - f.min) / (float)(f.max - f.min);
  return t < 0 ? 0 : (t > 1 ? 1 : t);
}

}  // namespace

bool PadHid::parse(const uint8_t *d, size_t len) {
  for (auto &f : _f) f = Field();
  _ids = false;

  struct Globals {
    uint16_t page = 0;
    int32_t lmin = 0, lmax = 0;
    uint32_t size = 0, count = 0;
    uint8_t id = 0;
  } g, stack[4];
  int sp = 0;
  uint32_t usages[kMaxUsages];
  int nusages = 0;
  uint32_t umin = 0, umax = 0;
  bool have_range = false;
  uint8_t ids[kMaxIds] = {0};
  uint16_t offs[kMaxIds] = {0};
  int nids = 1;  // ids[0] = 0: reports without an ID

  auto offset_of = [&](uint8_t id) -> uint16_t & {
    for (int i = 0; i < nids; i++) {
      if (ids[i] == id) return offs[i];
    }
    if (nids < kMaxIds) {
      ids[nids] = id;
      offs[nids] = 0;
      return offs[nids++];
    }
    return offs[kMaxIds - 1];
  };

  size_t i = 0;
  while (i < len) {
    const uint8_t pfx = d[i++];
    if (pfx == 0xFE) {  // long item
      if (i + 1 >= len) break;
      i += 2 + d[i];
      continue;
    }
    const int sz = (pfx & 3) == 3 ? 4 : (pfx & 3);
    if (i + sz > len) break;
    uint32_t v = 0;
    for (int k = 0; k < sz; k++) v |= (uint32_t)d[i + k] << (8 * k);
    i += sz;
    const int type = (pfx >> 2) & 3, tag = pfx >> 4;

    if (type == 1) {  // global
      switch (tag) {
        case 0: g.page = (uint16_t)v; break;
        case 1: g.lmin = item_signed(v, sz); break;
        case 2: g.lmax = item_signed(v, sz); break;
        case 7: g.size = v; break;
        case 8:
          g.id = (uint8_t)v;
          _ids = true;
          break;
        case 9: g.count = v; break;
        case 10:
          if (sp < 4) stack[sp++] = g;
          break;
        case 11:
          if (sp > 0) g = stack[--sp];
          break;
        default: break;
      }
    } else if (type == 2) {  // local
      // A 4-byte usage carries its own page in the high half.
      const uint32_t u = (sz == 4) ? v : ((uint32_t)g.page << 16) | v;
      if (tag == 0 && nusages < kMaxUsages) usages[nusages++] = u;
      if (tag == 1) {
        umin = u;
        have_range = true;
      }
      if (tag == 2) {
        umax = u;
        have_range = true;
      }
    } else if (type == 0) {  // main
      if (tag == 8) {  // Input
        uint16_t &off = offset_of(g.id);
        const bool constant = v & 1, variable = v & 2;
        if (!constant && g.size <= 32) {
          for (uint32_t n = 0; n < g.count; n++) {
            uint32_t u;
            if (variable) {
              if (n < (uint32_t)nusages) u = usages[n];
              else if (have_range && umin + n <= umax) u = umin + n;
              else if (nusages > 0) u = usages[nusages - 1];
              else continue;
            } else {
              // Array: only the Consumer page's Home key is of use (Xbox pads send it so). Record it as a field
              // whose value must equal the usage.
              u = nusages > 0 ? usages[0] : umin;
              if (((u >> 16) == 0x0C) && n == 0) {
                Field &f = _f[HOME];
                if (!f.present) {
                  f.present = true;
                  f.report_id = g.id;
                  f.size = (uint8_t)g.size;
                  f.bit = (uint16_t)(off + n * g.size);
                  f.min = -1;  // marks an array: pressed when the value is 0x223
                  f.max = -1;
                }
              }
              continue;
            }
            const int s = slot_for((uint16_t)(u >> 16), (uint16_t)u);
            if (s < 0 || _f[s].present) continue;
            Field &f = _f[s];
            f.present = true;
            f.report_id = g.id;
            f.size = (uint8_t)g.size;
            f.bit = (uint16_t)(off + n * g.size);
            f.min = g.lmin;
            f.max = g.lmax;
          }
        }
        off = (uint16_t)(off + g.size * g.count);
      }
      if (tag == 9 || tag == 11) {
        // Output / Feature: separate reports, no input offset.
      }
      nusages = 0;
      have_range = false;
      umin = umax = 0;
    }
  }
  bool any = _f[HAT].present || (_f[X].present && _f[Y].present);
  for (int b = 0; b < 16 && !any; b++) any = _f[BUTTON1 + b].present;
  return any;
}

bool PadHid::apply(uint8_t report_id, const uint8_t *data, size_t len, PadReport &st) const {
  bool any = false;
  auto get = [&](Slot s, int64_t &v) {
    const Field &f = _f[s];
    if (!f.present || f.report_id != report_id) return false;
    v = extract(data, len, f.bit, f.size, f.min < 0 && f.max >= 0);
    if (v == INT64_MIN) return false;
    any = true;
    return true;
  };
  int64_t v;
  if (get(X, v)) st.lx = axis(_f[X], v);
  if (get(Y, v)) st.ly = axis(_f[Y], v);
  // Right stick: Z / Rz on Xbox-style pads (triggers then on the Simulation page), else Rx / Ry.
  const bool zrz = _f[Z].present && _f[RZ].present;
  if (zrz) {
    if (get(Z, v)) st.rx = axis(_f[Z], v);
    if (get(RZ, v)) st.ry = axis(_f[RZ], v);
    if (!_f[BRAKE].present && get(RX, v)) st.lt = trigger(_f[RX], v);
    if (!_f[ACCEL].present && get(RY, v)) st.rt = trigger(_f[RY], v);
  } else {
    if (get(RX, v)) st.rx = axis(_f[RX], v);
    if (get(RY, v)) st.ry = axis(_f[RY], v);
    if (!_f[BRAKE].present && get(Z, v)) st.lt = trigger(_f[Z], v);
  }
  if (get(BRAKE, v)) st.lt = trigger(_f[BRAKE], v);
  if (get(ACCEL, v)) st.rt = trigger(_f[ACCEL], v);
  if (get(HAT, v)) {
    const Field &f = _f[HAT];
    const int64_t span = (int64_t)f.max - f.min;
    const int64_t dir = v - f.min;
    if (v < f.min || v > f.max) st.hat = -1;
    else if (span == 7) st.hat = (int8_t)dir;
    else if (span == 3) st.hat = (int8_t)(dir * 2);
    else st.hat = -1;
  }
  for (int b = 0; b < 16; b++) {
    if (get((Slot)(BUTTON1 + b), v)) {
      if (v) st.buttons |= (uint16_t)(1u << b);
      else st.buttons &= (uint16_t)~(1u << b);
    }
  }
  if (get(HOME, v)) st.home_key = (_f[HOME].min == -1 && _f[HOME].max == -1) ? v == 0x223 : v != 0;
  st.home = st.home_key || (st.buttons & (1u << 12));
  return any;
}
