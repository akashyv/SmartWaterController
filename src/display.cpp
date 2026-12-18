#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#include "display.h"
#include "config.h"
#include "types.h"
#include "sensors.h"
#include "controller.h"
#include "municipalcontroller.h"
#include "settingsmanager.h"
#include "relaymanager.h"

// OLED object
Adafruit_SSD1306 display(
    OLED_WIDTH,
    OLED_HEIGHT,
    &Wire,
    -1
);

// Global display object
Display oled;

static const char *tankStateShort(TankState state)
{
    switch (state)
    {
        case TankState::EMPTY:
            return "EMPTY";

        case TankState::NORMAL:
            return "NORM";

        case TankState::FULL:
            return "FULL";

        case TankState::FAULT:
            return "FAULT";

        default:
            return "?";
    }
}

bool Display::begin()
{
    Wire.begin(I2C_SDA, I2C_SCL);

    if (!display.begin(
            SSD1306_SWITCHCAPVCC,
            0x3C))
    {
        return false;
    }

    display.clearDisplay();
    display.display();

    return true;
}

void Display::showSplash()
{
    display.clearDisplay();

    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(2);
    display.setCursor(0, 0);

    display.println("SMART");
    display.println("WATER");

    display.setTextSize(1);
    display.println();
    display.println(FIRMWARE_VERSION);
    display.println("Initializing...");

    display.display();
}

void Display::showHome(
    const DateTime &now)
{
    const TankState ohState =
        sensors.getOHState();

    const TankState ugState =
        sensors.getUGState();

    const bool ohPumpRunning =
        controller.isFillingOH();

    const bool municipalRunning =
        municipalController.isRunning();

    const int8_t activeSchedule =
        municipalController
            .getActiveScheduleIndex();

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    //--------------------------------------------------
    // Line 1: Operating mode and time
    //--------------------------------------------------

    display.setCursor(0, 0);
    display.print("AUTO ");

    display.printf(
        "%02u:%02u:%02u",
        now.hour(),
        now.minute(),
        now.second());

    //--------------------------------------------------
    // Line 2: Date and active schedule
    //--------------------------------------------------

    display.setCursor(0, 10);

    display.printf(
        "%02u-%02u-%04u",
        now.day(),
        now.month(),
        now.year());

    display.setCursor(82, 10);

    if (activeSchedule >= 0)
    {
        display.print("S");
        display.print(activeSchedule + 1);
        display.print(" ON");
    }
    else
    {
        display.print("S-");
    }

    //--------------------------------------------------
    // Line 3: Tank states
    //--------------------------------------------------

    display.setCursor(0, 21);

    display.print("OH:");
    display.print(
        tankStateShort(ohState));

    display.setCursor(66, 21);

    display.print("UG:");
    display.print(
        tankStateShort(ugState));

    //--------------------------------------------------
    // Line 4: Pump states
    //--------------------------------------------------

    display.setCursor(0, 32);

    display.print("OH P:");
    display.print(
        ohPumpRunning
            ? "ON"
            : "OFF");

    display.setCursor(66, 32);

    display.print("M P:");
    display.print(
        municipalRunning
            ? "ON"
            : "OFF");

    //--------------------------------------------------
    // Lines 5 and 6: System status
    //--------------------------------------------------

    display.setCursor(0, 44);

    if (!sensors.isReady())
    {
        display.println("CHECKING PROBES");
        display.println("PLEASE WAIT");
    }
    else if (controller.isOHTimeoutLocked())
    {
        display.println("FAULT: OH TIMEOUT");
        display.println("DIAGNOSTICS > LOCKS");
    }
    else if (
        municipalController.isFaultLocked())
    {
        display.println("FAULT: UG SENSOR");
        display.println("MUNICIPAL LOCKED");
    }
    else if (
        municipalController.isRuntimeLocked())
    {
        display.println("MUNICIPAL TIMEOUT");
        display.println("LOCKED THIS SCHED");
    }
    else if (municipalRunning)
    {
        display.println("FILLING UG TANK");
        display.println("MUNICIPAL PUMP ON");
    }
    else if (
        controller.isUGRefillRequired())
    {
        display.println("OH PUMP BLOCKED");
        display.println("WAITING UG FULL");
    }
    else if (
        ugState == TankState::FAULT)
    {
        display.println("UG SENSOR FAULT");
        display.println("CHECK PROBES");
    }
    else if (
        ohState == TankState::FAULT)
    {
        display.println("OH SENSOR FAULT");
        display.println("CHECK PROBES");
    }
    else if (ohPumpRunning)
    {
        display.println("FILLING OH TANK");
        display.println("MAIN + BACKUP ON");
    }
    else if (activeSchedule >= 0)
    {
        display.println("SCHEDULE ACTIVE");
        display.println("WAITING CONDITIONS");
    }
    else
    {
        display.println("SYSTEM NORMAL");
        display.println("Press knob: Menu");
    }

    display.display();
}

