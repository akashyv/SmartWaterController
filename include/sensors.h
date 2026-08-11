#ifndef SENSORS_H
#define SENSORS_H

#include <Arduino.h>
#include "types.h"

class Sensors
{
public:

    bool begin();

    void update();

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

    void updateProbe(Probe &probe);
};

extern Sensors sensors;

#endif