#include <Arduino.h>

#include "controller.h"
#include "relaymanager.h"
#include "sensors.h"
#include "config.h"
#include "types.h"
#include "settingsmanager.h"

Controller controller;

static uint32_t getOHRuntimeLimitMs()
{
    return
        static_cast<uint32_t>(
            settingsManager.getOHRuntimeMinutes()) *
        60UL *
        1000UL;
}

bool Controller::begin()
{
    fillingOH = false;

    startPending = false;
    startConditionSince = 0;

    stopPending = false;
    stopConditionSince = 0;

    ohPumpStartTime = 0;

    // The runtime lock survives power cuts and resets.
    ohTimeoutLocked =
        settingsManager.loadOHTimeoutLock();

    if (ohTimeoutLocked)
    {
        Serial.println(
            "OH RUNTIME LOCK restored - OH pump blocked in AUTO");
    }

    // Recovery-only behaviour:
    // At normal startup, UG NORMAL or FULL is acceptable.
    ugRefillRequired = false;

    relayManager.mainPumpOff();
    relayManager.backupPumpOff();
    return true;
}

void Controller::resetForAuto()
{
    // MANUAL mode may have changed the physical relay outputs
    // while the automatic controller was paused.
    // Re-arm the temporary operating state so AUTO evaluates
    // the current tank conditions from a clean state.

    fillingOH = false;

    startPending = false;
    startConditionSince = 0;

    stopPending = false;
    stopConditionSince = 0;

    ohPumpStartTime = 0;

    // Important:
    // Do NOT clear ohTimeoutLocked.
    // Do NOT clear ugRefillRequired.
    // These are safety states and must survive mode changes.

    relayManager.mainPumpOff();
    relayManager.backupPumpOff();

    Serial.println(
        "OH controller re-armed for AUTO mode");
}

void Controller::skipNextStartConfirmation()
{
    skipStartConfirmation = true;
}

void Controller::update()
{
    const unsigned long now = millis();

    // Applies to this one update only, whatever it decides.
    const bool startImmediately =
        skipStartConfirmation;

    skipStartConfirmation = false;

    const TankState ohState = sensors.getOHState();
    const TankState ugState = sensors.getUGState();

    //==================================================
    // Latched OH runtime fault
    //==================================================

    if (ohTimeoutLocked)
    {
        relayManager.mainPumpOff();
        relayManager.backupPumpOff();

        fillingOH = false;
        startPending = false;
        stopPending = false;

        return;
    }

    //==================================================
    // Immediate sensor-fault protection
    //==================================================

    if (ohState == TankState::FAULT)
    {
        startPending = false;
        stopPending = false;

        if (fillingOH)
        {
            stopOHFilling(
                "OH SENSOR INVALID - TOP WET, MIDDLE DRY");
        }
        else
        {
            relayManager.mainPumpOff();
            relayManager.backupPumpOff();
        }

        return;
    }

    if (ugState == TankState::FAULT)
    {
        startPending = false;
        stopPending = false;

        if (fillingOH)
        {
            stopOHFilling(
                "UG SENSOR INVALID - TOP WET, MIDDLE DRY");
        }
        else
        {
            relayManager.mainPumpOff();
            relayManager.backupPumpOff();
        }

        return;
    }

    //==================================================
    // UG empty: immediate stop and refill lock
    //==================================================

    if (ugState == TankState::EMPTY)
    {
        startPending = false;
        stopPending = false;

        if (!ugRefillRequired)
        {
            ugRefillRequired = true;

            Serial.println();
            Serial.println("==============================");
            Serial.println("UG REFILL REQUIRED");
            Serial.println("UG middle sensor is DRY.");
            Serial.println("OH pump restart is blocked.");
            Serial.println(
                "UG must reach the TOP sensor before restart.");
            Serial.println("==============================");
            Serial.println();
        }

        if (fillingOH)
        {
            stopOHFilling(
                "UG TANK EMPTY - REFILL TO TOP REQUIRED");
        }
        else
        {
            relayManager.mainPumpOff();
            relayManager.backupPumpOff();
        }

        return;
    }

    //==================================================
    // Clear UG refill lock only when UG becomes FULL
    //==================================================

    if (ugRefillRequired)
    {
        if (ugState == TankState::FULL)
        {
            ugRefillRequired = false;

            Serial.println();
            Serial.println("==============================");
            Serial.println("UG REFILL COMPLETE");
            Serial.println("UG top and middle sensors are WET.");
            Serial.println("OH pump operation is permitted again.");
            Serial.println("==============================");
            Serial.println();
        }
        else
        {
            // UG is NORMAL, but it has not yet reached
            // the top sensor. Keep the pump blocked.
            relayManager.mainPumpOff();
            relayManager.backupPumpOff();

            fillingOH = false;
            startPending = false;
            stopPending = false;

            return;
        }
    }

    //==================================================
    // Pump currently OFF
    //==================================================

    if (!fillingOH)
    {
        stopPending = false;

        const bool ugWaterAvailable =
            ugState == TankState::NORMAL ||
            ugState == TankState::FULL;

        const bool startCondition =
            ohState == TankState::EMPTY &&
            ugWaterAvailable &&
            !ugRefillRequired;

        if (startCondition)
        {
            if (startImmediately)
            {
                startOHFilling();
            }
            else if (!startPending)
            {
                startPending = true;
                startConditionSince = now;

                Serial.println(
                    "OH empty and UG water available - "
                    "start confirmation begun");
            }
            else if (
                now - startConditionSince >= START_CONFIRM_MS)
            {
                startPending = false;
                startOHFilling();
            }
        }
        else
        {
            startPending = false;
        }

        return;
    }

    //==================================================
    // Pump currently ON
    //==================================================

    startPending = false;

    // Maximum runtime protection
    const uint32_t ohRuntimeLimitMs =
    getOHRuntimeLimitMs();

if (
    now - ohPumpStartTime >=
    ohRuntimeLimitMs)
{
    lockOHRuntimeTimeout();
    return;
}

    // Continue running while OH is EMPTY or NORMAL.
    // Stop only when OH FULL is confirmed.
    if (ohState == TankState::FULL)
    {
        if (!stopPending)
        {
            stopPending = true;
            stopConditionSince = now;

            Serial.println(
                "OH full detected - stop confirmation begun");
        }
        else if (
            now - stopConditionSince >= STOP_CONFIRM_MS)
        {
            stopPending = false;
            stopOHFilling("OH TANK FULL");
        }
    }
    else
    {
        stopPending = false;
    }
}

