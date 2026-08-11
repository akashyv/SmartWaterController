#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>

#include "display.h"
#include "rtcmanager.h"
#include "relaymanager.h"
#include "sensors.h"
#include "controller.h"
#include "encoder.h"
#include "municipalcontroller.h"
#include "settingsmanager.h"

//==================================================
// Wi-Fi diagnostics
//==================================================

static const char *WIFI_AP_NAME =
    "SmartWaterController";

static const char *WIFI_AP_PASSWORD =
    "its12345";

static WebServer diagnosticServer(80);

//==================================================
// UI screens
//==================================================

enum class UIScreen : uint8_t
{
    HOME,
    MAIN_MENU,
    SCHEDULE_LIST,
    SCHEDULE_ACTIONS,
    SCHEDULE_EDITOR,
    SCHEDULE_SAVE_CONFIRM,
    SCHEDULE_MESSAGE,
    OPERATING_MODE,
    SETTINGS_MENU,
    SETTINGS_DATETIME_EDITOR,
    SETTINGS_DATETIME_CONFIRM,
    SETTINGS_LIMITS_MENU,
    SETTINGS_LIMIT_EDITOR,
    SETTINGS_LIMIT_CONFIRM,
    SETTINGS_FIRMWARE,
    DIAGNOSTICS_MENU,
    DIAGNOSTICS_TANKS,
    DIAGNOSTICS_RELAYS,
    DIAGNOSTICS_LOCKS,
    DIAGNOSTICS_RTC
};

static UIScreen currentScreen =
    UIScreen::HOME;

static uint8_t selectedMainMenuItem = 0;
static uint8_t selectedScheduleItem = 0;
static uint8_t selectedScheduleIndex = 0;
static uint8_t selectedScheduleAction = 0;

static uint8_t scheduleEditorStep = 0;

static constexpr uint8_t
    MAIN_MENU_ITEM_COUNT = 5;

static constexpr uint8_t
    SCHEDULE_ACTION_COUNT = 4;

static MunicipalSchedule
    scheduleBeingEdited =
{
    6,
    0,
    6,
    30,
    true
};

static bool editingExistingSchedule = false;
static bool saveScheduleSelected = true;
static bool displayRefreshRequired = true;

static const char *scheduleMessage =
    "Operation complete";

static uint8_t selectedDiagnosticsItem = 0;

static constexpr uint8_t
    DIAGNOSTICS_ITEM_COUNT = 5;

static uint8_t selectedSettingsItem = 0;

static constexpr uint8_t
    SETTINGS_ITEM_COUNT = 4;

static uint8_t dateTimeEditorStep = 0;

static uint16_t editedYear = 2026;
static uint8_t editedMonth = 1;
static uint8_t editedDay = 1;
static uint8_t editedHour = 0;
static uint8_t editedMinute = 0;

static bool saveDateTimeSelected = true;

//==================================================
// Runtime-limit editor
//==================================================

static constexpr uint16_t MIN_RUNTIME_MINUTES = 5;
static constexpr uint16_t MAX_RUNTIME_MINUTES = 180;
static constexpr uint8_t RUNTIME_LIMIT_ITEM_COUNT = 3;

static uint8_t selectedRuntimeLimitItem = 0;
static uint8_t editedRuntimeType = 0;
static uint16_t editedRuntimeMinutes = 90;
static bool saveRuntimeLimitSelected = true;

//==================================================
// AUTO / MANUAL mode
//==================================================

static bool manualModeActive = false;

static bool lastModeSwitchReading = HIGH;
static bool stableModeSwitchState = HIGH;

static unsigned long modeSwitchChangeTime = 0;

static bool waitingForAutoResume = false;
static unsigned long autoResumeStartTime = 0;

static void updateOperatingMode()
{
    const unsigned long now = millis();

    const bool currentReading =
        digitalRead(AUTO_MANUAL_SWITCH_PIN);

    //--------------------------------------------------
    // Detect raw switch change
    //--------------------------------------------------

    if (currentReading != lastModeSwitchReading)
    {
        lastModeSwitchReading = currentReading;
        modeSwitchChangeTime = now;
    }

    //--------------------------------------------------
    // Accept state after debounce period
    //--------------------------------------------------

    if (
        now - modeSwitchChangeTime <
        MODE_SWITCH_DEBOUNCE_MS)
    {
        return;
    }

    if (
        stableModeSwitchState ==
        lastModeSwitchReading)
    {
        return;
    }

    stableModeSwitchState =
        lastModeSwitchReading;

    //--------------------------------------------------
    // Enter MANUAL mode
    //--------------------------------------------------

    if (
        stableModeSwitchState ==
        MODE_MANUAL_STATE)
    {
        manualModeActive = true;
        waitingForAutoResume = false;

        currentScreen = UIScreen::HOME;
        displayRefreshRequired = true;

        relayManager.municipalOn();
        relayManager.mainPumpOn();
        relayManager.backupPumpOn();

        Serial.println();
        Serial.println("==============================");
        Serial.println("MODE CHANGED: MANUAL");
        Serial.println("Automatic controllers paused");
        Serial.println("Municipal relay: ON");
        Serial.println("Main OH relay: ON");
        Serial.println("Backup relay: ON");
        Serial.println("Schedules: OFF");
        Serial.println("==============================");

        displayRefreshRequired = true;

        return;
    }

    //--------------------------------------------------
    // Return to AUTO mode
    //--------------------------------------------------

    manualModeActive = false;

    // Remove every manual relay command first.
    relayManager.allOff();

    waitingForAutoResume = true;
    autoResumeStartTime = now;

    // Return OLED to home/status screen.
    currentScreen = UIScreen::HOME;
    displayRefreshRequired = true;

    Serial.println();
    Serial.println("==============================");
    Serial.println("MODE CHANGED: AUTO");
    Serial.println("All relays switched OFF");
    Serial.println("Automatic control resuming...");
    Serial.println("==============================");
}