void Display::showMainMenu(uint8_t selectedItem)
{
    static const char *menuItems[] =
    {
        "Status",
        "Schedules",
        "Operating Mode",
        "Settings",
        "Diagnostics"
    };

    constexpr uint8_t menuItemCount =
        sizeof(menuItems) / sizeof(menuItems[0]);

    if (selectedItem >= menuItemCount)
    {
        selectedItem = 0;
    }

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    // Title
    display.setCursor(0, 0);
    display.println("MAIN MENU");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    // Menu items
    for (uint8_t index = 0;
         index < menuItemCount;
         index++)
    {
        const int16_t y = 13 + (index * 10);

        display.setCursor(0, y);

        if (index == selectedItem)
        {
            display.print(">");
        }
        else
        {
            display.print(" ");
        }

        display.print(menuItems[index]);
    }

    display.display();
}

void Display::showMenuPage(
    const char *title,
    const char *line1,
    const char *line2,
    const char *line3)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    // Page title
    display.setCursor(0, 0);
    display.println(title);

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    if (line1 != nullptr)
    {
        display.setCursor(0, 16);
        display.println(line1);
    }

    if (line2 != nullptr)
    {
        display.setCursor(0, 28);
        display.println(line2);
    }

    if (line3 != nullptr)
    {
        display.setCursor(0, 40);
        display.println(line3);
    }

    display.setCursor(0, 55);
    display.print("Press: Back");

    display.display();
}

void Display::showScheduleList(
    uint8_t selectedItem)
{
    const uint8_t scheduleCount =
        settingsManager.getScheduleCount();

    const uint8_t totalItems =
        scheduleCount + 2;

    if (selectedItem >= totalItems)
    {
        selectedItem = 0;
    }

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.print("SCHEDULES ");
    display.print(scheduleCount);
    display.print("/");
    display.print(
        MAX_SAVED_MUNICIPAL_SCHEDULES);

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    uint8_t firstVisible = 0;

    if (selectedItem >= 5)
    {
        firstVisible = selectedItem - 4;
    }

    for (
        uint8_t row = 0;
        row < 5;
        row++)
    {
        const uint8_t itemIndex =
            firstVisible + row;

        if (itemIndex >= totalItems)
        {
            break;
        }

        display.setCursor(
            0,
            13 + row * 10);

        display.print(
            itemIndex == selectedItem
                ? ">"
                : " ");

        if (itemIndex < scheduleCount)
        {
            const MunicipalSchedule &schedule =
                settingsManager.getSchedule(
                    itemIndex);

            display.printf(
                "S%u %02u:%02u-%02u:%02u",
                itemIndex + 1,
                schedule.startHour,
                schedule.startMinute,
                schedule.stopHour,
                schedule.stopMinute);

            display.print(
                schedule.enabled
                    ? " E"
                    : " D");
        }
        else if (itemIndex == scheduleCount)
        {
            display.print("+ Add Schedule");
        }
        else
        {
            display.print("< Back");
        }
    }

    display.display();
}

void Display::showScheduleActions(
    const MunicipalSchedule &schedule,
    uint8_t scheduleIndex,
    uint8_t selectedAction)
{
    static const char *actions[] =
    {
        "Edit",
        "Enable/Disable",
        "Delete",
        "Back"
    };

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.print("SCHEDULE ");
    display.print(scheduleIndex + 1);

    display.setCursor(70, 0);
    display.print(
        schedule.enabled
            ? "ENABLED"
            : "DISABLED");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 12);

    display.printf(
        "%02u:%02u to %02u:%02u",
        schedule.startHour,
        schedule.startMinute,
        schedule.stopHour,
        schedule.stopMinute);

    for (
        uint8_t index = 0;
        index < 4;
        index++)
    {
        display.setCursor(
            0,
            25 + index * 9);

        display.print(
            index == selectedAction
                ? ">"
                : " ");

        display.print(actions[index]);
    }

    display.display();
}

