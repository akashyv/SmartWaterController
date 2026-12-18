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

    constexpr char KEY_RECORDS[] =
        "runs";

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
    count = 0;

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
            KEY_RECORDS);

    if (
        storedSize > 0 &&
        storedSize <= sizeof(records) &&
        storedSize % sizeof(RunRecord) == 0 &&
        preferences.getBytes(
            KEY_RECORDS,
            records,
            storedSize) == storedSize)
    {
        count = storedSize / sizeof(RunRecord);
    }

    preferences.end();

    // A run still marked as running was cut off by a power
    // cut or a restart.
    for (uint8_t i = 0; i < count; i++)
    {
        if (records[i].reason == StopReason::RUNNING)
        {
            records[i].reason =
                StopReason::POWER_CUT;
        }
    }
}

void HistoryManager::save()
{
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
        count * sizeof(RunRecord);

    if (
        preferences.putBytes(
            KEY_RECORDS,
            records,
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
        watches[static_cast<uint8_t>(pump)];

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
    Watch &watch =
        watches[static_cast<uint8_t>(pump)];

    int8_t position = -1;

    if (watch.stored)
    {
        // Only one run per pump can be in progress.
        for (uint8_t i = 0; i < count; i++)
        {
            if (
                records[i].pump == pump &&
                records[i].reason ==
                    StopReason::RUNNING)
            {
                position = i;
                break;
            }
        }
    }

    if (position < 0)
    {
        // Newest first. The oldest run drops off the end.
        if (count < MAX_HISTORY_RECORDS)
        {
            count++;
        }

        for (uint8_t i = count - 1; i > 0; i--)
        {
            records[i] = records[i - 1];
        }

        position = 0;
    }

    const unsigned long now = millis();

    records[position] =
    {
        watch.startTime,
        static_cast<uint32_t>(
            (now - watch.startMillis) / 1000UL),
        pump,
        reason,
        watch.startedInManual,
        0
    };

    watch.stored = true;
    watch.lastSaveMillis = now;

    save();
}

uint8_t HistoryManager::getCount() const
{
    return count;
}

RunRecord HistoryManager::getRecord(
    uint8_t index) const
{
    if (index >= count)
    {
        return {
            0,
            0,
            PumpId::MOTOR,
            StopReason::OTHER,
            0,
            0
        };
    }

    RunRecord record = records[index];

    if (record.reason == StopReason::RUNNING)
    {
        record.durationSeconds =
            (millis() -
             watches[static_cast<uint8_t>(
                         record.pump)]
                 .startMillis) /
            1000UL;
    }

    return record;
}
