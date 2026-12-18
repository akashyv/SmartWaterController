#ifndef SENSORS_H
#define SENSORS_H

#include <Arduino.h>
#include "types.h"

class Sensors
{
public:

    bool begin();

    void update();

    // False after power-on until every probe has held a
    // steady reading for SENSOR_DEBOUNCE_MS.
    bool isReady() const;

    TankState getOHState();
    TankState getUGState();

    bool isOHFull();
    bool isOHEmpty();

    bool isUGFull();
    bool isUGEmpty();

    bool hasOHFault();
    bool hasUGFault();

    bool isOHTopWet() const;
    bool isOHMiddleWet() const;
    bool isUGTopWet() const;
    bool isUGMiddleWet() const;

private:

    struct Probe
    {
        uint8_t pin;

        bool rawState;
        bool stableState;

        unsigned long lastChangeTime;

        // Set once the first steady reading is confirmed
        bool confirmed = false;
    };

    Probe ohTop;
    Probe ohMiddle;

    Probe ugTop;
    Probe ugMiddle;

    TankState ohState = TankState::EMPTY;
    TankState ugState = TankState::EMPTY;

    TankState lastReportedOHState;
    TankState lastReportedUGState;

    bool reportingInitialized = false;

    unsigned long lastUpdateTime = 0;

    // Probe power is on only while a reading is taken.
    bool probesPowered = false;
    unsigned long readingStartTime = 0;

    void setProbePower(bool on);

    // True while any probe still has to prove its reading.
    bool isCheckingChange() const;

    void updateProbe(
        Probe &probe,
        unsigned long readingTime);
};

extern Sensors sensors;

#endif