void Display::showScheduleEditor(
    const MunicipalSchedule &schedule,
    uint8_t editorStep,
    bool editingExisting)
{
    static const char *fieldNames[] =
    {
        "Start Hour",
        "Start Minute",
        "Stop Hour",
        "Stop Minute",
        "Enabled"
    };

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);

    display.print(
        editingExisting
            ? "EDIT SCHEDULE"
            : "NEW SCHEDULE");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 16);
    display.print(fieldNames[editorStep]);

    display.setTextSize(2);
    display.setCursor(15, 30);

    switch (editorStep)
    {
        case 0:
            display.printf(
                "%02u",
                schedule.startHour);
            break;

        case 1:
            display.printf(
                "%02u",
                schedule.startMinute);
            break;

        case 2:
            display.printf(
                "%02u",
                schedule.stopHour);
            break;

        case 3:
            display.printf(
                "%02u",
                schedule.stopMinute);
            break;

        case 4:
            display.print(
                schedule.enabled
                    ? "YES"
                    : "NO");
            break;
    }

    display.setTextSize(1);
    display.setCursor(0, 55);
    display.print("Rotate: Change Press: Next");

    display.display();
}

void Display::showScheduleSaveConfirmation(
    const MunicipalSchedule &schedule,
    bool saveSelected)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("SAVE SCHEDULE?");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 17);

    display.printf(
        "%02u:%02u to %02u:%02u",
        schedule.startHour,
        schedule.startMinute,
        schedule.stopHour,
        schedule.stopMinute);

    display.setCursor(0, 30);
    display.print("Status: ");

    display.print(
        schedule.enabled
            ? "ENABLED"
            : "DISABLED");

    display.setCursor(18, 44);

    if (saveSelected)
    {
        display.print("> YES    NO");
    }
    else
    {
        display.print("  YES  > NO");
    }

    display.setCursor(0, 55);
    display.print("Rotate + Press");

    display.display();
}

void Display::showScheduleMessage(
    const char *message)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("SCHEDULES");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 24);
    display.println(message);

    display.setCursor(0, 52);
    display.println("Press to continue");

    display.display();
}

void Display::showManualMode(
    const DateTime &now)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    //--------------------------------------------------
    // Heading
    //--------------------------------------------------

    display.setCursor(0, 0);
    display.println("MANUAL MODE");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    //--------------------------------------------------
    // Tank states
    //--------------------------------------------------

    display.setCursor(0, 13);
    display.print("OH:");
    display.print(
        tankStateShort(
            sensors.getOHState()));

    display.setCursor(66, 13);
    display.print("UG:");
    display.print(
        tankStateShort(
            sensors.getUGState()));

    //--------------------------------------------------
    // Relay and schedule status
    //--------------------------------------------------

    display.setCursor(0, 24);
    display.print("R1-R3:ON");

    display.setCursor(66, 24);
    display.print("SCH:OFF");

    //--------------------------------------------------
    // Time
    //--------------------------------------------------

    display.setCursor(0, 35);

    display.printf(
        "TIME %02u:%02u:%02u",
        now.hour(),
        now.minute(),
        now.second());

    //--------------------------------------------------
    // Date
    //--------------------------------------------------

    display.setCursor(0, 46);

    display.printf(
        "DATE %02u-%02u-%04u",
        now.day(),
        now.month(),
        now.year());

    //--------------------------------------------------
    // Menu instruction
    //--------------------------------------------------

    display.setCursor(0, 57);
    display.print("Press knob: Menu");

    display.display();
}

void Display::showDiagnosticsMenu(
    uint8_t selectedItem)
{
    static const char *items[] =
    {
        "Tank Sensors",
        "Relay Status",
        "System Locks",
        "RTC Status",
        "Back"
    };

    constexpr uint8_t itemCount =
        sizeof(items) / sizeof(items[0]);

    if (selectedItem >= itemCount)
    {
        selectedItem = 0;
    }

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("DIAGNOSTICS");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    for (
        uint8_t index = 0;
        index < itemCount;
        index++)
    {
        display.setCursor(
            0,
            13 + index * 10);

        display.print(
            index == selectedItem
                ? ">"
                : " ");

        display.print(items[index]);
    }

    display.display();
}

void Display::showTankDiagnostics()
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("TANK SENSORS");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 14);
    display.print("OH Top : ");
    display.println(
        sensors.isOHTopWet()
            ? "WET"
            : "DRY");

    display.setCursor(0, 24);
    display.print("OH Mid : ");
    display.println(
        sensors.isOHMiddleWet()
            ? "WET"
            : "DRY");

    display.setCursor(0, 34);
    display.print("UG Top : ");
    display.println(
        sensors.isUGTopWet()
            ? "WET"
            : "DRY");

    display.setCursor(0, 44);
    display.print("UG Mid : ");
    display.println(
        sensors.isUGMiddleWet()
            ? "WET"
            : "DRY");

    display.setCursor(0, 55);
    display.print("Press: Back");

    display.display();
}

