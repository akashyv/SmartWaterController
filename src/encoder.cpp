#include <Arduino.h>

#include "encoder.h"
#include "config.h"

EncoderManager encoderManager;

bool EncoderManager::begin()
{
    pinMode(ENCODER_CLK_PIN, INPUT_PULLUP);
    pinMode(ENCODER_DT_PIN, INPUT_PULLUP);
    pinMode(ENCODER_SW_PIN, INPUT_PULLUP);

    lastCLKState = digitalRead(ENCODER_CLK_PIN);

    lastRotationTime = 0;
    lastButtonChangeTime = 0;

    lastButtonReading = digitalRead(ENCODER_SW_PIN);
    stableButtonState = lastButtonReading;

    pendingDirection = 0;
    buttonPressedEvent = false;

    return true;
}

void EncoderManager::update()
{
    const unsigned long now = millis();

    //==================================================
    // Rotation detection
    //==================================================

    const int currentCLKState =
        digitalRead(ENCODER_CLK_PIN);

    if (currentCLKState != lastCLKState)
    {
        if (
            currentCLKState == LOW &&
            now - lastRotationTime >= ENCODER_DEBOUNCE_MS)
        {
            lastRotationTime = now;

            const int dtState =
                digitalRead(ENCODER_DT_PIN);

            if (dtState != currentCLKState)
            {
                pendingDirection = 1;
            }
            else
            {
                pendingDirection = -1;
            }
        }

        lastCLKState = currentCLKState;
    }

    //==================================================
    // Push-button debounce
    //==================================================

    const bool buttonReading =
        digitalRead(ENCODER_SW_PIN);

    if (buttonReading != lastButtonReading)
    {
        lastButtonReading = buttonReading;
        lastButtonChangeTime = now;
    }

    if (
        now - lastButtonChangeTime >=
        ENCODER_BUTTON_DEBOUNCE_MS)
    {
        if (stableButtonState != lastButtonReading)
        {
            stableButtonState = lastButtonReading;

            if (stableButtonState == LOW)
            {
                buttonPressedEvent = true;
            }
        }
    }
}

int8_t EncoderManager::getDirection()
{
    const int8_t direction = pendingDirection;
    pendingDirection = 0;

    return direction;
}

bool EncoderManager::wasButtonPressed()
{
    const bool pressed = buttonPressedEvent;
    buttonPressedEvent = false;

    return pressed;
}