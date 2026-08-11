#ifndef RTCMANAGER_H
#define RTCMANAGER_H

#include <RTClib.h>

class RTCManager
{
public:
    bool begin();

    void update();

    DateTime now();

    void setDateTime(
        const DateTime &dateTime);

private:
    RTC_DS3231 rtc;
};

extern RTCManager rtcManager;

#endif