#pragma once

// ESP32-P4 (+ ESP32-C6 co-processor, BLE only): BLE GATT info line only. No Bluetooth Classic / A2DP
// phone audio on this hardware path. Advertising restarts when disconnected.
// begin() returns at once: a task brings the co-processor up (seconds) while the gauges already run.
void center_ble_begin(const char *info);
void center_ble_loop();
bool center_ble_is_connected();
