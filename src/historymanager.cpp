#include <Arduino.h>
#include <Preferences.h>

#include "historymanager.h"
#include "controller.h"
#include "municipalcontroller.h"
#include "relaymanager.h"
#include "rtcmanager.h"
#include "sensors.h"

HistoryManager historyManager;

namespace
{
    constexpr char HISTORY_NAMESPACE[] =
        "waterhist";

    // One entry per motor, so the logs never mix.
    const char *const KEY_RECORDS[PUMP_COUNT] =
    {
        "ugRuns",
        "munRuns"
    };

    // Ignore relay clicks shorter than this.
    constexpr unsigned long MIN_RUN_MS = 3000;

    // A run is first saved after this long, so repeated
    // restarts cannot fill the history or wear the flash.
    constexpr unsigned long FIRST_SAVE_MS = 10000;

    // While running, save the time so far this often. After a
    // power cut, the saved time is at most this much short.
    constexpr unsigned long SAVE_INTERVAL_MS =
        5UL * 60UL * 1000UL;
}

void HistoryManager::begin()
{
    load(PumpId::MOTOR);
    load(PumpId::MUNICIPAL);
}

void HistoryManager::load(
    PumpId pump)
{
    const uint8_t id =
        static_cast<uint8_t>(pump);

    Log &log = logs[id];

    log.count = 0;

    Preferences preferences;

    // Fails harmlessly until the first run has been saved.
    if (!preferences.begin(
            HISTORY_NAMESPACE,
            true))
    {
        return;
    }

    const size_t storedSize =
        preferences.getBytesLength(
            KEY_RECORDS[id]);

    if (
        storedSize > 0 &&
        storedSize <= sizeof(log.records) &&
        storedSize % sizeof(RunRecord) == 0 &&
        preferences.getBytes(
            KEY_RECORDS[id],
            log.records,
            storedSize) == storedSize)
    {
        log.count = storedSize / sizeof(RunRecord);
    }

    preferences.end();

    // A run still marked as running was cut off by a power
    // cut or a restart.
    for (uint8_t i = 0; i < log.count; i++)
    {
        if (
            log.records[i].reason ==
            StopReason::RUNNING)
        {
            log.records[i].reason =
                StopReason::POWER_CUT;
        }
    }
}

void HistoryManager::save(
    PumpId pump)
{
    const uint8_t id =
        static_cast<uint8_t>(pump);

    const Log &log = logs[id];

    Preferences preferences;

    if (!preferences.begin(
            HISTORY_NAMESPACE,
            false))
    {
        Serial.println(
            "ERROR: Could not open run history.");
        return;
    }

    const size_t size =
        log.count * sizeof(RunRecord);

    if (
        preferences.putBytes(
            KEY_RECORDS[id],
            log.records,
            size) != size)
    {
        Serial.println(
            "ERROR: Run history save failed.");
    }

    preferences.end();
}

void HistoryManager::update(
    bool manualMode)
{
    updatePump(
        PumpId::MOTOR,
        relayManager.isMainPumpOn(),
        manualMode);

    updatePump(
        PumpId::MUNICIPAL,
        relayManager.isMunicipalOn(),
        manualMode);

    previousManualMode = manualMode;
}

void HistoryManager::updatePump(
    PumpId pump,
    bool relayOn,
    bool manualMode)
{
    Watch &watch =
        logs[static_cast<uint8_t>(pump)].watch;

    const unsigned long now = millis();

    if (relayOn && !watch.active)
    {
        watch.active = true;
        watch.stored = false;
        watch.startTime =
            rtcManager.now().unixtime();
        watch.startMillis = now;
        watch.startedInManual =
            manualMode ? 1 : 0;
        return;
    }

    if (!watch.active)
    {
        return;
    }

    const unsigned long elapsed =
        now - watch.startMillis;

    if (!relayOn)
    {
        if (elapsed >= MIN_RUN_MS)
        {
            storeRun(
                pump,
                findStopReason(
                    pump,
                    manualMode));
        }

        watch.active = false;
        return;
    }

    const bool saveDue =
        watch.stored
            ? now - watch.lastSaveMillis >=
                  SAVE_INTERVAL_MS
            : elapsed >= FIRST_SAVE_MS;

    if (saveDue)
    {
        storeRun(
            pump,
            StopReason::RUNNING);
    }
}

