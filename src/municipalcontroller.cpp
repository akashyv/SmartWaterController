#include <Arduino.h>

#include "municipalcontroller.h"
#include "relaymanager.h"
#include "rtcmanager.h"
#include "sensors.h"
#include "settingsmanager.h"
#include "config.h"
#include "types.h"

MunicipalController municipalController;

static uint32_t getMunicipalRuntimeLimitMs()
{
    return
        static_cast<uint32_t>(
            settingsManager
                .getMunicipalRuntimeMinutes()) *
        60UL *
        1000UL;

         // BENCH TEST ONLY: 10-second municipal timeout
    //   return 15UL * 1000UL;
}

static const char *tankStateToText(TankState state)
{
    switch (state)
    {
        case TankState::EMPTY:
            return "EMPTY";

        case TankState::NORMAL:
            return "NORMAL";

        case TankState::FULL:
            return "FULL";

        case TankState::FAULT:
            return "FAULT";

        default:
            return "UNKNOWN";
    }
}

bool MunicipalController::begin()
{
    running = false;
    activeScheduleIndex = -1;

    stoppedBecauseUGFull = false;
    runtimeLockedForCurrentWindow = false;
    faultLockedForCurrentWindow = false;

    pumpStartTime = 0;

    relayManager.municipalOff();

    return true;
}

void MunicipalController::resetForAuto()
{
    // MANUAL mode may have changed the physical municipal
    // relay while this controller was paused.
    // Re-arm only the temporary running state.

    running = false;
    pumpStartTime = 0;

    // Important:
    // Keep activeScheduleIndex unchanged.
    // Keep all current-window safety locks unchanged:
    //
    // stoppedBecauseUGFull
    // runtimeLockedForCurrentWindow
    // faultLockedForCurrentWindow
    //
    // This prevents MANUAL -> AUTO from bypassing protection.

    relayManager.municipalOff();

    Serial.println(
        "Municipal controller re-armed for AUTO mode");
}

void MunicipalController::update()
{
    const DateTime currentTime =
        rtcManager.now();

    const TankState ugState =
        sensors.getUGState();

    // Without a trusted clock no schedule can be active.
    const int8_t detectedSchedule =
        rtcManager.isTimeValid()
            ? findActiveSchedule(
                  currentTime.hour(),
                  currentTime.minute())
            : -1;

    //==================================================
    // Active schedule changed
    //==================================================

    if (detectedSchedule != activeScheduleIndex)
    {
        // End previous schedule
        if (activeScheduleIndex >= 0)
        {
            if (running)
            {
                stopPump("SCHEDULE ENDED");
            }

            Serial.println();
            Serial.println("==============================");
            Serial.println("MUNICIPAL SCHEDULE ENDED");

            Serial.print("Schedule number: ");
            Serial.println(activeScheduleIndex + 1);

            Serial.printf(
                "Current time: %02u:%02u:%02u\n",
                currentTime.hour(),
                currentTime.minute(),
                currentTime.second());

            Serial.println("==============================");
            Serial.println();
        }

        activeScheduleIndex =
            detectedSchedule;

        resetWindowLocks();

        // Start new schedule
        if (activeScheduleIndex >= 0)
        {
            Serial.println();
            Serial.println("==============================");
            Serial.println("MUNICIPAL SCHEDULE STARTED");

            Serial.print("Schedule number: ");
            Serial.println(activeScheduleIndex + 1);

            Serial.printf(
                "Current time: %02u:%02u:%02u\n",
                currentTime.hour(),
                currentTime.minute(),
                currentTime.second());

            Serial.print("UG state: ");
            Serial.println(
                tankStateToText(ugState));

            Serial.println("==============================");
            Serial.println();
        }
    }

    //==================================================
    // No active schedule
    //==================================================

    if (activeScheduleIndex < 0)
    {
        if (running)
        {
            stopPump("OUTSIDE SCHEDULE");
        }
        else
        {
            relayManager.municipalOff();
        }

        return;
    }

    //==================================================
    // UG sensor fault
    //==================================================

    if (ugState == TankState::FAULT)
    {
        if (!faultLockedForCurrentWindow)
        {
            Serial.println();
            Serial.println("==============================");
            Serial.println("MUNICIPAL PUMP BLOCKED");
            Serial.println("Reason: UG SENSOR FAULT");
            Serial.println(
                "UG top is WET but middle is DRY.");
            Serial.println(
                "Pump blocked until next schedule.");
            Serial.println("==============================");
            Serial.println();
        }

        if (running)
        {
            stopPump(
                "UG SENSOR INVALID - TOP WET, MIDDLE DRY");
        }
        else
        {
            relayManager.municipalOff();
        }

        faultLockedForCurrentWindow = true;
        return;
    }

    //==================================================
    // Fault lock remains until schedule changes
    //==================================================

    if (faultLockedForCurrentWindow)
    {
        relayManager.municipalOff();
        return;
    }

    //==================================================
    // UG tank became FULL
    //==================================================

    if (ugState == TankState::FULL)
    {
        if (!stoppedBecauseUGFull)
        {
            Serial.println();
            Serial.println("==============================");
            Serial.println("UG TANK FULL");
            Serial.println(
                "Municipal pump will remain OFF.");
            Serial.println(
                "Restart requires UG to become EMPTY.");
            Serial.println("==============================");
            Serial.println();
        }

        if (running)
        {
            stopPump("UG TANK FULL");
        }
        else
        {
            relayManager.municipalOff();
        }

        stoppedBecauseUGFull = true;
        return;
    }

    //==================================================
    // Previously stopped because UG became FULL
    //==================================================

    if (stoppedBecauseUGFull)
    {
        if (ugState == TankState::EMPTY)
        {
            stoppedBecauseUGFull = false;

            Serial.println();
            Serial.println("==============================");
            Serial.println("UG TANK EMPTY");
            Serial.println(
                "Municipal restart is now permitted.");
            Serial.println("==============================");
            Serial.println();
        }
        else
        {
            // UG is NORMAL.
            // Wait until it becomes EMPTY.
            relayManager.municipalOff();
            return;
        }
    }

    //==================================================
    // Runtime lock remains until schedule changes
    //==================================================

    if (runtimeLockedForCurrentWindow)
    {
        relayManager.municipalOff();
        return;
    }

    //==================================================
    // Start municipal pump
    //==================================================

    if (!running)
    {
        startPump();
        return;
    }

    //==================================================
    // Maximum runtime protection
    //==================================================

    const uint32_t municipalRuntimeLimitMs =
    getMunicipalRuntimeLimitMs();

if (
    millis() - pumpStartTime >=
    municipalRuntimeLimitMs)
    {
        stopPump(
            "MAXIMUM MUNICIPAL RUNTIME REACHED");

        runtimeLockedForCurrentWindow = true;

        Serial.println();
        Serial.println("==============================");
        Serial.println("MUNICIPAL MAX TIMEOUT REACHED");

        Serial.print("Pump ran for: ");
Serial.print(
    settingsManager
        .getMunicipalRuntimeMinutes());
Serial.println(" minutes");

        Serial.println(
            "Pump locked until next schedule.");
        Serial.println("==============================");
        Serial.println();

        return;
    }
}

