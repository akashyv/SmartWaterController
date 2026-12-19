#ifndef SETTINGS_MANAGER_H
#define SETTINGS_MANAGER_H

#include <Arduino.h>
#include "config.h"

constexpr uint8_t
    MAX_SAVED_MUNICIPAL_SCHEDULES = 6;

class SettingsManager
{
public:
    bool begin();

    uint8_t getScheduleCount() const;

    const MunicipalSchedule &getSchedule(
        uint8_t index) const;

    bool setSchedule(
        uint8_t index,
        const MunicipalSchedule &schedule);

    bool addSchedule(
        const MunicipalSchedule &schedule);

    bool deleteSchedule(
        uint8_t index);

    bool saveSchedules();

    // Goes back to the saved list after a failed change
    void restoreSavedSchedules();

    void printSchedules() const;

    uint16_t getOHRuntimeMinutes() const;

    uint16_t getMunicipalRuntimeMinutes() const;

    bool setOHRuntimeMinutes(
        uint16_t minutes);

    bool setMunicipalRuntimeMinutes(
        uint16_t minutes);

    bool saveRuntimeLimits();

    // Wait after power returns, before AUTO may start a pump
    uint16_t getAutoStartDelaySeconds() const;

    bool setAutoStartDelaySeconds(
        uint16_t seconds);

    bool saveAutoStartDelay();

    // How long a probe must be steady before it counts
    uint16_t getProbeTimeSeconds() const;

    bool setProbeTimeSeconds(
        uint16_t seconds);

    bool saveProbeTime();

    // OH runtime lock: kept across power cuts and resets
    bool loadOHTimeoutLock() const;

    bool saveOHTimeoutLock(
        bool locked);

private:
    MunicipalSchedule schedules[
        MAX_SAVED_MUNICIPAL_SCHEDULES];

    uint8_t scheduleCount = 0;

    uint16_t ohRuntimeMinutes = 90;

    uint16_t municipalRuntimeMinutes = 90;

    uint16_t autoStartDelaySeconds =
        DEFAULT_AUTO_START_DELAY_S;

    uint16_t probeTimeSeconds =
        DEFAULT_PROBE_TIME_S;

    bool loadSchedules();

    bool loadRuntimeLimits();
    void loadAutoStartDelay();
    void loadProbeTime();

    bool isScheduleValid(
        const MunicipalSchedule &schedule) const;
};

extern SettingsManager settingsManager;

#endif