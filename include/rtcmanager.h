#ifndef RTCMANAGER_H
#define RTCMANAGER_H

#include <RTClib.h>

class RTCManager
{
public:
    bool begin();

    // Re-checks every few seconds that the clock can be
    // trusted.
    void update();

    // False when the clock stopped (its battery is dead,
    // loose or missing and the power went off) or shows an
    // impossible date. Setting the time makes it true.
    bool isTimeValid() const;

    // False while the clock module does not answer at all.
    // It is looked for again every few seconds.
    bool isFound() const;

    DateTime now();

    void setDateTime(
        const DateTime &dateTime);

private:
    RTC_DS3231 rtc;

    bool timeValid = false;
    bool found = false;

    // One bad answer may only be noise on the wires.
    uint8_t badChecks = 0;

    unsigned long lastCheckTime = 0;

    bool answers();
    bool readTimeValid();
};

extern RTCManager rtcManager;

#endif