int8_t MunicipalController::findActiveSchedule(
    uint8_t hour,
    uint8_t minute) const
{
    const uint8_t scheduleCount =
        settingsManager.getScheduleCount();

    for (
        uint8_t i = 0;
        i < scheduleCount;
        i++)
    {
        const MunicipalSchedule &schedule =
            settingsManager.getSchedule(i);

        if (!schedule.enabled)
        {
            continue;
        }

        if (isInsideSchedule(i, hour, minute))
        {
            return static_cast<int8_t>(i);
        }
    }

    return -1;
}

bool MunicipalController::isInsideSchedule(
    uint8_t scheduleIndex,
    uint8_t hour,
    uint8_t minute) const
{
    const uint8_t scheduleCount =
        settingsManager.getScheduleCount();

    if (scheduleIndex >= scheduleCount)
    {
        return false;
    }

    const MunicipalSchedule &schedule =
        settingsManager.getSchedule(
            scheduleIndex);

    if (!schedule.enabled)
    {
        return false;
    }

    const uint16_t currentMinutes =
        static_cast<uint16_t>(hour) * 60U +
        static_cast<uint16_t>(minute);

    const uint16_t startMinutes =
        static_cast<uint16_t>(
            schedule.startHour) *
            60U +
        static_cast<uint16_t>(
            schedule.startMinute);

    const uint16_t stopMinutes =
        static_cast<uint16_t>(
            schedule.stopHour) *
            60U +
        static_cast<uint16_t>(
            schedule.stopMinute);

    // Normal same-day schedule
    if (startMinutes < stopMinutes)
    {
        return currentMinutes >= startMinutes &&
               currentMinutes < stopMinutes;
    }

    // Overnight schedule, such as 23:00 to 01:00
    if (startMinutes > stopMinutes)
    {
        return currentMinutes >= startMinutes ||
               currentMinutes < stopMinutes;
    }

    // Equal start and stop means invalid/disabled
    return false;
}

void MunicipalController::resetWindowLocks()
{
    stoppedBecauseUGFull = false;
    runtimeLockedForCurrentWindow = false;
    faultLockedForCurrentWindow = false;
}

void MunicipalController::startPump()
{
    running = true;
    pumpStartTime = millis();

    relayManager.municipalOn();

    Serial.println();
    Serial.println("==============================");
    Serial.println("MUNICIPAL PUMP STARTED");

    Serial.print("Schedule number: ");
    Serial.println(activeScheduleIndex + 1);

    Serial.println("Municipal relay: ON");

    Serial.print("Maximum runtime: ");
Serial.print(
    settingsManager
        .getMunicipalRuntimeMinutes());
Serial.println(" minutes");

    Serial.println("==============================");
    Serial.println();
}

void MunicipalController::stopPump(
    const char *reason)
{
    running = false;
    pumpStartTime = 0;

    relayManager.municipalOff();

    const DateTime currentTime =
        rtcManager.now();

    Serial.println();
    Serial.println("==============================");
    Serial.println("MUNICIPAL PUMP STOPPED");

    Serial.print("Reason: ");
    Serial.println(reason);

    Serial.printf(
        "Current time: %02u:%02u:%02u\n",
        currentTime.hour(),
        currentTime.minute(),
        currentTime.second());

    Serial.println("Municipal relay: OFF");
    Serial.println("==============================");
    Serial.println();
}

bool MunicipalController::isRunning() const
{
    return running;
}

int8_t MunicipalController::
    getActiveScheduleIndex() const
{
    return activeScheduleIndex;
}

bool MunicipalController::isRuntimeLocked() const
{
    return runtimeLockedForCurrentWindow;
}

bool MunicipalController::isFaultLocked() const
{
    return faultLockedForCurrentWindow;
}