static const char *tankStateText(
    TankState state)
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

static void handleDiagnosticPage()
{
    const DateTime now = rtcManager.now();

    char timeText[16];
    snprintf(
        timeText,
        sizeof(timeText),
        "%02u:%02u:%02u",
        now.hour(),
        now.minute(),
        now.second());

    const TankState ohState =
        sensors.getOHState();

    const TankState ugState =
        sensors.getUGState();

    const bool sensorFault =
        ohState == TankState::FAULT ||
        ugState == TankState::FAULT;

    const bool ohRuntimeLock =
        controller.isOHTimeoutLocked();

    const bool ugRefillRequired =
        controller.isUGRefillRequired();

    const bool municipalRuntimeLock =
        municipalController.isRuntimeLocked();

    const bool municipalFaultLock =
        municipalController.isFaultLocked();

    const int8_t activeSchedule =
        municipalController.getActiveScheduleIndex();

    const bool anyLockOrFault =
        sensorFault ||
        ohRuntimeLock ||
        municipalRuntimeLock ||
        municipalFaultLock;

    String systemStatus;

    if (sensorFault)
    {
        systemStatus = "SENSOR FAULT";
    }
    else if (ohRuntimeLock)
    {
        systemStatus = "OH RUNTIME LOCK";
    }
    else if (municipalFaultLock)
    {
        systemStatus = "MUNICIPAL FAULT LOCK";
    }
    else if (municipalRuntimeLock)
    {
        systemStatus = "MUNICIPAL RUNTIME LOCK";
    }
    else
    {
        systemStatus = "SYSTEM OK";
    }

    String page;
    page.reserve(2600);

    page += F("<!DOCTYPE html><html><head>");
    page += F("<meta name='viewport' content='width=device-width,initial-scale=1'>");
    page += F("<meta http-equiv='refresh' content='2'>");
    page += F("<title>Smart Water Controller</title>");
    page += F("<style>body{font-family:Arial,sans-serif;max-width:520px;margin:30px auto;padding:0 18px;background:#f4f6f8;color:#222}.card{background:white;padding:18px;border-radius:12px;margin-bottom:14px;box-shadow:0 2px 8px #0001}h2{margin-top:0}.row{display:flex;justify-content:space-between;padding:7px 0;border-bottom:1px solid #eee}.row:last-child{border-bottom:0}.ok{font-weight:bold}.fault{font-weight:bold}</style>");
    page += F("</head><body>");

    page += F("<div class='card'><h2>Smart Water Controller</h2>");
    page += F("<div class='row'><span>Mode</span><b>");
    page += manualModeActive ? "MANUAL" : "AUTO";
    page += F("</b></div>");
    page += F("<div class='row'><span>RTC</span><b>");
    page += timeText;
    page += F("</b></div></div>");

    page += F("<div class='card'><h3>Tanks</h3>");
    page += F("<div class='row'><span>OH Tank</span><b>");
    page += tankStateText(ohState);
    page += F("</b></div>");
    page += F("<div class='row'><span>UG Tank</span><b>");
    page += tankStateText(ugState);
    page += F("</b></div></div>");

    page += F("<div class='card'><h3>Sensors</h3>");
    page += F("<div class='row'><span>OH Middle</span><b>");
    page += sensors.isOHMiddleWet() ? "WET" : "DRY";
    page += F("</b></div>");
    page += F("<div class='row'><span>OH Top</span><b>");
    page += sensors.isOHTopWet() ? "WET" : "DRY";
    page += F("</b></div>");
    page += F("<div class='row'><span>UG Middle</span><b>");
    page += sensors.isUGMiddleWet() ? "WET" : "DRY";
    page += F("</b></div>");
    page += F("<div class='row'><span>UG Top</span><b>");
    page += sensors.isUGTopWet() ? "WET" : "DRY";
    page += F("</b></div></div>");

    page += F("<div class='card'><h3>Relays</h3>");
    page += F("<div class='row'><span>Municipal</span><b>");
    page += relayManager.isMunicipalOn() ? "ON" : "OFF";
    page += F("</b></div>");
    page += F("<div class='row'><span>Main OH</span><b>");
    page += relayManager.isMainPumpOn() ? "ON" : "OFF";
    page += F("</b></div>");
    page += F("<div class='row'><span>Backup</span><b>");
    page += relayManager.isBackupPumpOn() ? "ON" : "OFF";
    page += F("</b></div></div>");

    page += F("<div class='card'><h3>Controller Status</h3>");
    page += F("<div class='row'><span>OH Filling</span><b>");
    page += controller.isFillingOH() ? "YES" : "NO";
    page += F("</b></div>");
    page += F("<div class='row'><span>OH Runtime Lock</span><b>");
    page += ohRuntimeLock ? "YES" : "NO";
    page += F("</b></div>");
    page += F("<div class='row'><span>UG Refill Required</span><b>");
    page += ugRefillRequired ? "YES" : "NO";
    page += F("</b></div>");
    page += F("<div class='row'><span>Municipal Running</span><b>");
    page += municipalController.isRunning() ? "YES" : "NO";
    page += F("</b></div>");
    page += F("<div class='row'><span>Active Schedule</span><b>");
    if (activeSchedule >= 0)
    {
        page += String(activeSchedule + 1);
    }
    else
    {
        page += "NONE";
    }
    page += F("</b></div>");
    page += F("<div class='row'><span>Municipal Runtime Lock</span><b>");
    page += municipalRuntimeLock ? "YES" : "NO";
    page += F("</b></div>");
    page += F("<div class='row'><span>Municipal Fault Lock</span><b>");
    page += municipalFaultLock ? "YES" : "NO";
    page += F("</b></div></div>");

    page += F("<div class='card'><div class='row'><span>System</span><b class='");
    page += anyLockOrFault ? "fault" : "ok";
    page += F("'>");
    page += systemStatus;
    page += F("</b></div></div>");

    page += F("</body></html>");

    diagnosticServer.send(
        200,
        "text/html",
        page);
}

