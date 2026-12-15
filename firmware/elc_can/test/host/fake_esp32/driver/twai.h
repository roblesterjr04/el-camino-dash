#pragma once
// The TWAI driver calls elc_can.cpp uses; test_elc_can_tx.cpp implements them.
#include <stdint.h>
#include "gpio.h"
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define TWAI_MODE_NORMAL 0
#define pdMS_TO_TICKS(ms) (ms)
enum twai_state_t { TWAI_STATE_STOPPED, TWAI_STATE_RUNNING, TWAI_STATE_BUS_OFF, TWAI_STATE_RECOVERING };
struct twai_general_config_t { uint32_t tx_queue_len, rx_queue_len; };
struct twai_timing_config_t {};
struct twai_filter_config_t {};
struct twai_message_t {
  uint32_t extd, rtr, ss, identifier;
  uint8_t data_length_code, data[8];
};
struct twai_status_info_t {
  twai_state_t state;
  uint32_t msgs_to_tx, tx_error_counter, rx_error_counter;
};
#define TWAI_GENERAL_CONFIG_DEFAULT(tx, rx, mode) twai_general_config_t{(void(tx), void(rx), void(mode), 5u), 5u}
#define TWAI_TIMING_CONFIG_500KBITS() twai_timing_config_t{}
#define TWAI_TIMING_CONFIG_250KBITS() twai_timing_config_t{}
#define TWAI_FILTER_CONFIG_ACCEPT_ALL() twai_filter_config_t{}
esp_err_t twai_driver_install(const twai_general_config_t *, const twai_timing_config_t *, const twai_filter_config_t *);
esp_err_t twai_driver_uninstall();
esp_err_t twai_start();
esp_err_t twai_transmit(const twai_message_t *, uint32_t ticks);
esp_err_t twai_receive(twai_message_t *, uint32_t ticks);
esp_err_t twai_get_status_info(twai_status_info_t *);
esp_err_t twai_initiate_recovery();
