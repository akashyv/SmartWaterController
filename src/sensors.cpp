#include "sensors.h"
#include "config.h"
#include "settingsmanager.h"

Sensors sensors;

static TankState calculateTankState(bool top, bool middle)
{
    if (!top && !middle)
        return TankState::EMPTY;

    if (!top && middle)
        return TankState::NORMAL;

    if (top && middle)
        return TankState::FULL;

    return TankState::FAULT;
}

static const char *tankStateName(TankState state)
{
    switch (state)
    {
        case TankState::EMPTY:
            return "EMPTY";

        case TankState::NORMAL:
            return "NORMAL";

        case TankState::FULL:
            return "FULL";

        case TankState::FAULT:
            return "FAULT";

        default:
            return "UNKNOWN";
    }
}

static void printSensorFaultDetails(const char *tankName)
{
    Serial.println();
    Serial.println("================================");
    Serial.println("SENSOR FAULT DETECTED");

    Serial.print("Tank        : ");
    Serial.println(tankName);

    Serial.println("Top sensor  : WET");
    Serial.println("Middle sensor: DRY");

    Serial.println();
    Serial.println("Reason:");
    Serial.println(
        "Water cannot normally reach the TOP sensor "
        "while the MIDDLE sensor is dry.");

    Serial.println();
    Serial.println("Possible causes:");

    Serial.print("1. ");
    Serial.print(tankName);
    Serial.println(" MIDDLE sensor wire is loose or disconnected.");

    Serial.print("2. ");
    Serial.print(tankName);
    Serial.println(" MIDDLE probe is dirty or corroded.");

    Serial.print("3. ");
    Serial.print(tankName);
    Serial.println(" TOP sensor wire is shorted to GND.");

    Serial.println(
        "4. Moisture or water is falsely activating "
        "the TOP sensor.");

    Serial.println(
        "5. TOP and MIDDLE sensor wires may be swapped.");

    Serial.println();
    Serial.println("Pump operation has been stopped for safety.");
    Serial.println("================================");
    Serial.println();
}

void Sensors::updateProbe(Probe &probe)
{
    bool reading = (digitalRead(probe.pin) == LOW);

    // Raw reading changed?
    if (reading != probe.rawState)
    {
        probe.rawState = reading;
        probe.lastChangeTime = millis();
    }

    // Has the reading been stable long enough?
    if (
        (millis() - probe.lastChangeTime) >=
        settingsManager.getProbeTimeSeconds() * 1000UL)
    {
        probe.confirmed = true;

        if (probe.stableState != probe.rawState)
        {
            probe.stableState = probe.rawState;

            // Future logging can go here
        }
    }
}

bool Sensors::begin()
{
    ohTop.pin = OH_TOP_PIN;
    ohMiddle.pin = OH_MIDDLE_PIN;

    ugTop.pin = UG_TOP_PIN;
    ugMiddle.pin = UG_MIDDLE_PIN;

    pinMode(ohTop.pin, INPUT_PULLUP);
    pinMode(ohMiddle.pin, INPUT_PULLUP);

    pinMode(ugTop.pin, INPUT_PULLUP);
    pinMode(ugMiddle.pin, INPUT_PULLUP);

    ohTop.rawState = digitalRead(ohTop.pin) == LOW;
    ohTop.stableState = ohTop.rawState;
    ohTop.lastChangeTime = millis();

    ohMiddle.rawState = digitalRead(ohMiddle.pin) == LOW;
    ohMiddle.stableState = ohMiddle.rawState;
    ohMiddle.lastChangeTime = millis();

    ugTop.rawState = digitalRead(ugTop.pin) == LOW;
    ugTop.stableState = ugTop.rawState;
    ugTop.lastChangeTime = millis();

    ugMiddle.rawState = digitalRead(ugMiddle.pin) == LOW;
    ugMiddle.stableState = ugMiddle.rawState;
    ugMiddle.lastChangeTime = millis();

    return true;
}