static void startWifiDiagnostics()
{
    WiFi.mode(WIFI_AP);

    const bool started =
        WiFi.softAP(
            WIFI_AP_NAME,
            WIFI_AP_PASSWORD);

    if (!started)
    {
        Serial.println("WiFi diagnostics : FAILED");
        return;
    }

    diagnosticServer.on(
        "/",
        handleDiagnosticPage);

    diagnosticServer.begin();

    Serial.println("WiFi diagnostics : OK");
    Serial.print("WiFi name        : ");
    Serial.println(WIFI_AP_NAME);
    Serial.print("WiFi IP          : ");
    Serial.println(WiFi.softAPIP());
}

static void printComponentStatus(
    const char *component,
    bool success)
{
    Serial.printf(
        "%-16s: %s\n",
        component,
        success
            ? "OK"
            : "FAILED");
}

static void haltStartup(
    const char *component,
    const char *message)
{
    printComponentStatus(
        component,
        false);

    Serial.println("--------------------------------");
    Serial.println("SYSTEM HALTED");
    Serial.println(message);
    Serial.println("================================");

    while (true)
    {
        delay(100);
    }
}

//==================================================
// Setup
//==================================================

void setup()
{
    Serial.begin(115200);
    delay(500);

    //--------------------------------------------------
    // Startup heading
    //--------------------------------------------------

    Serial.println();
    Serial.println("================================");
    Serial.println(" SMART WATER CONTROLLER");

    Serial.print(" Firmware: ");
    Serial.println(FIRMWARE_VERSION);

    Serial.println("================================");

    //--------------------------------------------------
    // OLED
    //--------------------------------------------------

    if (!oled.begin())
    {
        haltStartup(
            "OLED",
            "Check OLED power and I2C wiring.");
    }

    printComponentStatus(
        "OLED",
        true);

    oled.showSplash();

    //--------------------------------------------------
    // RTC
    //--------------------------------------------------

    if (!rtcManager.begin())
    {
        haltStartup(
            "RTC",
            "Check RTC power and I2C wiring.");
    }

    printComponentStatus(
        "RTC",
        true);

    //--------------------------------------------------
    // Relay board
    //--------------------------------------------------

    if (!relayManager.begin())
    {
        haltStartup(
            "Relay board",
            "Check relay-board connections.");
    }

    printComponentStatus(
        "Relay board",
        true);

    //--------------------------------------------------
    // AUTO / MANUAL switch
    //--------------------------------------------------

    pinMode(
        AUTO_MANUAL_SWITCH_PIN,
        INPUT_PULLUP);

    printComponentStatus(
        "Mode switch",
        true);

    //--------------------------------------------------
    // Tank sensors
    //--------------------------------------------------

    if (!sensors.begin())
    {
        haltStartup(
            "Tank sensors",
            "Check sensor wiring.");
    }

    // Calculate the initial tank states before
    // printing the startup summary.
    sensors.update();

    printComponentStatus(
        "Tank sensors",
        true);

    //--------------------------------------------------
    // Settings storage
    //--------------------------------------------------

    if (!settingsManager.begin())
    {
        haltStartup(
            "Settings",
            "Preferences initialization failed.");
    }

    printComponentStatus(
        "Settings storage",
        true);

    //--------------------------------------------------
    // OH controller
    //--------------------------------------------------

    if (!controller.begin())
    {
        haltStartup(
            "OH controller",
            "OH controller initialization failed.");
    }

    printComponentStatus(
        "OH controller",
        true);

    //--------------------------------------------------
    // Municipal controller
    //--------------------------------------------------

    if (!municipalController.begin())
    {
        haltStartup(
            "Municipal ctrl",
            "Municipal controller initialization failed.");
    }

    printComponentStatus(
        "Municipal ctrl",
        true);

    //--------------------------------------------------
    // Rotary encoder
    //--------------------------------------------------

    if (!encoderManager.begin())
    {
        haltStartup(
            "Rotary encoder",
            "Check encoder wiring.");
    }

    printComponentStatus(
        "Rotary encoder",
        true);

    //--------------------------------------------------
    // Determine startup operating mode
    //--------------------------------------------------

    lastModeSwitchReading =
        digitalRead(
            AUTO_MANUAL_SWITCH_PIN);

    stableModeSwitchState =
        lastModeSwitchReading;

    manualModeActive =
        stableModeSwitchState ==
        MODE_MANUAL_STATE;

    if (manualModeActive)
    {
        relayManager.municipalOn();
        relayManager.mainPumpOn();
        relayManager.backupPumpOn();
    }
    else
    {
        relayManager.allOff();
    }

    //--------------------------------------------------
    // Wi-Fi diagnostic hotspot
    //--------------------------------------------------

    startWifiDiagnostics();

    //--------------------------------------------------
    // Final startup summary
    //--------------------------------------------------

    Serial.println("--------------------------------");

    Serial.print("Startup mode    : ");
    Serial.println(
        manualModeActive
            ? "MANUAL"
            : "AUTO");

    Serial.print("Schedules       : ");
    Serial.print(
        settingsManager
            .getScheduleCount());
    Serial.println(" loaded");

    Serial.print("OH runtime      : ");
    Serial.print(
        settingsManager
            .getOHRuntimeMinutes());
    Serial.println(" min");

    Serial.print("Municipal limit : ");
    Serial.print(
        settingsManager
            .getMunicipalRuntimeMinutes());
    Serial.println(" min");

    Serial.print("Sensor debounce : ");
    Serial.print(
        SENSOR_DEBOUNCE_MS /
        1000UL);
    Serial.println(" sec");

    Serial.print("OH tank         : ");
    Serial.println(
        tankStateText(
            sensors.getOHState()));

    Serial.print("UG tank         : ");
    Serial.println(
        tankStateText(
            sensors.getUGState()));

    Serial.println("--------------------------------");

    if (
        sensors.getOHState() ==
            TankState::FAULT ||
        sensors.getUGState() ==
            TankState::FAULT)
    {
        Serial.println(
            "SYSTEM READY - SENSOR FAULT PRESENT");
    }
    else
    {
        Serial.println("SYSTEM READY");
    }

    Serial.println("================================");
    Serial.println();

    delay(2000);

    displayRefreshRequired = true;
}

