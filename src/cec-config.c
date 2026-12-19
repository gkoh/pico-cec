#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "class/hid/hid.h"
#include "tusb.h"

#include "cec-config.h"
#include "cec-id.h"
#include "cec-user.h"
#include "nvs.h"

#if configNUMBER_OF_CORES != 1
#error "Global configuration access is not SMP safe."
#endif

/** Global configuration singleton, only written by cec_config_commit(). */
static cec_config_t global_cfg = {0x0};

/**
 * Default EDID probe delay in milliseconds.
 *
 * Number of milliseconds to delay the EDID probe. The DDC bus is shared and a
 * delay can avoid access conflicts.
 */
static const uint32_t default_edid_delay_ms = 5000;

/**
 * Default physical address.
 *
 * 0x0000 is typically reserved for the television and we never claim it.
 * Thus, use CEC_PADDR_UNKNOWN to indicate "auto-query over HDMI-DCD".
 */
static const uint16_t default_physical_addr = CEC_PADDR_UNKNOWN;

/**
 * Default logical address.
 *
 * Valid values are 0x00 through to 0x0f.
 * CEC_LADDR_TV and CEC_LADDR_UNREGISTERED are treated as 'auto-allocate'.
 * Anything else is treated as 'hardcoded'.
 */
static const uint8_t default_logical_addr = CEC_LADDR_UNREGISTERED;

/**
 * Default device type.
 *
 * One of "playback" or "recording" enumeration.
 */
static const uint8_t default_device_type = CEC_CONFIG_DEVICE_TYPE_PLAYBACK;

/**
 * Default state of the status LED.
 *
 * A non-zero value enables the status LED by default, set from the CMake
 * build option CEC_LED_DEFAULT_STATE.
 */
#ifndef CEC_LED_DEFAULT_STATE
#define CEC_LED_DEFAULT_STATE 1
#endif

/**
 * Default (Kodi) key mapping from CEC user control to HID keyboard entry.
 */
static const uint8_t default_kodi_user_keymap[CEC_USER_CONTROL_COUNT] = {
    [CEC_USER_SELECT] = HID_KEY_ENTER,
    [CEC_USER_UP] = HID_KEY_ARROW_UP,
    [CEC_USER_DOWN] = HID_KEY_ARROW_DOWN,
    [CEC_USER_LEFT] = HID_KEY_ARROW_LEFT,
    [CEC_USER_RIGHT] = HID_KEY_ARROW_RIGHT,
    [CEC_USER_OPTIONS] = HID_KEY_C,
    [CEC_USER_EXIT] = HID_KEY_BACKSPACE,
    [CEC_USER_0] = HID_KEY_0,
    [CEC_USER_1] = HID_KEY_1,
    [CEC_USER_2] = HID_KEY_2,
    [CEC_USER_3] = HID_KEY_3,
    [CEC_USER_4] = HID_KEY_4,
    [CEC_USER_5] = HID_KEY_5,
    [CEC_USER_6] = HID_KEY_6,
    [CEC_USER_7] = HID_KEY_7,
    [CEC_USER_8] = HID_KEY_8,
    [CEC_USER_9] = HID_KEY_9,
    [CEC_USER_DISPLAY_INFO] = HID_KEY_I,
    [CEC_USER_PLAY] = HID_KEY_P,
    [CEC_USER_STOP] = HID_KEY_X,
    [CEC_USER_PAUSE] = HID_KEY_SPACE,
    [CEC_USER_REWIND] = HID_KEY_R,
    [CEC_USER_FAST_FWD] = HID_KEY_F,
    [CEC_USER_SUB_PICTURE] = HID_KEY_L,
    [CEC_USER_POWER_OFF] = HID_KEY_NONE,
    [CEC_USER_POWER_ON] = HID_KEY_NONE,
    0x00,
};

/**
 * Key mapping for MiSTer integration, from LaserBearIndustries.
 */
