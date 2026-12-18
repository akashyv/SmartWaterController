#ifndef HISTORY_MANAGER_H
#define HISTORY_MANAGER_H

#include <Arduino.h>

enum class PumpId : uint8_t
{
    MOTOR,
    MUNICIPAL
};

enum class StopReason : uint8_t
{
    OTHER,
    TANK_FULL,
    UG_EMPTY,
    TIME_LIMIT,
    SENSOR_FAULT,
    MODE_CHANGE,
    SCHEDULE_END,
    POWER_CUT,
    RUNNING
};

struct RunRecord
{
    // RTC date and time, in seconds since 1970
    uint32_t startTime;
    uint32_t durationSeconds;
    StopReason reason;
    uint8_t startedInManual;
    uint8_t reserved[2];
};

constexpr uint8_t PUMP_COUNT = 2;

// Kept separately for each motor
constexpr uint8_t MAX_HISTORY_RECORDS = 40;

// Only watches the relays. It never controls them.
class HistoryManager
{
public:
    void begin();

    // Call once per loop.
    void update(
        bool manualMode);

    uint8_t getCount(
        PumpId pump) const;

    // 0 is the newest run. A run in progress is included,
    // with its time so far.
    RunRecord getRecord(
        PumpId pump,
        uint8_t index) const;

    // How long the motor has been on. 0 when it is off.
    uint32_t getRunningSeconds(
        PumpId pump) const;

    // Erases one motor's log, including the saved copy. A run
    // in progress is added again on the next update.
    bool clear(
        PumpId pump);

private:
    struct Watch
    {
        bool active = false;
        bool stored = false;
        uint32_t startTime = 0;
        unsigned long startMillis = 0;
        unsigned long lastSaveMillis = 0;
        uint8_t startedInManual = 0;
    };

    struct Log
    {
        RunRecord records[MAX_HISTORY_RECORDS];
        uint8_t count = 0;
        Watch watch;
    };

    Log logs[PUMP_COUNT];

    bool previousManualMode = false;

    void updatePump(
        PumpId pump,
        bool relayOn,
        bool manualMode);

    StopReason findStopReason(
        PumpId pump,
        bool manualMode) const;

    void storeRun(
        PumpId pump,
        StopReason reason);

    void load(
        PumpId pump);

    void save(
        PumpId pump);
};

extern HistoryManager historyManager;

#endif