//==================================================
// Utility functions
//==================================================

static uint8_t wrapValue(
    int value,
    uint8_t maximum)
{
    if (value < 0)
    {
        return maximum;
    }

    if (value > maximum)
    {
        return 0;
    }

    return static_cast<uint8_t>(value);
}

static uint8_t getScheduleListItemCount()
{
    return
        settingsManager.getScheduleCount() + 2;
}

static void showTemporaryMessage(
    const char *message)
{
    scheduleMessage = message;

    currentScreen =
        UIScreen::SCHEDULE_MESSAGE;

    displayRefreshRequired = true;
}

//==================================================
// Main menu
//==================================================

static void openSelectedMainMenuItem()
{
    switch (selectedMainMenuItem)
    {
        case 0:
            currentScreen =
                UIScreen::HOME;
            break;

        case 1:
            selectedScheduleItem = 0;

            currentScreen =
                UIScreen::SCHEDULE_LIST;
            break;

        case 2:
            currentScreen =
            UIScreen::OPERATING_MODE;
            break;

        case 3:
            selectedSettingsItem = 0;

            currentScreen =
            UIScreen::SETTINGS_MENU;
            break;

        case 4:
            selectedDiagnosticsItem = 0;

            currentScreen =
            UIScreen::DIAGNOSTICS_MENU;
            break;
    }

    displayRefreshRequired = true;
}

//==================================================
// Schedule editor
//==================================================

static void startNewSchedule()
{
    scheduleBeingEdited =
    {
        6,
        0,
        6,
        30,
        true
    };

    editingExistingSchedule = false;
    scheduleEditorStep = 0;

    currentScreen =
        UIScreen::SCHEDULE_EDITOR;

    displayRefreshRequired = true;
}

static void startEditingSchedule(
    uint8_t index)
{
    scheduleBeingEdited =
        settingsManager.getSchedule(index);

    selectedScheduleIndex = index;
    editingExistingSchedule = true;
    scheduleEditorStep = 0;

    currentScreen =
        UIScreen::SCHEDULE_EDITOR;

    displayRefreshRequired = true;
}

static void adjustScheduleField(
    int8_t direction)
{
    if (direction == 0)
    {
        return;
    }

    switch (scheduleEditorStep)
    {
        case 0:
            scheduleBeingEdited.startHour =
                wrapValue(
                    static_cast<int>(
                        scheduleBeingEdited
                            .startHour) +
                        direction,
                    23);
            break;

        case 1:
            scheduleBeingEdited.startMinute =
                wrapValue(
                    static_cast<int>(
                        scheduleBeingEdited
                            .startMinute) +
                        direction,
                    59);
            break;

        case 2:
            scheduleBeingEdited.stopHour =
                wrapValue(
                    static_cast<int>(
                        scheduleBeingEdited
                            .stopHour) +
                        direction,
                    23);
            break;

        case 3:
            scheduleBeingEdited.stopMinute =
                wrapValue(
                    static_cast<int>(
                        scheduleBeingEdited
                            .stopMinute) +
                        direction,
                    59);
            break;

        case 4:
            scheduleBeingEdited.enabled =
                !scheduleBeingEdited.enabled;
            break;
    }

    displayRefreshRequired = true;
}

static void saveEditedSchedule()
{
    bool success = false;

    if (editingExistingSchedule)
    {
        success =
            settingsManager.setSchedule(
                selectedScheduleIndex,
                scheduleBeingEdited);
    }
    else
    {
        success =
            settingsManager.addSchedule(
                scheduleBeingEdited);
    }

    if (success)
    {
        success =
            settingsManager.saveSchedules();
    }

    if (success)
    {
        settingsManager.printSchedules();

        showTemporaryMessage(
            "Schedule saved");
    }
    else
    {
        showTemporaryMessage(
            "Invalid or full");
    }
}

static bool isLeapYear(
    uint16_t year)
{
    return
        (year % 400 == 0) ||
        (
            year % 4 == 0 &&
            year % 100 != 0
        );
}

static uint8_t daysInMonth(
    uint16_t year,
    uint8_t month)
{
    switch (month)
    {
        case 2:
            return isLeapYear(year)
                ? 29
                : 28;

        case 4:
        case 6:
        case 9:
        case 11:
            return 30;

        default:
            return 31;
    }
}