void Display::showRelayDiagnostics()
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("RELAY STATUS");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 14);
    display.print("Municipal: ");
    display.println(
        relayManager.isMunicipalOn()
            ? "ON"
            : "OFF");

    display.setCursor(0, 24);
    display.print("Main OH  : ");
    display.println(
        relayManager.isMainPumpOn()
            ? "ON"
            : "OFF");

    display.setCursor(0, 34);
    display.print("Backup   : ");
    display.println(
        relayManager.isBackupPumpOn()
            ? "ON"
            : "OFF");

    display.setCursor(0, 44);
    display.print("Spare    : ");
    display.println(
        relayManager.isSpareOn()
            ? "ON"
            : "OFF");

    display.setCursor(0, 55);
    display.print("Press: Back");

    display.display();
}

void Display::showLockDiagnostics(
    bool manualMode)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("SYSTEM STATUS");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 13);
    display.print("Mode: ");
    display.println(
        manualMode
            ? "MANUAL"
            : "AUTO");

    display.setCursor(0, 23);
    display.print("OH Timeout: ");
    display.println(
        controller.isOHTimeoutLocked()
            ? "YES PRESS"
            : "NO");

    display.setCursor(0, 33);
    display.print("UG Refill : ");
    display.println(
        controller.isUGRefillRequired()
            ? "YES"
            : "NO");

    display.setCursor(0, 43);
    display.print("M Fault   : ");
    display.println(
        municipalController.isFaultLocked()
            ? "YES"
            : "NO");

    display.setCursor(0, 53);
    display.print("M Timeout : ");
    display.print(
        municipalController.isRuntimeLocked()
            ? "YES"
            : "NO");

    display.display();
}

void Display::showLockClearConfirmation(
    bool clearSelected)
{
    display.clearDisplay();

    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("CLEAR OH LOCK?");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 16);
    display.println("Check pump, pipe and");

    display.setCursor(0, 27);
    display.println("OH probes first.");

    display.setCursor(17, 43);

    if (clearSelected)
    {
        display.print("> YES    NO");
    }
    else
    {
        display.print("  YES  > NO");
    }

    display.setCursor(0, 55);
    display.print("Rotate + Press");

    display.display();
}

void Display::showRTCDiagnostics(
    const DateTime &now)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("RTC STATUS");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 17);

    display.printf(
        "Time: %02u:%02u:%02u",
        now.hour(),
        now.minute(),
        now.second());

    display.setCursor(0, 30);

    display.printf(
        "Date: %02u-%02u-%04u",
        now.day(),
        now.month(),
        now.year());

    display.setCursor(0, 43);
    display.println("RTC communication: OK");

    display.setCursor(0, 55);
    display.print("Press: Back");

    display.display();
}

void Display::showOperatingMode(
    bool manualMode)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("OPERATING MODE");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 16);
    display.print("Mode: ");
    display.println(
        manualMode
            ? "MANUAL"
            : "AUTO");

    display.setCursor(0, 28);
    display.print("Schedules: ");
    display.println(
        manualMode
            ? "PAUSED"
            : "ACTIVE");

    display.setCursor(0, 40);
    display.print("Relays: ");
    display.println(
        manualMode
            ? "ALL ON"
            : "AUTOMATIC");

    display.setCursor(0, 55);
    display.print("Press: Back");

    display.display();
}

void Display::showSettingsMenu(
    uint8_t selectedItem)
{
    static const char *items[] =
    {
        "Set Date & Time",
        "Runtime Limits",
        "Firmware Info",
        "Back"
    };

    constexpr uint8_t itemCount =
        sizeof(items) / sizeof(items[0]);

    if (selectedItem >= itemCount)
    {
        selectedItem = 0;
    }

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("SETTINGS");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    for (
        uint8_t index = 0;
        index < itemCount;
        index++)
    {
        display.setCursor(
            0,
            15 + index * 11);

        display.print(
            index == selectedItem
                ? ">"
                : " ");

        display.print(items[index]);
    }

    display.display();
}

void Display::showDateTimeEditor(
    uint16_t year,
    uint8_t month,
    uint8_t day,
    uint8_t hour,
    uint8_t minute,
    uint8_t selectedField)
{
    static const char *fieldNames[] =
    {
        "Year",
        "Month",
        "Day",
        "Hour",
        "Minute"
    };

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("SET DATE & TIME");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 15);
    display.print("Editing: ");
    display.println(fieldNames[selectedField]);

    display.setTextSize(2);
    display.setCursor(4, 28);

    display.printf(
        "%02u-%02u-%04u",
        day,
        month,
        year);

    display.setTextSize(1);
    display.setCursor(38, 48);

    display.printf(
        "%02u:%02u",
        hour,
        minute);

    display.setCursor(0, 56);
    display.print("Rotate:Change Press:Next");

    display.display();
}

