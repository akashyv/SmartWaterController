#include <Arduino.h>
#include <Preferences.h>

#include "settingsmanager.h"
#include "config.h"

SettingsManager settingsManager;

namespace
{
    constexpr char PREFERENCES_NAMESPACE[] =
        "waterctrl";

    constexpr char KEY_INITIALIZED[] =
        "initialized";

    constexpr char KEY_VERSION[] =
        "version";

    constexpr char KEY_COUNT[] =
        "schedCount";

    constexpr char KEY_SCHEDULES[] =
        "schedules";

    // Runtime-limit storage keys
    constexpr char KEY_OH_RUNTIME[] =
        "ohRunMin";

    constexpr char KEY_MUNICIPAL_RUNTIME[] =
        "munRunMin";

    // AUTO start delay storage key
    constexpr char KEY_AUTO_DELAY[] =
        "autoDelayS";

    // Probe time storage key
    constexpr char KEY_PROBE_TIME[] =
        "probeTimeS";

    // OH runtime lock storage key
    constexpr char KEY_OH_LOCK[] =
        "ohLock";

    constexpr uint8_t SETTINGS_VERSION = 1;

    constexpr uint16_t DEFAULT_OH_RUNTIME_MINUTES =
        90;

    constexpr uint16_t
        DEFAULT_MUNICIPAL_RUNTIME_MINUTES = 90;

    constexpr uint16_t MIN_RUNTIME_MINUTES = 5;
    constexpr uint16_t MAX_RUNTIME_MINUTES = 180;
}

//==================================================
// Initialization
//==================================================

bool SettingsManager::begin()
{

    //--------------------------------------------------
    // Load municipal schedules
    //--------------------------------------------------

    if (!loadSchedules())
    {
        Serial.println(
            "No saved schedules found.");

        scheduleCount = 0;

        for (
            uint8_t i = 0;
            i <
                MAX_SAVED_MUNICIPAL_SCHEDULES;
            i++)
        {
            schedules[i] =
            {
                0,
                0,
                0,
                0,
                false
            };
        }

        if (!saveSchedules())
        {
            Serial.println(
                "ERROR: Could not initialize "
                "empty settings.");

            return false;
        }

        Serial.println(
            "Empty schedule list created.");

        Serial.println(
            "User must add a schedule.");
    }

    //--------------------------------------------------
    // Load runtime limits
    //--------------------------------------------------

    if (!loadRuntimeLimits())
    {
        Serial.println(
            "No valid runtime limits found.");

        ohRuntimeMinutes =
            DEFAULT_OH_RUNTIME_MINUTES;

        municipalRuntimeMinutes =
            DEFAULT_MUNICIPAL_RUNTIME_MINUTES;

        if (!saveRuntimeLimits())
        {
            Serial.println(
                "ERROR: Could not initialize "
                "runtime limits.");

            return false;
        }

        Serial.println(
            "Default runtime limits created.");
    }

    loadAutoStartDelay();
    loadProbeTime();


    return true;
}

//==================================================
// Schedule loading
//==================================================

bool SettingsManager::loadSchedules()
{
    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            true))
    {
        Serial.println(
            "Could not open Preferences.");

        return false;
    }

    const bool initialized =
        preferences.getBool(
            KEY_INITIALIZED,
            false);

    const uint8_t savedVersion =
        preferences.getUChar(
            KEY_VERSION,
            0);

    if (
        !initialized ||
        savedVersion != SETTINGS_VERSION)
    {
        preferences.end();
        return false;
    }

    const uint8_t savedCount =
        preferences.getUChar(
            KEY_COUNT,
            0);

    if (
        savedCount >
        MAX_SAVED_MUNICIPAL_SCHEDULES)
    {
        preferences.end();
        return false;
    }

    const size_t expectedSize =
        sizeof(MunicipalSchedule) *
        MAX_SAVED_MUNICIPAL_SCHEDULES;

    const size_t storedSize =
        preferences.getBytesLength(
            KEY_SCHEDULES);

    if (storedSize != expectedSize)
    {
        preferences.end();
        return false;
    }

    const size_t loadedSize =
        preferences.getBytes(
            KEY_SCHEDULES,
            schedules,
            expectedSize);

    preferences.end();

    if (loadedSize != expectedSize)
    {
        return false;
    }

    // Keep every valid schedule. A power cut while a schedule
    // was being deleted can leave one empty entry behind, and
    // that must not erase the others.
    scheduleCount = 0;

    for (
        uint8_t i = 0;
        i < savedCount;
        i++)
    {
        if (isScheduleValid(schedules[i]))
        {
            schedules[scheduleCount] =
                schedules[i];

            scheduleCount++;
        }
        else
        {
            Serial.print(
                "Skipped invalid saved schedule: ");

            Serial.println(i + 1);
        }
    }

    return true;
}