static void correctEditedDay()
{
    const uint8_t maximumDay =
        daysInMonth(
            editedYear,
            editedMonth);

    if (editedDay > maximumDay)
    {
        editedDay = maximumDay;
    }

    if (editedDay < 1)
    {
        editedDay = 1;
    }
}

static void startDateTimeEditor()
{
    const DateTime current =
        rtcManager.now();

    editedYear = current.year();
    editedMonth = current.month();
    editedDay = current.day();
    editedHour = current.hour();
    editedMinute = current.minute();

    dateTimeEditorStep = 0;

    currentScreen =
        UIScreen::SETTINGS_DATETIME_EDITOR;

    displayRefreshRequired = true;
}

static void adjustDateTimeField(
    int8_t direction)
{
    if (direction == 0)
    {
        return;
    }

    switch (dateTimeEditorStep)
    {
        case 0:
        {
            int newYear =
                static_cast<int>(editedYear) +
                direction;

            if (newYear < 2024)
            {
                newYear = 2099;
            }
            else if (newYear > 2099)
            {
                newYear = 2024;
            }

            editedYear =
                static_cast<uint16_t>(newYear);

            correctEditedDay();
            break;
        }

        case 1:
            editedMonth =
                wrapValue(
                    static_cast<int>(
                        editedMonth - 1) +
                        direction,
                    11) + 1;

            correctEditedDay();
            break;

        case 2:
        {
            const uint8_t maximumDay =
                daysInMonth(
                    editedYear,
                    editedMonth);

            if (direction > 0)
            {
                editedDay++;

                if (editedDay > maximumDay)
                {
                    editedDay = 1;
                }
            }
            else
            {
                if (editedDay <= 1)
                {
                    editedDay = maximumDay;
                }
                else
                {
                    editedDay--;
                }
            }

            break;
        }

        case 3:
            editedHour =
                wrapValue(
                    static_cast<int>(
                        editedHour) +
                        direction,
                    23);
            break;

        case 4:
            editedMinute =
                wrapValue(
                    static_cast<int>(
                        editedMinute) +
                        direction,
                    59);
            break;
    }

    displayRefreshRequired = true;
}

//==================================================
// Runtime-limit editor
//==================================================

static void startRuntimeLimitEditor(uint8_t runtimeType)
{
    editedRuntimeType = runtimeType;

    editedRuntimeMinutes =
        editedRuntimeType == 0
            ? settingsManager.getOHRuntimeMinutes()
            : settingsManager.getMunicipalRuntimeMinutes();

    saveRuntimeLimitSelected = true;
    currentScreen = UIScreen::SETTINGS_LIMIT_EDITOR;
    displayRefreshRequired = true;
}

static void adjustRuntimeLimit(int8_t direction)
{
    if (direction == 0)
    {
        return;
    }

    int newValue =
        static_cast<int>(editedRuntimeMinutes) +
        direction;

    if (newValue < MIN_RUNTIME_MINUTES)
    {
        newValue = MAX_RUNTIME_MINUTES;
    }
    else if (newValue > MAX_RUNTIME_MINUTES)
    {
        newValue = MIN_RUNTIME_MINUTES;
    }

    editedRuntimeMinutes =
        static_cast<uint16_t>(newValue);

    displayRefreshRequired = true;
}

static bool saveEditedRuntimeLimit()
{
    bool success =
        editedRuntimeType == 0
            ? settingsManager.setOHRuntimeMinutes(
                  editedRuntimeMinutes)
            : settingsManager.setMunicipalRuntimeMinutes(
                  editedRuntimeMinutes);

    if (success)
    {
        success =
            settingsManager.saveRuntimeLimits();
    }

    return success;
}

//==================================================
// Encoder handling
//==================================================

