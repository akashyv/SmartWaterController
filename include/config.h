#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

//==================================================
// Firmware
//==================================================

#define FIRMWARE_VERSION "FW 0.1.0"

//==================================================
// AUTO / MANUAL Mode Switch
//==================================================

constexpr uint8_t AUTO_MANUAL_SWITCH_PIN = 23;

// Switch connected between GPIO23 and GND.
constexpr uint8_t MODE_AUTO_STATE = HIGH;
constexpr uint8_t MODE_MANUAL_STATE = LOW;

constexpr uint16_t MODE_SWITCH_DEBOUNCE_MS = 100;

// Delay before automatic control resumes.
constexpr uint16_t AUTO_RESUME_DELAY_MS = 1500;

//==================================================
// OLED Display
//==================================================

constexpr uint8_t OLED_WIDTH  = 128;
constexpr uint8_t OLED_HEIGHT = 64;

//==================================================
// I2C Bus
//==================================================

constexpr uint8_t I2C_SDA = 21;
constexpr uint8_t I2C_SCL = 22;

//==================================================
// Relay Pins
//==================================================

// Relay 1 - Municipal Supply Pump
constexpr uint8_t RELAY_MUNICIPAL_PIN = 16;

// Relay 2 - Main OH Pump
constexpr uint8_t RELAY_MAIN_PUMP_PIN = 17;

// Relay 3 - Backup OH Pump
constexpr uint8_t RELAY_BACKUP_PUMP_PIN = 18;

// Relay 4 - Spare
constexpr uint8_t RELAY_SPARE_PIN = 19;

//==================================================
// Relay Logic
//==================================================

constexpr bool RELAY_ACTIVE_LOW = false;

constexpr uint8_t RELAY_ON =
    RELAY_ACTIVE_LOW ? LOW : HIGH;

constexpr uint8_t RELAY_OFF =
    RELAY_ACTIVE_LOW ? HIGH : LOW;

//==================================================
// Sensor Pins
//==================================================

// Overhead Tank
constexpr uint8_t OH_TOP_PIN = 27;
constexpr uint8_t OH_MIDDLE_PIN = 26;

// Underground Tank
constexpr uint8_t UG_TOP_PIN = 14;
constexpr uint8_t UG_MIDDLE_PIN = 13;

//==================================================
// Controller Timing
//==================================================

// Keep 300 ms for bench testing.
// Change to around 3000 ms for final installation.
constexpr uint16_t SENSOR_DEBOUNCE_MS = 3000;

// The probes are powered only for a short reading, because
// constant current corrodes them in water.
// Time between the starts of two readings:
constexpr uint16_t PROBE_READ_INTERVAL_MS = 1000;

// Faster readings while a level change is being confirmed,
// so waves are not mistaken for a steady level:
constexpr uint16_t PROBE_CHECK_INTERVAL_MS = 200;

// Time the probes are powered before they are read, so the
// voltage on long wires can settle:
constexpr uint16_t PROBE_SETTLE_MS = 5;

// Water-level confirmation
constexpr uint32_t START_CONFIRM_MS = 1500;
constexpr uint32_t STOP_CONFIRM_MS  = 1500;

// Optional wait after power returns, before AUTO may start
// any pump. 0 = no extra wait. A longer wait stops a
// flickering supply from restarting the motor repeatedly.
// MANUAL is not affected.
// Adjustable from the OLED menu and the web page.
constexpr uint16_t DEFAULT_AUTO_START_DELAY_S = 0;
constexpr uint16_t MIN_AUTO_START_DELAY_S = 0;
constexpr uint16_t MAX_AUTO_START_DELAY_S = 120;

// Bench-test OH pump maximum runtime
constexpr uint32_t MAX_OH_PUMP_RUN_MS =
 90UL * 60UL * 1000UL;

//==================================================
// Rotary Encoder - KY-040
//==================================================

constexpr uint8_t ENCODER_CLK_PIN = 32;
constexpr uint8_t ENCODER_DT_PIN  = 33;
constexpr uint8_t ENCODER_SW_PIN  = 25;

constexpr uint16_t ENCODER_DEBOUNCE_MS = 5;

constexpr uint16_t ENCODER_BUTTON_DEBOUNCE_MS =
    50;

//==================================================
// Municipal Schedule Data Type
//==================================================

// No default schedules are stored here.
// User-created schedules will be saved in Preferences/NVS.
struct MunicipalSchedule
{
    uint8_t startHour;
    uint8_t startMinute;

    uint8_t stopHour;
    uint8_t stopMinute;

    bool enabled;
};

//==================================================
// Municipal Pump Timing
//==================================================

// 20 seconds for bench testing only.
constexpr uint32_t MAX_MUNICIPAL_RUN_MS =
    90UL * 60UL * 1000UL;

#endif