void SettingsManager::restoreSavedSchedules()
{
    if (!loadSchedules())
    {
        Serial.println(
            "ERROR: Could not reload schedules.");
    }
}

//==================================================
// Schedule saving
//==================================================

bool SettingsManager::saveSchedules()
{
    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            false))
    {
        Serial.println(
            "ERROR: Could not open Preferences.");

        return false;
    }

    const size_t expectedSize =
        sizeof(MunicipalSchedule) *
        MAX_SAVED_MUNICIPAL_SCHEDULES;

    const size_t savedSize =
        preferences.putBytes(
            KEY_SCHEDULES,
            schedules,
            expectedSize);

    // Never store a new count next to an old list.
    if (savedSize != expectedSize)
    {
        preferences.end();

        Serial.println(
            "ERROR: Schedule save failed.");

        return false;
    }

    const size_t countSaved =
        preferences.putUChar(
            KEY_COUNT,
            scheduleCount);

    const size_t versionSaved =
        preferences.putUChar(
            KEY_VERSION,
            SETTINGS_VERSION);

    const size_t initializedSaved =
        preferences.putBool(
            KEY_INITIALIZED,
            true);

    preferences.end();

    const bool success =
        savedSize == expectedSize &&
        countSaved > 0 &&
        versionSaved > 0 &&
        initializedSaved > 0;

    if (success)
    {
        Serial.println(
            "Schedules saved to Preferences.");
    }
    else
    {
        Serial.println(
            "ERROR: Schedule save failed.");
    }

    return success;
}

//==================================================
// Runtime-limit loading
//==================================================

bool SettingsManager::loadRuntimeLimits()
{
    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            true))
    {
        Serial.println(
            "Could not open Preferences "
            "for runtime limits.");

        return false;
    }

    const uint16_t savedOHRuntime =
        preferences.getUShort(
            KEY_OH_RUNTIME,
            0);

    const uint16_t savedMunicipalRuntime =
        preferences.getUShort(
            KEY_MUNICIPAL_RUNTIME,
            0);

    preferences.end();

    if (
        savedOHRuntime <
            MIN_RUNTIME_MINUTES ||
        savedOHRuntime >
            MAX_RUNTIME_MINUTES)
    {
        return false;
    }

    if (
        savedMunicipalRuntime <
            MIN_RUNTIME_MINUTES ||
        savedMunicipalRuntime >
            MAX_RUNTIME_MINUTES)
    {
        return false;
    }

    ohRuntimeMinutes =
        savedOHRuntime;

    municipalRuntimeMinutes =
        savedMunicipalRuntime;

    return true;
}

//==================================================
// Runtime-limit saving
//==================================================