static void handleEncoder()
{
    const int8_t direction =
        encoderManager.getDirection();

    const bool buttonPressed =
        encoderManager.wasButtonPressed();

    //--------------------------------------------------
    // Home
    //--------------------------------------------------

    if (currentScreen == UIScreen::HOME)
    {
        if (buttonPressed)
        {
            currentScreen =
                UIScreen::MAIN_MENU;

            displayRefreshRequired = true;
        }

        return;
    }

    //--------------------------------------------------
    // Main menu
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::MAIN_MENU)
    {
        if (direction > 0)
        {
            selectedMainMenuItem =
                (selectedMainMenuItem + 1) %
                MAIN_MENU_ITEM_COUNT;

            displayRefreshRequired = true;
        }
        else if (direction < 0)
        {
            selectedMainMenuItem =
                selectedMainMenuItem == 0
                    ? MAIN_MENU_ITEM_COUNT - 1
                    : selectedMainMenuItem - 1;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            openSelectedMainMenuItem();
        }

        return;
    }

    //--------------------------------------------------
    // Schedule list
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SCHEDULE_LIST)
    {
        const uint8_t itemCount =
            getScheduleListItemCount();

        if (direction > 0)
        {
            selectedScheduleItem =
                (selectedScheduleItem + 1) %
                itemCount;

            displayRefreshRequired = true;
        }
        else if (direction < 0)
        {
            selectedScheduleItem =
                selectedScheduleItem == 0
                    ? itemCount - 1
                    : selectedScheduleItem - 1;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            const uint8_t scheduleCount =
                settingsManager
                    .getScheduleCount();

            if (
                selectedScheduleItem <
                scheduleCount)
            {
                selectedScheduleIndex =
                    selectedScheduleItem;

                selectedScheduleAction = 0;

                currentScreen =
                    UIScreen::SCHEDULE_ACTIONS;
            }
            else if (
                selectedScheduleItem ==
                scheduleCount)
            {
                if (
                    scheduleCount >=
                    MAX_SAVED_MUNICIPAL_SCHEDULES)
                {
                    showTemporaryMessage(
                        "Schedule list full");
                }
                else
                {
                    startNewSchedule();
                }
            }
            else
            {
                currentScreen =
                    UIScreen::MAIN_MENU;
            }

            displayRefreshRequired = true;
        }

        return;
    }

    //--------------------------------------------------
    // Schedule actions
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SCHEDULE_ACTIONS)
    {
        if (direction > 0)
        {
            selectedScheduleAction =
                (selectedScheduleAction + 1) %
                SCHEDULE_ACTION_COUNT;

            displayRefreshRequired = true;
        }
        else if (direction < 0)
        {
            selectedScheduleAction =
                selectedScheduleAction == 0
                    ? SCHEDULE_ACTION_COUNT - 1
                    : selectedScheduleAction - 1;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            switch (selectedScheduleAction)
            {
                case 0:
                    startEditingSchedule(
                        selectedScheduleIndex);
                    break;

                case 1:
                {
                    MunicipalSchedule schedule =
                        settingsManager.getSchedule(
                            selectedScheduleIndex);

                    schedule.enabled =
                        !schedule.enabled;

                    bool success =
                        settingsManager.setSchedule(
                            selectedScheduleIndex,
                            schedule);

                    if (success)
                    {
                        success =
                            settingsManager
                                .saveSchedules();
                    }

                    showTemporaryMessage(
                        success
                            ? "Status changed"
                            : "Update failed");
                    break;
                }

                case 2:
                {
                    bool success =
                        settingsManager
                            .deleteSchedule(
                                selectedScheduleIndex);

                    if (success)
                    {
                        success =
                            settingsManager
                                .saveSchedules();
                    }

                    selectedScheduleItem = 0;

                    showTemporaryMessage(
                        success
                            ? "Schedule deleted"
                            : "Delete failed");
                    break;
                }

                case 3:
                    currentScreen =
                        UIScreen::SCHEDULE_LIST;

                    displayRefreshRequired = true;
                    break;
            }
        }

        return;
    }

    //--------------------------------------------------
    // Schedule editor
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SCHEDULE_EDITOR)
    {
        adjustScheduleField(direction);

        if (buttonPressed)
        {
            scheduleEditorStep++;

            if (scheduleEditorStep > 4)
            {
                scheduleEditorStep = 4;
                saveScheduleSelected = true;

                currentScreen =
                    UIScreen::
                        SCHEDULE_SAVE_CONFIRM;
            }

            displayRefreshRequired = true;
        }

        return;
    }

    //--------------------------------------------------
    // Save confirmation
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SCHEDULE_SAVE_CONFIRM)
    {
        if (direction != 0)
        {
            saveScheduleSelected =
                !saveScheduleSelected;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            if (saveScheduleSelected)
            {
                saveEditedSchedule();
            }
            else
            {
                currentScreen =
                    UIScreen::SCHEDULE_LIST;

                displayRefreshRequired = true;
            }
        }

        return;
    }

    //--------------------------------------------------
    // Schedule message
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SCHEDULE_MESSAGE)
    {
        if (buttonPressed)
        {
            selectedScheduleItem = 0;

            currentScreen =
                UIScreen::SCHEDULE_LIST;

            displayRefreshRequired = true;
        }

        return;
    }

    //--------------------------------------------------
    // Diagnostics menu
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::DIAGNOSTICS_MENU)
    {
        if (direction > 0)
        {
            selectedDiagnosticsItem =
                (selectedDiagnosticsItem + 1) %
                DIAGNOSTICS_ITEM_COUNT;

            displayRefreshRequired = true;
        }
        else if (direction < 0)
        {
            selectedDiagnosticsItem =
                selectedDiagnosticsItem == 0
                    ? DIAGNOSTICS_ITEM_COUNT - 1
                    : selectedDiagnosticsItem - 1;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            switch (selectedDiagnosticsItem)
            {
                case 0:
                    currentScreen =
                        UIScreen::DIAGNOSTICS_TANKS;
                    break;

                case 1:
                    currentScreen =
                        UIScreen::DIAGNOSTICS_RELAYS;
                    break;

                case 2:
                    currentScreen =
                        UIScreen::DIAGNOSTICS_LOCKS;
                    break;

                case 3:
                    currentScreen =
                        UIScreen::DIAGNOSTICS_RTC;
                    break;

                case 4:
                    currentScreen =
                        UIScreen::MAIN_MENU;
                    break;
            }

            displayRefreshRequired = true;
        }

        return;
    }

    //--------------------------------------------------
    // Diagnostics detail pages
    //--------------------------------------------------

    if (
        currentScreen ==
            UIScreen::DIAGNOSTICS_TANKS ||
        currentScreen ==
            UIScreen::DIAGNOSTICS_RELAYS ||
        currentScreen ==
            UIScreen::DIAGNOSTICS_LOCKS ||
        currentScreen ==
            UIScreen::DIAGNOSTICS_RTC)
    {
        if (buttonPressed)
        {
            currentScreen =
                UIScreen::DIAGNOSTICS_MENU;

            displayRefreshRequired = true;
        }

        return;
    }   

    //--------------------------------------------------
    // Settings menu
    //--------------------------------------------------

