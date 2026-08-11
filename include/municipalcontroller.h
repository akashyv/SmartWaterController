#ifndef MUNICIPAL_CONTROLLER_H
#define MUNICIPAL_CONTROLLER_H

#include <Arduino.h>

class MunicipalController
{
public:
    bool begin();
    void update();

    void resetForAuto();

    bool isRunning() const;
    int8_t getActiveScheduleIndex() const;

    bool isRuntimeLocked() const;
    bool isFaultLocked() const;

private:
    bool running = false;

    // -1 means no schedule is currently active
    int8_t activeScheduleIndex = -1;

    bool stoppedBecauseUGFull = false;
    bool runtimeLockedForCurrentWindow = false;
    bool faultLockedForCurrentWindow = false;

    unsigned long pumpStartTime = 0;

    int8_t findActiveSchedule(
        uint8_t hour,
        uint8_t minute) const;

    bool isInsideSchedule(
        uint8_t scheduleIndex,
        uint8_t hour,
        uint8_t minute) const;

    void resetWindowLocks();

    void startPump();
    void stopPump(const char *reason);
};

extern MunicipalController municipalController;

#endif