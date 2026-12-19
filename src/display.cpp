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
#include "rtcmanager.h"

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

//==================================================
// Menu drawing helpers
//==================================================

constexpr uint8_t CHARACTER_WIDTH = 6;

static void startScreen(
    const char *title)
{
    display.clearDisplay();

    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    display.setCursor(0, 0);
    display.print(title);

    display.drawLine(
        0,
        9,
        OLED_WIDTH - 1,
        9,
        SSD1306_WHITE);
}

static void printRight(
    const char *text,
    int16_t rightEdge,
    int16_t y)
{
    display.setCursor(
        rightEdge -
            static_cast<int16_t>(strlen(text)) *
                CHARACTER_WIDTH,
        y);

    display.print(text);
}

// One menu line. The selected line is a solid bar, so it can
// be seen at a glance, with its current value on the right.
static void drawMenuRow(
    int16_t y,
    const char *label,
    const char *value,
    bool selected,
    int16_t width = OLED_WIDTH)
{
    if (selected)
    {
        display.fillRect(
            0,
            y - 1,
            width,
            10,
            SSD1306_WHITE);

        display.setTextColor(SSD1306_BLACK);
    }

    display.setCursor(3, y);
    display.print(label);

    if (value != nullptr)
    {
        printRight(value, width - 2, y);
    }

    display.setTextColor(SSD1306_WHITE);
}