bool SettingsManager::saveRuntimeLimits()
{
    if (
        ohRuntimeMinutes <
            MIN_RUNTIME_MINUTES ||
        ohRuntimeMinutes >
            MAX_RUNTIME_MINUTES)
    {
        return false;
    }

    if (
        municipalRuntimeMinutes <
            MIN_RUNTIME_MINUTES ||
        municipalRuntimeMinutes >
            MAX_RUNTIME_MINUTES)
    {
        return false;
    }

    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            false))
    {
        Serial.println(
            "ERROR: Could not open Preferences "
            "for runtime limits.");

        return false;
    }

    const size_t ohSaved =
        preferences.putUShort(
            KEY_OH_RUNTIME,
            ohRuntimeMinutes);

    const size_t municipalSaved =
        preferences.putUShort(
            KEY_MUNICIPAL_RUNTIME,
            municipalRuntimeMinutes);

    preferences.end();

    const bool success =
        ohSaved > 0 &&
        municipalSaved > 0;

    if (success)
    {
        Serial.println(
            "Runtime limits saved to Preferences.");

        Serial.print(
            "OH runtime: ");

        Serial.print(ohRuntimeMinutes);
        Serial.println(" minutes");

        Serial.print(
            "Municipal runtime: ");

        Serial.print(municipalRuntimeMinutes);
        Serial.println(" minutes");
    }
    else
    {
        Serial.println(
            "ERROR: Runtime-limit save failed.");
    }

    return success;
}

//==================================================
// AUTO start delay
//==================================================

void SettingsManager::loadAutoStartDelay()
{
    autoStartDelaySeconds =
        DEFAULT_AUTO_START_DELAY_S;

    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            true))
    {
        return;
    }

    // Keeps the default if nothing valid is stored.
    setAutoStartDelaySeconds(
        preferences.getUShort(
            KEY_AUTO_DELAY,
            DEFAULT_AUTO_START_DELAY_S));

    preferences.end();
}

uint16_t
SettingsManager::getAutoStartDelaySeconds() const
{
    return autoStartDelaySeconds;
}

bool SettingsManager::setAutoStartDelaySeconds(
    uint16_t seconds)
{
    if (
        seconds < MIN_AUTO_START_DELAY_S ||
        seconds > MAX_AUTO_START_DELAY_S)
    {
        return false;
    }

    autoStartDelaySeconds = seconds;

    return true;
}

bool SettingsManager::saveAutoStartDelay()
{
    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            false))
    {
        Serial.println(
            "ERROR: Could not open Preferences "
            "for AUTO start delay.");

        return false;
    }

    const size_t saved =
        preferences.putUShort(
            KEY_AUTO_DELAY,
            autoStartDelaySeconds);

    preferences.end();

    return saved > 0;
}

//==================================================
// Probe time
//==================================================

void SettingsManager::loadProbeTime()
{
    probeTimeSeconds =
        DEFAULT_PROBE_TIME_S;

    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            true))
    {
        return;
    }

    // Keeps the default if nothing valid is stored.
    setProbeTimeSeconds(
        preferences.getUShort(
            KEY_PROBE_TIME,
            DEFAULT_PROBE_TIME_S));

    preferences.end();
}

uint16_t
SettingsManager::getProbeTimeSeconds() const
{
    return probeTimeSeconds;
}

bool SettingsManager::setProbeTimeSeconds(
    uint16_t seconds)
{
    if (
        seconds < MIN_PROBE_TIME_S ||
        seconds > MAX_PROBE_TIME_S)
    {
        return false;
    }

    probeTimeSeconds = seconds;

    return true;
}

bool SettingsManager::saveProbeTime()
{
    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            false))
    {
        Serial.println(
            "ERROR: Could not open Preferences "
            "for probe time.");

        return false;
    }

    const size_t saved =
        preferences.putUShort(
            KEY_PROBE_TIME,
            probeTimeSeconds);

    preferences.end();

    return saved > 0;
}

//==================================================
// OH runtime lock
//==================================================

bool SettingsManager::loadOHTimeoutLock() const
{
    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            true))
    {
        return false;
    }

    const bool locked =
        preferences.getBool(
            KEY_OH_LOCK,
            false);

    preferences.end();

    return locked;
}

bool SettingsManager::saveOHTimeoutLock(
    bool locked)
{
    Preferences preferences;

    if (!preferences.begin(
            PREFERENCES_NAMESPACE,
            false))
    {
        Serial.println(
            "ERROR: Could not open Preferences "
            "for OH lock.");

        return false;
    }

    const size_t saved =
        preferences.putBool(
            KEY_OH_LOCK,
            locked);

    preferences.end();

    if (saved == 0)
    {
        Serial.println(
            "ERROR: OH lock save failed.");
    }

    return saved > 0;
}