void Sensors::update()
{
    // The power-on check needs continuous readings. If the
    // probes were not read for a while, such as during
    // start-up, begin the check again.
    const unsigned long now = millis();

    const bool readingGap =
        now - lastUpdateTime > 500;

    lastUpdateTime = now;

    if (!isReady() && readingGap)
    {
        ohTop.lastChangeTime = now;
        ohMiddle.lastChangeTime = now;
        ugTop.lastChangeTime = now;
        ugMiddle.lastChangeTime = now;
    }

    // Update and debounce all probes.
    updateProbe(ohTop);
    updateProbe(ohMiddle);
    updateProbe(ugTop);
    updateProbe(ugMiddle);

    // Read debounced probe states.
    const bool ohTopWet = ohTop.stableState;
    const bool ohMiddleWet = ohMiddle.stableState;

    const bool ugTopWet = ugTop.stableState;
    const bool ugMiddleWet = ugMiddle.stableState;

    // Calculate current tank states.
    ohState = calculateTankState(
        ohTopWet,
        ohMiddleWet);

    ugState = calculateTankState(
        ugTopWet,
        ugMiddleWet);

    //==================================================
    // Initial sensor report
    //==================================================

    if (!reportingInitialized)
{
    lastReportedOHState = ohState;
    lastReportedUGState = ugState;
    reportingInitialized = true;

    if (ohState == TankState::FAULT)
    {
        printSensorFaultDetails("OH TANK");
    }

    if (ugState == TankState::FAULT)
    {
        printSensorFaultDetails("UG TANK");
    }

    return;
}

    //==================================================
    // OH tank state change
    //==================================================

    if (ohState != lastReportedOHState)
    {
        const TankState previousState =
            lastReportedOHState;

        Serial.print("OH tank: ");
        Serial.print(tankStateName(previousState));
        Serial.print(" -> ");
        Serial.println(tankStateName(ohState));

        lastReportedOHState = ohState;

        if (ohState == TankState::FAULT)
        {
            printSensorFaultDetails("OH TANK");
        }
        else if (previousState == TankState::FAULT)
        {
            Serial.println();
            Serial.println(
                "OH TANK SENSOR FAULT CLEARED");

            Serial.print("Current OH tank state: ");
            Serial.println(tankStateName(ohState));
            Serial.println();
        }
    }

    //==================================================
    // UG tank state change
    //==================================================

    if (ugState != lastReportedUGState)
    {
        const TankState previousState =
            lastReportedUGState;

        Serial.print("UG tank: ");
        Serial.print(tankStateName(previousState));
        Serial.print(" -> ");
        Serial.println(tankStateName(ugState));

        lastReportedUGState = ugState;

        if (ugState == TankState::FAULT)
        {
            printSensorFaultDetails("UG TANK");
        }
        else if (previousState == TankState::FAULT)
        {
            Serial.println();
            Serial.println(
                "UG TANK SENSOR FAULT CLEARED");

            Serial.print("Current UG tank state: ");
            Serial.println(tankStateName(ugState));
            Serial.println();
        }
    }
}

bool Sensors::isReady() const
{
    return
        ohTop.confirmed &&
        ohMiddle.confirmed &&
        ugTop.confirmed &&
        ugMiddle.confirmed;
}

TankState Sensors::getOHState()
{
    return ohState;
}

TankState Sensors::getUGState()
{
    return ugState;
}

bool Sensors::isOHFull()
{
    return (ohState == TankState::FULL);
}

bool Sensors::isOHEmpty()
{
    return (ohState == TankState::EMPTY);
}

bool Sensors::isUGFull()
{
    return (ugState == TankState::FULL);
}

bool Sensors::isUGEmpty()
{
    return (ugState == TankState::EMPTY);
}

bool Sensors::hasOHFault()
{
    return (ohState == TankState::FAULT);
}

bool Sensors::hasUGFault()
{
    return (ugState == TankState::FAULT);
}

bool Sensors::isOHTopWet() const
{
    return ohTop.stableState;
}

bool Sensors::isOHMiddleWet() const
{
    return ohMiddle.stableState;
}

bool Sensors::isUGTopWet() const
{
    return ugTop.stableState;
}

bool Sensors::isUGMiddleWet() const
{
    return ugMiddle.stableState;
}