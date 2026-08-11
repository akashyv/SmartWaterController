#include <Arduino.h>

#include "rtcmanager.h"

RTCManager rtcManager;

bool RTCManager::begin()
{
    if (!rtc.begin())
    {
        return false;
    }

    if (rtc.lostPower())
    {
        Serial.println();
        Serial.println("WARNING: RTC LOST POWER");
        Serial.println("Date/time must be set manually.");

        // Do not automatically use compilation time.
        // The Settings menu will set the correct time.
    }

    return true;
}

void RTCManager::update()
{
    // Reserved for future features
}

DateTime RTCManager::now()
{
    return rtc.now();
}

void RTCManager::setDateTime(
    const DateTime &dateTime)
{
    rtc.adjust(dateTime);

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