//==================================================
// Runtime-limit getters
//==================================================

uint16_t
SettingsManager::getOHRuntimeMinutes() const
{
    return ohRuntimeMinutes;
}

uint16_t
SettingsManager::
    getMunicipalRuntimeMinutes() const
{
    return municipalRuntimeMinutes;
}

//==================================================
// Runtime-limit setters
//==================================================

bool SettingsManager::setOHRuntimeMinutes(
    uint16_t minutes)
{
    if (
        minutes < MIN_RUNTIME_MINUTES ||
        minutes > MAX_RUNTIME_MINUTES)
    {
        return false;
    }

    ohRuntimeMinutes = minutes;
    return true;
}

bool SettingsManager::
    setMunicipalRuntimeMinutes(
        uint16_t minutes)
{
    if (
        minutes < MIN_RUNTIME_MINUTES ||
        minutes > MAX_RUNTIME_MINUTES)
    {
        return false;
    }

    municipalRuntimeMinutes = minutes;
    return true;
}

//==================================================
// Schedule access
//==================================================

uint8_t SettingsManager::
    getScheduleCount() const
{
    return scheduleCount;
}

const MunicipalSchedule &
SettingsManager::getSchedule(
    uint8_t index) const
{
    static const MunicipalSchedule
        invalidSchedule =
    {
        0,
        0,
        0,
        0,
        false
    };

    if (index >= scheduleCount)
    {
        return invalidSchedule;
    }

    return schedules[index];
}

//==================================================
// Schedule modification
//==================================================

bool SettingsManager::setSchedule(
    uint8_t index,
    const MunicipalSchedule &schedule)
{
    if (index >= scheduleCount)
    {
        return false;
    }

    if (!isScheduleValid(schedule))
    {
        return false;
    }

    schedules[index] = schedule;
    return true;
}

bool SettingsManager::addSchedule(
    const MunicipalSchedule &schedule)
{
    if (
        scheduleCount >=
        MAX_SAVED_MUNICIPAL_SCHEDULES)
    {
        Serial.println(
            "Cannot add schedule: list full.");

        return false;
    }

    if (!isScheduleValid(schedule))
    {
        Serial.println(
            "Cannot add invalid schedule.");

        return false;
    }

    schedules[scheduleCount] = schedule;
    scheduleCount++;

    return true;
}

bool SettingsManager::deleteSchedule(
    uint8_t index)
{
    if (index >= scheduleCount)
    {
        return false;
    }

    for (
        uint8_t i = index;
        i + 1 < scheduleCount;
        i++)
    {
        schedules[i] =
            schedules[i + 1];
    }

    scheduleCount--;

    schedules[scheduleCount] =
    {
        0,
        0,
        0,
        0,
        false
    };

    return true;
}

//==================================================
// Schedule validation
//==================================================

bool SettingsManager::isScheduleValid(
    const MunicipalSchedule &schedule) const
{
    if (
        schedule.startHour > 23 ||
        schedule.stopHour > 23)
    {
        return false;
    }

    if (
        schedule.startMinute > 59 ||
        schedule.stopMinute > 59)
    {
        return false;
    }

    if (
        schedule.startHour ==
            schedule.stopHour &&
        schedule.startMinute ==
            schedule.stopMinute)
    {
        return false;
    }

    return true;
}

//==================================================
// Serial diagnostics
//==================================================

void SettingsManager::printSchedules() const
{
    Serial.print(
        "Saved schedule count: ");

    Serial.println(scheduleCount);

    for (
        uint8_t i = 0;
        i < scheduleCount;
        i++)
    {
        const MunicipalSchedule &schedule =
            schedules[i];

        Serial.print("Schedule ");
        Serial.print(i + 1);
        Serial.print(": ");

        Serial.printf(
            "%02u:%02u to %02u:%02u",
            schedule.startHour,
            schedule.startMinute,
            schedule.stopHour,
            schedule.stopMinute);

        Serial.print(" | ");

        Serial.println(
            schedule.enabled
                ? "ENABLED"
                : "DISABLED");
    }
}