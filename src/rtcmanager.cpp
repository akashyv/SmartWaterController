#include <Arduino.h>

#include "rtcmanager.h"

RTCManager rtcManager;

constexpr unsigned long CLOCK_CHECK_INTERVAL_MS = 5000;
constexpr uint8_t BAD_CHECKS_NEEDED = 2;

// The clock chip remembers that it stopped until the time
// is set again.
bool RTCManager::readTimeValid()
{
    if (rtc.lostPower())
    {
        return false;
    }

    const uint16_t year = rtc.now().year();

    return year >= 2024 && year <= 2099;
}

bool RTCManager::isTimeValid() const
{
    return timeValid;
}

bool RTCManager::begin()
{
    if (!rtc.begin())
    {
        return false;
    }

    timeValid = readTimeValid() || readTimeValid();
    lastCheckTime = millis();

    if (!timeValid)
    {
        Serial.println();
        Serial.println("WARNING: RTC LOST POWER");
        Serial.println("Check the clock battery.");
        Serial.println("Date/time must be set manually.");
        Serial.println("Schedules are paused until then.");

        // Do not automatically use compilation time.
        // The Settings menu will set the correct time.
    }

    return true;
}

void RTCManager::update()
{
    if (
        millis() - lastCheckTime <
        CLOCK_CHECK_INTERVAL_MS)
    {
        return;
    }

    lastCheckTime = millis();

    if (readTimeValid())
    {
        badChecks = 0;

        if (!timeValid)
        {
            timeValid = true;
            Serial.println("Clock OK - schedules active");
        }

        return;
    }

    if (badChecks < BAD_CHECKS_NEEDED)
    {
        badChecks++;
    }

    if (timeValid && badChecks >= BAD_CHECKS_NEEDED)
    {
        timeValid = false;
        Serial.println(
            "WARNING: CLOCK NOT SET - schedules paused");
    }
}

DateTime RTCManager::now()
{
    return rtc.now();
}

void RTCManager::setDateTime(
    const DateTime &dateTime)
{
    rtc.adjust(dateTime);

    badChecks = 0;
    timeValid = readTimeValid();

    Serial.println();
    Serial.println("==============================");
    Serial.println("RTC DATE/TIME UPDATED");

    Serial.printf(
        "Time: %02u:%02u:%02u\n",
        dateTime.hour(),
        dateTime.minute(),
        dateTime.second());

    Serial.printf(
        "Date: %02u-%02u-%04u\n",
        dateTime.day(),
        dateTime.month(),
        dateTime.year());

    Serial.println("==============================");
    Serial.println();
}