void Display::showDateTimeSaveConfirmation(
    uint16_t year,
    uint8_t month,
    uint8_t day,
    uint8_t hour,
    uint8_t minute,
    bool saveSelected)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("SAVE DATE & TIME?");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 17);

    display.printf(
        "%02u-%02u-%04u",
        day,
        month,
        year);

    display.setCursor(0, 29);

    display.printf(
        "%02u:%02u:00",
        hour,
        minute);

    display.setCursor(17, 44);

    if (saveSelected)
    {
        display.print("> YES    NO");
    }
    else
    {
        display.print("  YES  > NO");
    }

    display.setCursor(0, 55);
    display.print("Rotate + Press");

    display.display();
}

void Display::showRuntimeLimitsMenu(
    uint8_t selectedItem,
    uint16_t ohRuntimeMinutes,
    uint16_t municipalRuntimeMinutes,
    uint16_t autoStartDelaySeconds)
{
    constexpr uint8_t itemCount = 4;

    if (selectedItem >= itemCount)
    {
        selectedItem = 0;
    }

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("RUNTIME LIMITS");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    //--------------------------------------------------
    // OH pump runtime
    //--------------------------------------------------

    display.setCursor(0, 12);

    display.print(
        selectedItem == 0
            ? ">"
            : " ");

    display.print("OH Pump: ");
    display.print(ohRuntimeMinutes);
    display.println(" min");

    //--------------------------------------------------
    // Municipal runtime
    //--------------------------------------------------

    display.setCursor(0, 23);

    display.print(
        selectedItem == 1
            ? ">"
            : " ");

    display.print("Municipal: ");
    display.print(municipalRuntimeMinutes);
    display.println(" min");

    //--------------------------------------------------
    // AUTO wait after power returns
    //--------------------------------------------------

    display.setCursor(0, 34);

    display.print(
        selectedItem == 2
            ? ">"
            : " ");

    display.print("Power wait: ");
    display.print(autoStartDelaySeconds);
    display.println(" sec");

    //--------------------------------------------------
    // Back
    //--------------------------------------------------

    display.setCursor(0, 45);

    display.print(
        selectedItem == 3
            ? ">"
            : " ");

    display.print("Back");

    //--------------------------------------------------
    // Fixed sensor debounce information
    //--------------------------------------------------

    display.setCursor(0, 56);
    display.print("Sensor delay: ");
    display.print(
        SENSOR_DEBOUNCE_MS / 1000UL);
    display.print(" sec");

    display.display();
}

void Display::showRuntimeLimitEditor(
    const char *title,
    uint16_t value,
    const char *caption,
    const char *unit)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println(title);

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 17);
    display.println(caption);

    display.setTextSize(2);
    display.setCursor(18, 30);

    display.print(value);
    display.print(unit);

    display.setTextSize(1);
    display.setCursor(0, 55);
    display.print("Rotate:Change Press:Next");

    display.display();
}

void Display::showRuntimeLimitSaveConfirmation(
    const char *title,
    uint16_t value,
    bool saveSelected,
    const char *unit)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("SAVE SETTING?");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 16);
    display.println(title);

    display.setCursor(0, 29);
    display.print("Value: ");
    display.print(value);
    display.println(unit);

    display.setCursor(17, 43);

    if (saveSelected)
    {
        display.print("> YES    NO");
    }
    else
    {
        display.print("  YES  > NO");
    }

    display.setCursor(0, 55);
    display.print("Rotate + Press");

    display.display();
}

void Display::showFirmwareInfo(
    uint8_t scheduleCount,
    bool manualMode)
{
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.println("FIRMWARE INFO");

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);

    display.setCursor(0, 16);
    display.print("Version: ");
    display.println(FIRMWARE_VERSION);

    display.setCursor(0, 28);
    display.print("Schedules: ");
    display.print(scheduleCount);
    display.print("/");
    display.println(
        MAX_SAVED_MUNICIPAL_SCHEDULES);

    display.setCursor(0, 40);
    display.print("Mode: ");
    display.println(
        manualMode
            ? "MANUAL"
            : "AUTO");

    display.setCursor(0, 55);
    display.print("Press: Back");

    display.display();
}