StopReason HistoryManager::findStopReason(
    PumpId pump,
    bool manualMode) const
{
    if (manualMode || previousManualMode)
    {
        return StopReason::MODE_CHANGE;
    }

    const TankState ohState =
        sensors.getOHState();

    const TankState ugState =
        sensors.getUGState();

    if (pump == PumpId::MOTOR)
    {
        if (controller.isOHTimeoutLocked())
        {
            return StopReason::TIME_LIMIT;
        }

        if (
            ohState == TankState::FAULT ||
            ugState == TankState::FAULT)
        {
            return StopReason::SENSOR_FAULT;
        }

        if (ugState == TankState::EMPTY)
        {
            return StopReason::UG_EMPTY;
        }

        return
            ohState == TankState::FULL
                ? StopReason::TANK_FULL
                : StopReason::OTHER;
    }

    if (municipalController.isRuntimeLocked())
    {
        return StopReason::TIME_LIMIT;
    }

    if (
        municipalController.isFaultLocked() ||
        ugState == TankState::FAULT)
    {
        return StopReason::SENSOR_FAULT;
    }

    if (ugState == TankState::FULL)
    {
        return StopReason::TANK_FULL;
    }

    return
        municipalController
                .getActiveScheduleIndex() < 0
            ? StopReason::SCHEDULE_END
            : StopReason::OTHER;
}

void HistoryManager::storeRun(
    PumpId pump,
    StopReason reason)
{
    Log &log =
        logs[static_cast<uint8_t>(pump)];

    Watch &watch = log.watch;

    const unsigned long now = millis();

    // A run that is already in the log is always the newest
    // entry for its motor. Otherwise make room at the front,
    // and let the oldest run drop off the end.
    if (!watch.stored)
    {
        if (log.count < MAX_HISTORY_RECORDS)
        {
            log.count++;
        }

        for (
            uint8_t i = log.count - 1;
            i > 0;
            i--)
        {
            log.records[i] = log.records[i - 1];
        }
    }

    log.records[0] =
    {
        watch.startTime,
        static_cast<uint32_t>(
            (now - watch.startMillis) / 1000UL),
        reason,
        watch.startedInManual,
        {0, 0}
    };

    watch.stored = true;
    watch.lastSaveMillis = now;

    save(pump);
}

uint32_t HistoryManager::getRunningSeconds(
    PumpId pump) const
{
    const Watch &watch =
        logs[static_cast<uint8_t>(pump)].watch;

    return
        watch.active
            ? (millis() - watch.startMillis) / 1000UL
            : 0;
}

bool HistoryManager::clear(
    PumpId pump)
{
    const uint8_t id =
        static_cast<uint8_t>(pump);

    Preferences preferences;

    if (!preferences.begin(
            HISTORY_NAMESPACE,
            false))
    {
        return false;
    }

    // Nothing saved yet also counts as cleared.
    const bool cleared =
        preferences.getBytesLength(
            KEY_RECORDS[id]) == 0 ||
        preferences.remove(
            KEY_RECORDS[id]);

    preferences.end();

    if (!cleared)
    {
        return false;
    }

    logs[id].count = 0;
    logs[id].watch.stored = false;

    return true;
}

uint8_t HistoryManager::getCount(
    PumpId pump) const
{
    return logs[static_cast<uint8_t>(pump)].count;
}

RunRecord HistoryManager::getRecord(
    PumpId pump,
    uint8_t index) const
{
    const Log &log =
        logs[static_cast<uint8_t>(pump)];

    if (index >= log.count)
    {
        return {
            0,
            0,
            StopReason::OTHER,
            0,
            {0, 0}
        };
    }

    RunRecord record = log.records[index];

    if (record.reason == StopReason::RUNNING)
    {
        record.durationSeconds =
            (millis() - log.watch.startMillis) /
            1000UL;
    }

    return record;
}
