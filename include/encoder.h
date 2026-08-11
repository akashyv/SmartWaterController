#ifndef ENCODER_H
#define ENCODER_H

#include <Arduino.h>

class EncoderManager
{
public:
    bool begin();
    void update();

    int8_t getDirection();
    bool wasButtonPressed();

private:
    int lastCLKState = HIGH;

    unsigned long lastRotationTime = 0;
    unsigned long lastButtonChangeTime = 0;

    bool lastButtonReading = HIGH;
    bool stableButtonState = HIGH;

    int8_t pendingDirection = 0;
    bool buttonPressedEvent = false;
};

extern EncoderManager encoderManager;

#endif