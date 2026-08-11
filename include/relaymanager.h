#ifndef RELAYMANAGER_H
#define RELAYMANAGER_H

class RelayManager
{
public:
    bool begin();

    void allOff();

    void municipalOn();
    void municipalOff();

    void mainPumpOn();
    void mainPumpOff();

    void backupPumpOn();
    void backupPumpOff();

    void spareOn();
    void spareOff();

    // Relay status getters
    bool isMunicipalOn() const;
    bool isMainPumpOn() const;
    bool isBackupPumpOn() const;
    bool isSpareOn() const;

private:
    bool municipalState = false;
    bool mainPumpState = false;
    bool backupPumpState = false;
    bool spareState = false;
};

extern RelayManager relayManager;

#endif