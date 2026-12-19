#ifndef DISPLAY_H
#define DISPLAY_H

#include <Arduino.h>
#include <RTClib.h>

#include "config.h"

class Display
{
public:
    bool begin();

    void showSplash();

    void showHome(
        const DateTime &now);

    void showManualMode(
        const DateTime &now);

    void showMainMenu(
        uint8_t selectedItem,
        bool manualMode);

    void showMenuPage(
        const char *title,
        const char *line1,
        const char *line2 = nullptr,
        const char *line3 = nullptr);

    void showScheduleList(
        uint8_t selectedItem);

    void showScheduleActions(
        const MunicipalSchedule &schedule,
        uint8_t scheduleIndex,
        uint8_t selectedAction);

    void showScheduleDeleteConfirmation(
        const MunicipalSchedule &schedule,
        bool deleteSelected);

    void showScheduleEditor(
        const MunicipalSchedule &schedule,
        uint8_t editorStep,
        bool editingExisting);

    void showScheduleSaveConfirmation(
        const MunicipalSchedule &schedule,
        bool saveSelected);

    void showScheduleMessage(
        const char *message);

    void showDiagnosticsMenu(
        uint8_t selectedItem);

    void showTankDiagnostics();

    void showRelayDiagnostics();

    void showLockDiagnostics(
        bool manualMode);

    void showLockClearConfirmation(
        bool clearSelected);

    void showRTCDiagnostics(
        const DateTime &now);

    void showOperatingMode(
        bool manualMode);

    void showSettingsMenu(
        uint8_t selectedItem);

    void showDateTimeEditor(
        uint16_t year,
        uint8_t month,
        uint8_t day,
        uint8_t hour,
        uint8_t minute,
        uint8_t selectedField);

    void showDateTimeSaveConfirmation(
        uint16_t year,
        uint8_t month,
        uint8_t day,
        uint8_t hour,
        uint8_t minute,
        bool saveSelected);

    void showRuntimeLimitsMenu(
        uint8_t selectedItem,
        uint16_t ohRuntimeMinutes,
        uint16_t municipalRuntimeMinutes,
        uint16_t autoStartDelaySeconds,
        uint16_t probeTimeSeconds);

    void showRuntimeLimitEditor(
        const char *title,
        uint16_t value,
        const char *caption = "Maximum runtime",
        const char *unit = " min");

    void showRuntimeLimitSaveConfirmation(
        const char *title,
        uint16_t value,
        bool saveSelected,
        const char *unit = " minutes");

    void showFirmwareInfo(
        uint8_t scheduleCount,
        bool manualMode);
};

extern Display oled;

#endif