static const uint8_t default_mister_user_keymap[CEC_USER_CONTROL_COUNT] = {
    [CEC_USER_SELECT] = HID_KEY_ENTER,
    [CEC_USER_UP] = HID_KEY_ARROW_UP,
    [CEC_USER_DOWN] = HID_KEY_ARROW_DOWN,
    [CEC_USER_LEFT] = HID_KEY_ARROW_LEFT,
    [CEC_USER_RIGHT] = HID_KEY_ARROW_RIGHT,
    [CEC_USER_OPTIONS] = HID_KEY_F12,
    [CEC_USER_EXIT] = HID_KEY_F12,
    [CEC_USER_0] = HID_KEY_0,
    [CEC_USER_1] = HID_KEY_1,
    [CEC_USER_2] = HID_KEY_2,
    [CEC_USER_3] = HID_KEY_3,
    [CEC_USER_4] = HID_KEY_4,
    [CEC_USER_5] = HID_KEY_5,
    [CEC_USER_6] = HID_KEY_6,
    [CEC_USER_7] = HID_KEY_7,
    [CEC_USER_8] = HID_KEY_8,
    [CEC_USER_9] = HID_KEY_9,
    [CEC_USER_DISPLAY_INFO] = HID_KEY_I,
    [CEC_USER_PLAY] = HID_KEY_F12,
    [CEC_USER_STOP] = HID_KEY_F12,
    [CEC_USER_PAUSE] = HID_KEY_F12,
    [CEC_USER_REWIND] = HID_KEY_F12,
    [CEC_USER_FAST_FWD] = HID_KEY_F12,
    [CEC_USER_SUB_PICTURE] = HID_KEY_L,
    0x00};

void cec_config_set_default(cec_config_t *config) {
  if (config == NULL) {
    return;
  }
  config->edid_delay_ms = default_edid_delay_ms;
  config->physical_address = default_physical_addr;
  config->led_enabled = CEC_LED_DEFAULT_STATE;
  config->logical_address = default_logical_addr;
  config->device_type = default_device_type;
  config->osd_name[0] = '\0';
#if KEYMAP_DEFAULT_KODI
  config->keymap_type = CEC_CONFIG_KEYMAP_KODI;
#elif KEYMAP_DEFAULT_MISTER
  config->keymap_type = CEC_CONFIG_KEYMAP_MISTER;
#else
#error "Unknown default keymap."
#endif
}

void cec_config_set_keymap(cec_config_t *config) {
  if (config == NULL) {
    return;
  }

  const uint8_t *default_keymap = NULL;

  switch (config->keymap_type) {
    case CEC_CONFIG_KEYMAP_CUSTOM:
      break;
    case CEC_CONFIG_KEYMAP_KODI:
      default_keymap = &default_kodi_user_keymap[0];
      break;
    case CEC_CONFIG_KEYMAP_MISTER:
      default_keymap = &default_mister_user_keymap[0];
      break;
    default:
      return;
  }

  // set only the keys, keynames are finalised in cec_config_complete()
  for (size_t i = 0; i < CEC_USER_CONTROL_COUNT; i++) {
    config->keymap[i].key = default_keymap[i];
  }
}

void cec_config_set_user_keymap(cec_config_t *config, uint8_t cec, uint8_t hid) {
  config->keymap_type = CEC_CONFIG_KEYMAP_CUSTOM;
  config->keymap[cec].key = hid;
  config->keymap[cec].name = (hid != 0x00) ? cec_user_control_name[cec] : NULL;
}

void cec_config_complete(cec_config_t *config) {
  for (size_t i = 0; i < CEC_USER_CONTROL_COUNT; i++) {
    // Clear stale names of unmapped keys, e.g. after switching keymaps.
    config->keymap[i].name = (config->keymap[i].key != 0x00) ? cec_user_control_name[i] : NULL;
  }
}

void cec_config_init(void) {
  nvs_load_config(&global_cfg);
}

/**
 * Read-only, lock-free access to the global configuration.
 *
 * Reading through the returned const pointer is race free because:
 *  - cec_config_commit() is the sole writer, running in the CDC task at the
 *    lowest priority (below every reader). It only runs while all readers
 *    are blocked, so it never preempts a reader mid multi-word read.
 *  - It suspends the scheduler around the memcpy, so no reader starts a read
 *    until the whole config is replaced.
 *  - No ISR reads the config, so scheduler suspend is enough.
 *  - Single core only: other SMP readers could see a partial write.
 */
const cec_config_t *cec_config_get(void) {
  return &global_cfg;
}

void cec_config_commit(const cec_config_t *config) {
  // No ISR reads the configuration, so suspending the scheduler is enough.
  vTaskSuspendAll();
  memcpy(&global_cfg, config, sizeof(global_cfg));
  (void)xTaskResumeAll();
}