if (
    currentScreen ==
    UIScreen::SETTINGS_MENU)
{
    if (direction > 0)
    {
        selectedSettingsItem =
            (selectedSettingsItem + 1) %
            SETTINGS_ITEM_COUNT;

        displayRefreshRequired = true;
    }
    else if (direction < 0)
    {
        selectedSettingsItem =
            selectedSettingsItem == 0
                ? SETTINGS_ITEM_COUNT - 1
                : selectedSettingsItem - 1;

        displayRefreshRequired = true;
    }

    if (buttonPressed)
    {
        switch (selectedSettingsItem)
        {
            case 0:
                startDateTimeEditor();
                break;

            case 1:
                selectedRuntimeLimitItem = 0;

                currentScreen =
                    UIScreen::SETTINGS_LIMITS_MENU;
                break;

            case 2:
                currentScreen =
                    UIScreen::SETTINGS_FIRMWARE;
                break;

            case 3:
                currentScreen =
                    UIScreen::MAIN_MENU;
                break;
        }

        displayRefreshRequired = true;
    }

    return;
}

//--------------------------------------------------
// Date/time editor
//--------------------------------------------------

if (
    currentScreen ==
    UIScreen::SETTINGS_DATETIME_EDITOR)
{
    adjustDateTimeField(direction);

    if (buttonPressed)
    {
        dateTimeEditorStep++;

        if (dateTimeEditorStep > 4)
        {
            dateTimeEditorStep = 4;
            saveDateTimeSelected = true;

            currentScreen =
                UIScreen::SETTINGS_DATETIME_CONFIRM;
        }

        displayRefreshRequired = true;
    }

    return;
}

//--------------------------------------------------
// Date/time confirmation
//--------------------------------------------------

if (
    currentScreen ==
    UIScreen::SETTINGS_DATETIME_CONFIRM)
{
    if (direction != 0)
    {
        saveDateTimeSelected =
            !saveDateTimeSelected;

        displayRefreshRequired = true;
    }

    if (buttonPressed)
    {
        if (saveDateTimeSelected)
        {
            rtcManager.setDateTime(
                DateTime(
                    editedYear,
                    editedMonth,
                    editedDay,
                    editedHour,
                    editedMinute,
                    0));
        }

        currentScreen =
            UIScreen::SETTINGS_MENU;

        displayRefreshRequired = true;
    }

    return;
}

    //--------------------------------------------------
    // Runtime limits menu
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SETTINGS_LIMITS_MENU)
    {
        if (direction > 0)
        {
            selectedRuntimeLimitItem =
                (selectedRuntimeLimitItem + 1) %
                RUNTIME_LIMIT_ITEM_COUNT;

            displayRefreshRequired = true;
        }
        else if (direction < 0)
        {
            selectedRuntimeLimitItem =
                selectedRuntimeLimitItem == 0
                    ? RUNTIME_LIMIT_ITEM_COUNT - 1
                    : selectedRuntimeLimitItem - 1;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            if (selectedRuntimeLimitItem == 0)
            {
                startRuntimeLimitEditor(0);
            }
            else if (selectedRuntimeLimitItem == 1)
            {
                startRuntimeLimitEditor(1);
            }
            else
            {
                currentScreen =
                    UIScreen::SETTINGS_MENU;

                displayRefreshRequired = true;
            }
        }

        return;
    }

    //--------------------------------------------------
    // Runtime limit editor
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SETTINGS_LIMIT_EDITOR)
    {
        adjustRuntimeLimit(direction);

        if (buttonPressed)
        {
            saveRuntimeLimitSelected = true;

            currentScreen =
                UIScreen::SETTINGS_LIMIT_CONFIRM;

            displayRefreshRequired = true;
        }

        return;
    }

    //--------------------------------------------------
    // Runtime limit confirmation
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SETTINGS_LIMIT_CONFIRM)
    {
        if (direction != 0)
        {
            saveRuntimeLimitSelected =
                !saveRuntimeLimitSelected;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            if (saveRuntimeLimitSelected)
            {
                const bool success =
                    saveEditedRuntimeLimit();

                Serial.println(
                    success
                        ? "Runtime limit saved."
                        : "Runtime limit save failed.");
            }

            currentScreen =
                UIScreen::SETTINGS_LIMITS_MENU;

            displayRefreshRequired = true;
        }

        return;
    }

    //--------------------------------------------------
    // Firmware information
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SETTINGS_FIRMWARE)
    {
        if (buttonPressed)
        {
            currentScreen =
                UIScreen::SETTINGS_MENU;

            displayRefreshRequired = true;
        }

        return;
    }

    //--------------------------------------------------
    // Placeholder pages
    //--------------------------------------------------

    if (buttonPressed)
    {
        currentScreen =
            UIScreen::MAIN_MENU;

        displayRefreshRequired = true;
    }
}

//==================================================
// Display rendering
//==================================================