void Controller::startOHFilling()
{
    fillingOH = true;

    startPending = false;
    stopPending = false;

    ohPumpStartTime = millis();

    relayManager.mainPumpOn();
    relayManager.backupPumpOn();

    Serial.println();
    Serial.println("==============================");
    Serial.println("OH FILLING STARTED");
    Serial.println("Main pump relay   : ON");
    Serial.println("Backup pump relay : ON");

    Serial.print("Maximum runtime   : ");
Serial.print(
    settingsManager
        .getOHRuntimeMinutes());
Serial.println(" minutes");

    Serial.println("==============================");
    Serial.println();
}

void Controller::stopOHFilling(const char *reason)
{
    fillingOH = false;

    startPending = false;
    stopPending = false;
    ohPumpStartTime = 0;

    relayManager.mainPumpOff();
    relayManager.backupPumpOff();

    Serial.println();
    Serial.println("==============================");
    Serial.println("OH FILLING STOPPED");

    Serial.print("Reason: ");
    Serial.println(reason);

    Serial.println("Main pump relay   : OFF");
    Serial.println("Backup pump relay : OFF");

    if (ugRefillRequired)
    {
        Serial.println("UG refill lock    : ACTIVE");
        Serial.println(
            "UG must reach FULL before restart.");
    }

    Serial.println("==============================");
    Serial.println();
}

void Controller::lockOHRuntimeTimeout()
{
    fillingOH = false;

    startPending = false;
    stopPending = false;
    ohPumpStartTime = 0;

    ohTimeoutLocked = true;

    relayManager.mainPumpOff();
    relayManager.backupPumpOff();

    Serial.println();
    Serial.println("================================");
    Serial.println("CRITICAL FAULT: OH PUMP TIMEOUT");
    Serial.println("================================");

    Serial.print("Maximum runtime reached: ");
Serial.print(
    settingsManager
        .getOHRuntimeMinutes());
Serial.println(" minutes");

    Serial.println();
    Serial.println("Main pump relay   : OFF");
    Serial.println("Backup pump relay : OFF");
    Serial.println("Controller status : LOCKED");

    // Relays are already OFF before the lock is stored.
    settingsManager.saveOHTimeoutLock(true);

    Serial.println();
    Serial.println("The OH tank did not reach the");
    Serial.println("TOP sensor within the allowed time.");

    Serial.println();
    Serial.println("Possible causes:");
    Serial.println(
        "1. OH top sensor or wire is disconnected.");
    Serial.println(
        "2. OH top probe is dirty or corroded.");
    Serial.println(
        "3. Pump is not moving enough water.");
    Serial.println(
        "4. Pump intake may not be receiving water,");
    Serial.println(
        "   even though the UG sensor indicates water.");
    Serial.println(
        "5. Pipe is blocked, leaking, or disconnected.");
    Serial.println(
        "6. Relay is ON but the pump is not operating.");
    Serial.println(
        "7. Maximum runtime setting is too short.");

    Serial.println();
    Serial.println("ACTION REQUIRED:");
    Serial.println("Switch off pump power.");
    Serial.println("Inspect the pump, pipes and sensors.");
    Serial.println("Correct the problem before restarting.");
    Serial.println("A reset or power cut does NOT clear this lock.");
    Serial.println("Clear it from: Diagnostics > System Locks.");
    Serial.println("================================");
    Serial.println();
}

bool Controller::clearOHTimeoutLock()
{
    // Keep the lock if the saved copy cannot be cleared,
    // otherwise it would return after the next restart.
    if (!settingsManager.saveOHTimeoutLock(false))
    {
        return false;
    }

    ohTimeoutLocked = false;

    Serial.println(
        "OH runtime lock cleared by user.");

    return true;
}

bool Controller::isFillingOH() const
{
    return fillingOH;
}

bool Controller::isOHTimeoutLocked() const
{
    return ohTimeoutLocked;
}

bool Controller::isUGRefillRequired() const
{
    return ugRefillRequired;
}