// The chosen answer is the solid one.
static void drawYesNo(
    bool yesSelected)
{
    display.fillRect(
        yesSelected ? 0 : 66,
        48,
        62,
        14,
        SSD1306_WHITE);

    display.setTextColor(
        yesSelected
            ? SSD1306_BLACK
            : SSD1306_WHITE);
    display.setCursor(22, 51);
    display.print("YES");

    display.setTextColor(
        yesSelected
            ? SSD1306_WHITE
            : SSD1306_BLACK);
    display.setCursor(91, 51);
    display.print("NO");

    display.setTextColor(SSD1306_WHITE);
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

    if (rtcManager.isTimeValid())
    {
        display.printf(
            "%02u-%02u-%04u",
            now.day(),
            now.month(),
            now.year());
    }

    display.setCursor(82, 10);

    if (!rtcManager.isTimeValid())
    {
        drawMenuRow(
            10,
            rtcManager.isFound()
                ? "SET CLOCK!"
                : "NO CLOCK!",
            "SCHED OFF",
            true);
    }
    else if (activeSchedule >= 0)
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

void Display::showMainMenu(
    uint8_t selectedItem,
    bool manualMode)
{
    uint8_t activeSchedules = 0;

    for (
        uint8_t i = 0;
        i < settingsManager.getScheduleCount();
        i++)
    {
        if (settingsManager.getSchedule(i).enabled)
        {
            activeSchedules++;
        }
    }

    char scheduleText[8];

    snprintf(
        scheduleText,
        sizeof(scheduleText),
        "%u ON",
        static_cast<unsigned>(activeSchedules));

    const bool needsAttention =
        controller.isOHTimeoutLocked() ||
        municipalController.isFaultLocked() ||
        municipalController.isRuntimeLocked() ||
        sensors.getOHState() == TankState::FAULT ||
        sensors.getUGState() == TankState::FAULT;

    startScreen("MENU");
    printRight("PRESS TO OPEN", OLED_WIDTH, 0);

    drawMenuRow(
        13,
        "Home Screen",
        nullptr,
        selectedItem == 0);

    drawMenuRow(
        23,
        "Schedules",
        activeSchedules > 0
            ? scheduleText
            : "NONE ON",
        selectedItem == 1);

    drawMenuRow(
        33,
        "Mode",
        manualMode
            ? "MANUAL"
            : "AUTO",
        selectedItem == 2);

    drawMenuRow(
        43,
        "Settings",
        rtcManager.isTimeValid()
            ? nullptr
            : rtcManager.isFound()
                ? "SET CLOCK"
                : "NO CLOCK",
        selectedItem == 3);

    drawMenuRow(
        53,
        "Diagnostics",
        needsAttention
            ? "CHECK!"
            : "OK",
        selectedItem == 4);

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

    constexpr uint8_t VISIBLE_ROWS = 5;

    startScreen("SCHEDULES");

    char countText[8];

    snprintf(
        countText,
        sizeof(countText),
        "%u/%u",
        static_cast<unsigned>(scheduleCount),
        static_cast<unsigned>(
            MAX_SAVED_MUNICIPAL_SCHEDULES));

    printRight(countText, OLED_WIDTH, 0);

    const bool scrolls =
        totalItems > VISIBLE_ROWS;

    const int16_t width =
        scrolls
            ? OLED_WIDTH - 5
            : OLED_WIDTH;

    const uint8_t firstVisible =
        selectedItem >= VISIBLE_ROWS
            ? selectedItem - (VISIBLE_ROWS - 1)
            : 0;

    for (
        uint8_t row = 0;
        row < VISIBLE_ROWS;
        row++)
    {
        const uint8_t itemIndex =
            firstVisible + row;

        if (itemIndex >= totalItems)
        {
            break;
        }

        const int16_t y = 13 + row * 10;
        const bool selected =
            itemIndex == selectedItem;

        if (itemIndex < scheduleCount)
        {
            const MunicipalSchedule &schedule =
                settingsManager.getSchedule(
                    itemIndex);

            char times[16];

            snprintf(
                times,
                sizeof(times),
                "%02u:%02u-%02u:%02u",
                schedule.startHour % 24U,
                schedule.startMinute % 60U,
                schedule.stopHour % 24U,
                schedule.stopMinute % 60U);

            drawMenuRow(
                y,
                times,
                schedule.enabled
                    ? "ON"
                    : "OFF",
                selected,
                width);
        }
        else
        {
            drawMenuRow(
                y,
                itemIndex == scheduleCount
                    ? "+ Add Schedule"
                    : "< Back",
                nullptr,
                selected,
                width);
        }
    }

    // Shows that the list continues above or below.
    if (scrolls)
    {
        constexpr int16_t TRACK_TOP = 12;
        constexpr int16_t TRACK_HEIGHT = 50;

        const int16_t barHeight =
            TRACK_HEIGHT * VISIBLE_ROWS / totalItems;

        const int16_t barTop =
            TRACK_TOP +
            (TRACK_HEIGHT - barHeight) *
                firstVisible /
                (totalItems - VISIBLE_ROWS);

        display.fillRect(
            OLED_WIDTH - 3,
            barTop,
            3,
            barHeight,
            SSD1306_WHITE);
    }

    display.display();
}

void Display::showScheduleActions(
    const MunicipalSchedule &schedule,
    uint8_t scheduleIndex,
    uint8_t selectedAction)
{
    char title[16];
    char times[20];

    snprintf(
        title,
        sizeof(title),
        "SCHEDULE %u",
        static_cast<unsigned>(scheduleIndex + 1));

    snprintf(
        times,
        sizeof(times),
        "%02u:%02u to %02u:%02u",
        schedule.startHour % 24U,
        schedule.startMinute % 60U,
        schedule.stopHour % 24U,
        schedule.stopMinute % 60U);

    startScreen(title);

    printRight(
        schedule.enabled
            ? "ON"
            : "OFF",
        OLED_WIDTH,
        0);

    display.setCursor(3, 12);
    display.print(times);

    drawMenuRow(
        23,
        "Edit Times",
        nullptr,
        selectedAction == 0);

    drawMenuRow(
        33,
        schedule.enabled
            ? "Turn Off"
            : "Turn On",
        nullptr,
        selectedAction == 1);

    drawMenuRow(
        43,
        "Delete",
        nullptr,
        selectedAction == 2);

    drawMenuRow(
        53,
        "< Back",
        nullptr,
        selectedAction == 3);

    display.display();
}

void Display::showScheduleDeleteConfirmation(
    const MunicipalSchedule &schedule,
    bool deleteSelected)
{
    char times[20];

    snprintf(
        times,
        sizeof(times),
        "%02u:%02u to %02u:%02u",
        schedule.startHour % 24U,
        schedule.startMinute % 60U,
        schedule.stopHour % 24U,
        schedule.stopMinute % 60U);

    startScreen("DELETE SCHEDULE?");

    display.setCursor(3, 17);
    display.print(times);

    drawMenuRow(
        36,
        "No, Keep It",
        nullptr,
        !deleteSelected);

    drawMenuRow(
        48,
        "Yes, Delete",
        nullptr,
        deleteSelected);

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
    display.print("Turn:Set  Press:Next");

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

    drawYesNo(saveSelected);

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
    display.print("MOTORS:ON");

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

    if (rtcManager.isTimeValid())
    {
        display.printf(
            "DATE %02u-%02u-%04u",
            now.day(),
            now.month(),
            now.year());
    }
    else
    {
        drawMenuRow(
            45,
            rtcManager.isFound()
                ? "SET CLOCK!"
                : "NO CLOCK! CHECK WIRES",
            nullptr,
            true);
    }

    //--------------------------------------------------
    // Menu instruction
    //--------------------------------------------------

    display.setCursor(0, 56);
    display.print("Press knob: Menu");

    display.display();
}

void Display::showDiagnosticsMenu(
    uint8_t selectedItem)
{
    const bool probeFault =
        sensors.getOHState() == TankState::FAULT ||
        sensors.getUGState() == TankState::FAULT;

    const bool locked =
        controller.isOHTimeoutLocked() ||
        municipalController.isFaultLocked() ||
        municipalController.isRuntimeLocked();

    startScreen("DIAGNOSTICS");

    drawMenuRow(
        13,
        "Tank Probes",
        probeFault
            ? "FAULT"
            : "OK",
        selectedItem == 0);

    drawMenuRow(
        23,
        "Relays",
        nullptr,
        selectedItem == 1);

    drawMenuRow(
        33,
        "System Locks",
        locked
            ? "LOCKED"
            : "CLEAR",
        selectedItem == 2);

    drawMenuRow(
        43,
        "Clock",
        nullptr,
        selectedItem == 3);

    drawMenuRow(
        53,
        "< Back",
        nullptr,
        selectedItem == 4);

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

    drawYesNo(clearSelected);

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
    display.println(
        rtcManager.isTimeValid()
            ? "RTC communication: OK"
            : rtcManager.isFound()
                ? "STOPPED: SET & CHECK"
                : "NOT FOUND: CHECK WIRE");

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
        "Date & Time",
        "Time Limits",
        "Firmware Info",
        "< Back"
    };

    startScreen("SETTINGS");

    for (
        uint8_t index = 0;
        index < 4;
        index++)
    {
        drawMenuRow(
            14 + index * 12,
            items[index],
            index == 0 && !rtcManager.isTimeValid()
                ? "NOT SET"
                : nullptr,
            index == selectedItem);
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
    display.print("Turn:Set  Press:Next");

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

    drawYesNo(saveSelected);

    display.display();
}

void Display::showRuntimeLimitsMenu(
    uint8_t selectedItem,
    uint16_t ohRuntimeMinutes,
    uint16_t municipalRuntimeMinutes,
    uint16_t autoStartDelaySeconds,
    uint16_t probeTimeSeconds)
{
    char ohText[12];
    char municipalText[12];
    char waitText[12];
    char probeText[12];

    snprintf(
        ohText,
        sizeof(ohText),
        "%u min",
        static_cast<unsigned>(ohRuntimeMinutes));

    snprintf(
        municipalText,
        sizeof(municipalText),
        "%u min",
        static_cast<unsigned>(
            municipalRuntimeMinutes));

    snprintf(
        waitText,
        sizeof(waitText),
        "%u sec",
        static_cast<unsigned>(
            autoStartDelaySeconds));

    snprintf(
        probeText,
        sizeof(probeText),
        "%u sec",
        static_cast<unsigned>(
            probeTimeSeconds));

    startScreen("TIME LIMITS");

    drawMenuRow(
        13,
        "UG Motor",
        ohText,
        selectedItem == 0);

    drawMenuRow(
        23,
        "Municipal",
        municipalText,
        selectedItem == 1);

    drawMenuRow(
        33,
        "Power Wait",
        waitText,
        selectedItem == 2);

    drawMenuRow(
        43,
        "Probe Time",
        probeText,
        selectedItem == 3);

    drawMenuRow(
        53,
        "< Back",
        nullptr,
        selectedItem == 4);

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
    display.print("Turn:Set  Press:Next");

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

    drawYesNo(saveSelected);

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