static void updateDisplay()
{
    static unsigned long lastHomeUpdate = 0;

    static unsigned long
    lastDiagnosticsUpdate = 0;

    if (currentScreen == UIScreen::HOME)
    {
        if (
            displayRefreshRequired ||
            millis() - lastHomeUpdate >= 1000)
        {
            lastHomeUpdate = millis();
            displayRefreshRequired = false;

            oled.showHome(
                rtcManager.now());
        }

        return;
    }

    const bool diagnosticsLivePage =
    currentScreen ==
        UIScreen::DIAGNOSTICS_TANKS ||
    currentScreen ==
        UIScreen::DIAGNOSTICS_RELAYS ||
    currentScreen ==
        UIScreen::DIAGNOSTICS_LOCKS ||
    currentScreen ==
        UIScreen::DIAGNOSTICS_RTC;

if (
    diagnosticsLivePage &&
    millis() - lastDiagnosticsUpdate >= 500)
{
    lastDiagnosticsUpdate = millis();
    displayRefreshRequired = true;
}

    if (!displayRefreshRequired)
    {
        return;
    }

    displayRefreshRequired = false;

    switch (currentScreen)
    {
        case UIScreen::MAIN_MENU:
            oled.showMainMenu(
                selectedMainMenuItem);
            break;

        case UIScreen::SCHEDULE_LIST:
            oled.showScheduleList(
                selectedScheduleItem);
            break;

        case UIScreen::SCHEDULE_ACTIONS:
            oled.showScheduleActions(
                settingsManager.getSchedule(
                    selectedScheduleIndex),
                selectedScheduleIndex,
                selectedScheduleAction);
            break;

        case UIScreen::SCHEDULE_EDITOR:
            oled.showScheduleEditor(
                scheduleBeingEdited,
                scheduleEditorStep,
                editingExistingSchedule);
            break;

        case UIScreen::SCHEDULE_SAVE_CONFIRM:
            oled.showScheduleSaveConfirmation(
                scheduleBeingEdited,
                saveScheduleSelected);
            break;

        case UIScreen::SCHEDULE_MESSAGE:
            oled.showScheduleMessage(
                scheduleMessage);
            break;

        case UIScreen::OPERATING_MODE:
    oled.showOperatingMode(
        manualModeActive);
    break;

case UIScreen::SETTINGS_MENU:
    oled.showSettingsMenu(
        selectedSettingsItem);
    break;

case UIScreen::SETTINGS_DATETIME_EDITOR:
    oled.showDateTimeEditor(
        editedYear,
        editedMonth,
        editedDay,
        editedHour,
        editedMinute,
        dateTimeEditorStep);
    break;

case UIScreen::SETTINGS_DATETIME_CONFIRM:
    oled.showDateTimeSaveConfirmation(
        editedYear,
        editedMonth,
        editedDay,
        editedHour,
        editedMinute,
        saveDateTimeSelected);
    break;

case UIScreen::SETTINGS_LIMITS_MENU:
    oled.showRuntimeLimitsMenu(
        selectedRuntimeLimitItem,
        settingsManager.getOHRuntimeMinutes(),
        settingsManager.getMunicipalRuntimeMinutes());
    break;

case UIScreen::SETTINGS_LIMIT_EDITOR:
    oled.showRuntimeLimitEditor(
        editedRuntimeType == 0
            ? "OH MAX RUNTIME"
            : "MUNICIPAL MAX",
        editedRuntimeMinutes);
    break;

case UIScreen::SETTINGS_LIMIT_CONFIRM:
    oled.showRuntimeLimitSaveConfirmation(
        editedRuntimeType == 0
            ? "OH Pump"
            : "Municipal",
        editedRuntimeMinutes,
        saveRuntimeLimitSelected);
    break;

case UIScreen::SETTINGS_FIRMWARE:
    oled.showFirmwareInfo(
        settingsManager.getScheduleCount(),
        manualModeActive);
    break;

        case UIScreen::DIAGNOSTICS_MENU:
    oled.showDiagnosticsMenu(
        selectedDiagnosticsItem);
    break;

case UIScreen::DIAGNOSTICS_TANKS:
    oled.showTankDiagnostics();
    break;

case UIScreen::DIAGNOSTICS_RELAYS:
    oled.showRelayDiagnostics();
    break;

case UIScreen::DIAGNOSTICS_LOCKS:
    oled.showLockDiagnostics(
        manualModeActive);
    break;

case UIScreen::DIAGNOSTICS_RTC:
    oled.showRTCDiagnostics(
        rtcManager.now());
    break;

        case UIScreen::HOME:
        default:
            oled.showHome(
                rtcManager.now());
            break;
    }
}

//==================================================
// Main loop
//==================================================

void loop()
{
    //--------------------------------------------------
    // Inputs continue updating in both modes
    //--------------------------------------------------

    sensors.update();

    encoderManager.update();

    updateOperatingMode();

    // Keep the read-only diagnostic web page responsive
    // in both AUTO and MANUAL modes.
    diagnosticServer.handleClient();

    //--------------------------------------------------
    // MANUAL mode
    //--------------------------------------------------

if (manualModeActive)
{
    // Automatic controllers and schedules remain paused.
    // All three working relay outputs remain ON.
    relayManager.municipalOn();
    relayManager.mainPumpOn();
    relayManager.backupPumpOn();

    // The encoder must continue running in MANUAL mode.
    handleEncoder();

    static unsigned long
        lastManualDisplayUpdate = 0;

    //--------------------------------------------------
    // Manual home/status screen
    //--------------------------------------------------

    if (currentScreen == UIScreen::HOME)
    {
        if (
            displayRefreshRequired ||
            millis() -
                lastManualDisplayUpdate >= 1000)
        {
            lastManualDisplayUpdate = millis();
            displayRefreshRequired = false;

            oled.showManualMode(
    rtcManager.now());
        }
    }

    //--------------------------------------------------
    // Menu and other screens
    //--------------------------------------------------

    else
    {
        updateDisplay();
    }

    return;
}

    //--------------------------------------------------
    // Short transition delay after leaving MANUAL
    //--------------------------------------------------

    if (waitingForAutoResume)
{
    relayManager.allOff();

    if (
        millis() - autoResumeStartTime <
        AUTO_RESUME_DELAY_MS)
    {
        return;
    }

    waitingForAutoResume = false;

    // Re-arm automatic controller state after MANUAL.
    controller.resetForAuto();
    municipalController.resetForAuto();

    Serial.println(
        "Automatic controllers resumed.");

    displayRefreshRequired = true;
}

    //--------------------------------------------------
    // AUTO mode
    //--------------------------------------------------

    controller.update();

    municipalController.update();

    handleEncoder();

    updateDisplay();
}