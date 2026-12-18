#ifndef CONTROLLER_H
#define CONTROLLER_H

#include <Arduino.h>
#include "types.h"

class Controller
{
public:
    bool begin();
    void update();

    void resetForAuto();

    // Call once when the power-on probe check completes. The
    // probes have just been confirmed steady, so the very next
    // update() may start the pump without START_CONFIRM_MS.
    void skipNextStartConfirmation();

    bool isFillingOH() const;
    bool isOHTimeoutLocked() const;
    bool isUGRefillRequired() const;

    // Clears the OH runtime lock, including the saved copy.
    bool clearOHTimeoutLock();

private:
    bool fillingOH = false;

    // Start confirmation
    bool startPending = false;
    unsigned long startConditionSince = 0;
    bool skipStartConfirmation = false;

    // Full-tank stop confirmation
    bool stopPending = false;
    unsigned long stopConditionSince = 0;

    // Maximum OH pump runtime
    unsigned long ohPumpStartTime = 0;
    bool ohTimeoutLocked = false;

    // Once UG becomes empty, it must reach FULL
    // before the OH pump is allowed to restart.
    bool ugRefillRequired = false;

    void startOHFilling();
    void stopOHFilling(const char *reason);
    void lockOHRuntimeTimeout();
};

extern Controller controller;

#endif