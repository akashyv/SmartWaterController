#include "relaymanager.h"
#include "config.h"

#include <Arduino.h>

RelayManager relayManager;

bool RelayManager::begin()
{
    pinMode(RELAY_MUNICIPAL_PIN, OUTPUT);
    pinMode(RELAY_MAIN_PUMP_PIN, OUTPUT);
    pinMode(RELAY_BACKUP_PUMP_PIN, OUTPUT);
    pinMode(RELAY_SPARE_PIN, OUTPUT);

    allOff();

    return true;
}

void RelayManager::allOff()
{
    digitalWrite(
        RELAY_MUNICIPAL_PIN,
        RELAY_OFF);

    digitalWrite(
        RELAY_MAIN_PUMP_PIN,
        RELAY_OFF);

    digitalWrite(
        RELAY_BACKUP_PUMP_PIN,
        RELAY_OFF);

    digitalWrite(
        RELAY_SPARE_PIN,
        RELAY_OFF);

    municipalState = false;
    mainPumpState = false;
    backupPumpState = false;
    spareState = false;
}

void RelayManager::municipalOn()
{
    digitalWrite(
        RELAY_MUNICIPAL_PIN,
        RELAY_ON);

    municipalState = true;
}

void RelayManager::municipalOff()
{
    digitalWrite(
        RELAY_MUNICIPAL_PIN,
        RELAY_OFF);

    municipalState = false;
}

void RelayManager::mainPumpOn()
{
    digitalWrite(
        RELAY_MAIN_PUMP_PIN,
        RELAY_ON);

    mainPumpState = true;
}

void RelayManager::mainPumpOff()
{
    digitalWrite(
        RELAY_MAIN_PUMP_PIN,
        RELAY_OFF);

    mainPumpState = false;
}

void RelayManager::backupPumpOn()
{
    digitalWrite(
        RELAY_BACKUP_PUMP_PIN,
        RELAY_ON);

    backupPumpState = true;
}

void RelayManager::backupPumpOff()
{
    digitalWrite(
        RELAY_BACKUP_PUMP_PIN,
        RELAY_OFF);

    backupPumpState = false;
}

void RelayManager::spareOn()
{
    digitalWrite(
        RELAY_SPARE_PIN,
        RELAY_ON);

    spareState = true;
}

void RelayManager::spareOff()
{
    digitalWrite(
        RELAY_SPARE_PIN,
        RELAY_OFF);

    spareState = false;
}

//==================================================
// Relay state getters
//==================================================

bool RelayManager::isMunicipalOn() const
{
    return municipalState;
}

bool RelayManager::isMainPumpOn() const
{
    return mainPumpState;
}

bool RelayManager::isBackupPumpOn() const
{
    return backupPumpState;
}

bool RelayManager::isSpareOn() const
{
    return spareState;
}