#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>

#include "display.h"
#include "rtcmanager.h"
#include "relaymanager.h"
#include "historymanager.h"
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
    DIAGNOSTICS_LOCK_CLEAR,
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

static bool clearLockSelected = false;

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
static constexpr uint8_t RUNTIME_LIMIT_ITEM_COUNT = 4;

static uint8_t selectedRuntimeLimitItem = 0;
// 0 = OH runtime, 1 = municipal runtime, 2 = AUTO start delay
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

// Sent once when the page opens. The page then asks only
// for /data every 2 seconds, which is a few hundred bytes.
static const char STATUS_PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Smart Water Controller</title><style>
*{box-sizing:border-box}body{margin:0 auto;max-width:480px;padding:18px 20px 24px;background:#10191d;color:#e8eef0;font-family:system-ui,-apple-system,Roboto,Arial,sans-serif;font-size:16px}
h1{margin:0;font-size:22px}h2{margin:22px 0 2px;font-size:17px;color:#fff}a{color:#e8eef0}
.btn{display:flex;align-items:center;justify-content:center;width:100%;min-height:52px;margin-top:26px;border:0;border-radius:10px;background:#e8eef0;color:#10191d;font:600 17px system-ui,-apple-system,Roboto,Arial,sans-serif;text-decoration:none}
.alert{margin-top:16px;padding:14px;border-radius:10px;background:#4a210c;color:#ffd9c2;line-height:1.4}
.muted{color:#c4cfd4;line-height:1.45;margin:4px 0 12px}
.top{display:flex;justify-content:space-between;align-items:baseline}
.tanks{display:flex;gap:10px;margin-top:18px}.tank{flex:1;background:#1b272d;border-radius:10px;padding:14px;font-size:14px;line-height:21px;color:#c4cfd4}
.tank b{display:block;font-size:30px;line-height:38px;color:#7cc8f5}.tank b.bad{color:#ffb089}
.row{display:flex;justify-content:space-between;align-items:center;min-height:34px;border-bottom:1px solid #2a373d;font-size:15px}
.row span{color:#c4cfd4}.row b.on{color:#6fdba4}.row b.off{color:#a3b1b8}.row b.bad{color:#ffb089}
.alt{background:#1b272d;color:#e8eef0;border:2px solid #60727b}.old{opacity:.45}[hidden]{display:none}</style></head><body>
<div class="top"><h1 id="mode">Connecting</h1><span id="time"></span></div>
<div class="alert" id="alert" role="status" hidden></div>
<div id="live" class="old">
<div class="tanks"><div class="tank">Overhead<b id="oh">-</b>Top: <span id="oht">-</span><br>Middle: <span id="ohm">-</span></div>
<div class="tank">Underground<b id="ug">-</b>Top: <span id="ugt">-</span><br>Middle: <span id="ugm">-</span></div></div>
<h2>Pumps</h2>
<div class="row"><span>UG tank motor (relay 2)</span><b id="main">-</b></div>
<div class="row"><span>Municipal motor (relay 1)</span><b id="mun">-</b></div>
<div class="row"><span>Active schedule</span><b id="sch">-</b></div>
<h2>Locks and faults</h2>
<div class="row"><span>UG tank motor time lock</span><b id="ohl">-</b></div>
<div class="row"><span>Waiting for underground refill</span><b id="ref">-</b></div>
<div class="row"><span>Municipal motor time lock</span><b id="mul">-</b></div>
<div class="row"><span>Municipal motor fault</span><b id="muf">-</b></div>
<h2>Limits</h2>
<div class="row"><span>UG tank motor</span><b id="ohr">-</b></div>
<div class="row"><span>Municipal motor</span><b id="mur">-</b></div>
<div class="row"><span>Wait after power returns</span><b id="wait">-</b></div></div>
<a class="btn alt" href="/schedules">Municipal schedules</a>
<a class="btn alt" style="margin-top:14px" href="/history">Motor history</a>
<a class="btn" style="margin-top:14px" href="/settings">Settings</a>
<script>
var T=["Empty","Normal","Full","Fault"];
function E(i){return document.getElementById(i)}
function S(i,t,c){E(i).textContent=t;E(i).className=c||""}
function A(t){E("alert").textContent=t;E("alert").hidden=!t}
function show(d){
S("mode",d.man?"Manual mode":"Auto mode");S("time",d.time);
S("oh",T[d.oh],d.oh==3?"bad":"");S("ug",T[d.ug],d.ug==3?"bad":"");
S("oht",d.oht?"wet":"dry");S("ohm",d.ohm?"wet":"dry");S("ugt",d.ugt?"wet":"dry");S("ugm",d.ugm?"wet":"dry");
S("main",d.main?"On":"Off",d.main?"on":"off");S("mun",d.mun?"On":"Off",d.mun?"on":"off");
S("sch",d.sch?"Schedule "+d.sch:"None");
S("ohl",d.ohl?"Locked":"Clear",d.ohl?"bad":"");S("ref",d.ref?"Yes":"No");
S("mul",d.mul?"Locked":"Clear",d.mul?"bad":"");S("muf",d.muf?"Locked":"None",d.muf?"bad":"");
S("ohr",d.ohr+" min");S("mur",d.mur+" min");S("wait",d.wait+" sec");
A(!d.rdy?"Checking the probes after power-on. Readings are not confirmed yet.":d.ohl?"UG tank motor locked in Auto. The overhead tank did not fill in time. Check the pump, pipe and overhead probes, then clear the lock in Settings.":
d.oh==3?"Overhead probe fault: top is wet but middle is dry. Check the probes.":
d.ug==3?"Underground probe fault: top is wet but middle is dry. Check the probes.":
d.muf?"Municipal motor is locked by a sensor fault.":
d.mul?"Municipal motor reached its time limit and is locked for this schedule.":"");
E("live").className=""}
function go(){
var x=new XMLHttpRequest();x.open("GET","/data");x.timeout=4000;
x.onload=function(){try{show(JSON.parse(x.responseText))}catch(e){lost()}};
x.onerror=x.ontimeout=lost;x.onloadend=function(){setTimeout(go,2000)};x.send()}
function lost(){E("live").className="old";A("No connection to the controller. These readings may be old.")}
go();
</script></body></html>)HTML";

static void handleDiagnosticPage()
{
    diagnosticServer.send_P(
        200,
        "text/html",
        STATUS_PAGE);
}

static void handleStatusData()
{
    const DateTime now = rtcManager.now();

    char json[320];

    // Tank values: 0 EMPTY, 1 NORMAL, 2 FULL, 3 FAULT.
    // Schedule: 0 means none is active.
    snprintf(
        json,
        sizeof(json),
        "{\"man\":%d,\"time\":\"%02u:%02u:%02u\","
        "\"oh\":%d,\"oht\":%d,\"ohm\":%d,"
        "\"ug\":%d,\"ugt\":%d,\"ugm\":%d,"
        "\"main\":%d,\"mun\":%d,\"sch\":%d,"
        "\"ohl\":%d,\"ref\":%d,\"mul\":%d,\"muf\":%d,"
        "\"rdy\":%d,\"ohr\":%u,\"mur\":%u,\"wait\":%u}",
        manualModeActive ? 1 : 0,
        static_cast<unsigned>(now.hour()),
        static_cast<unsigned>(now.minute()),
        static_cast<unsigned>(now.second()),
        static_cast<int>(sensors.getOHState()),
        sensors.isOHTopWet() ? 1 : 0,
        sensors.isOHMiddleWet() ? 1 : 0,
        static_cast<int>(sensors.getUGState()),
        sensors.isUGTopWet() ? 1 : 0,
        sensors.isUGMiddleWet() ? 1 : 0,
        relayManager.isMainPumpOn() ? 1 : 0,
        relayManager.isMunicipalOn() ? 1 : 0,
        municipalController.getActiveScheduleIndex() + 1,
        controller.isOHTimeoutLocked() ? 1 : 0,
        controller.isUGRefillRequired() ? 1 : 0,
        municipalController.isRuntimeLocked() ? 1 : 0,
        municipalController.isFaultLocked() ? 1 : 0,
        sensors.isReady() ? 1 : 0,
        static_cast<unsigned>(
            settingsManager.getOHRuntimeMinutes()),
        static_cast<unsigned>(
            settingsManager.getMunicipalRuntimeMinutes()),
        static_cast<unsigned>(
            settingsManager.getAutoStartDelaySeconds()));

    diagnosticServer.sendHeader(
        "Cache-Control",
        "no-store");

    diagnosticServer.send(
        200,
        "application/json",
        json);
}

//==================================================
// Web settings: runtime limits and OH lock
//==================================================

static const char SETTINGS_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Controller Settings</title><style>
*{box-sizing:border-box}body{margin:0 auto;max-width:480px;padding:18px 20px 24px;background:#10191d;color:#e8eef0;font-family:system-ui,-apple-system,Roboto,Arial,sans-serif;font-size:16px}
h1{margin:0;font-size:22px}h2{margin:22px 0 2px;font-size:17px;color:#fff}a{color:#e8eef0}
.btn{display:flex;align-items:center;justify-content:center;width:100%;min-height:52px;margin-top:26px;border:0;border-radius:10px;background:#e8eef0;color:#10191d;font:600 17px system-ui,-apple-system,Roboto,Arial,sans-serif;text-decoration:none}
.alert{margin-top:16px;padding:14px;border-radius:10px;background:#4a210c;color:#ffd9c2;line-height:1.4}
.muted{color:#c4cfd4;line-height:1.45;margin:4px 0 12px}
.back{display:inline-flex;align-items:center;min-height:44px}
.f{display:flex;align-items:center;justify-content:space-between;margin-top:14px}.f label{font-size:17px}.n{display:flex;gap:8px}
.n button,.n input{width:52px;height:52px;border:2px solid #60727b;border-radius:10px;background:#1b272d;color:#fff;font:24px system-ui,-apple-system,Roboto,Arial,sans-serif;text-align:center;padding:0}
.n input{width:72px;font-size:21px;font-weight:700;-moz-appearance:textfield}.n input::-webkit-inner-spin-button{-webkit-appearance:none}
.dt{width:100%;height:52px;border:2px solid #60727b;border-radius:10px;background:#1b272d;color:#fff;color-scheme:dark;font:600 18px system-ui,-apple-system,Roboto,Arial,sans-serif;padding:0 12px;margin-top:4px}
.alt{background:#1b272d;color:#e8eef0;border:2px solid #60727b;margin-top:14px}
.ok{background:#12402b;color:#c5f2da}.danger{background:#ffb089;margin-top:14px}</style>
<script>function step(i,d){var e=document.getElementById(i),v=(parseInt(e.value,10)||0)+d;e.value=Math.max(+e.min,Math.min(+e.max,v))}
function phone(){function p(n){return(n<10?"0":"")+n}var d=new Date(),e=document.getElementById("dt");
e.value=d.getFullYear()+"-"+p(d.getMonth()+1)+"-"+p(d.getDate())+"T"+p(d.getHours())+":"+p(d.getMinutes())+":"+p(d.getSeconds());e.form.submit()}</script>
</head><body><a class="back" href="/">Back to status</a><h1>Settings</h1>)HTML";

static void addRuntimeField(
    String &page,
    const char *id,
    const char *label,
    uint16_t value,
    uint16_t minimum,
    uint16_t maximum)
{
    page += F("<div class='f'><label for='");
    page += id;
    page += F("'>");
    page += label;
    page += F("</label><div class='n'><button type='button' aria-label='Less' onclick=\"step('");
    page += id;
    page += F("',-5)\">&minus;</button><input type='number' inputmode='numeric' min='");
    page += String(minimum);
    page += F("' max='");
    page += String(maximum);
    page += F("' required id='");
    page += id;
    page += F("' name='");
    page += id;
    page += F("' value='");
    page += String(value);
    page += F("'><button type='button' aria-label='More' onclick=\"step('");
    page += id;
    page += F("',5)\">+</button></div></div>");
}

static void handleSettingsPage()
{
    const String result = diagnosticServer.arg("r");

    String page;
    page.reserve(7400);

    page += FPSTR(SETTINGS_HEAD);

    if (result == "saved")
    {
        page += F("<div class='alert ok' role='status'>Settings saved.</div>");
    }
    else if (result == "cleared")
    {
        page += F("<div class='alert ok' role='status'>UG tank motor lock cleared.</div>");
    }
    else if (result == "range")
    {
        page += F("<div class='alert' role='status'>Not saved. Use whole numbers: 5 to 180 minutes for the limits, 0 to 120 seconds for the wait.</div>");
    }
    else if (result == "clock")
    {
        page += F("<div class='alert ok' role='status'>Date and time saved.</div>");
    }
    else if (result == "badtime")
    {
        page += F("<div class='alert' role='status'>Date and time not saved. Enter a full date and time from 2024 to 2099.</div>");
    }
    else if (result == "error")
    {
        page += F("<div class='alert' role='status'>Could not save. Nothing was changed.</div>");
    }

    page += F("<h2>Longest run time, in minutes</h2><p class='muted'>A motor that runs longer than this is switched off in Auto. Choose 5 to 180.</p><form method='POST' action='/limits'>");

    addRuntimeField(
        page,
        "oh",
        "UG tank motor",
        settingsManager.getOHRuntimeMinutes(),
        MIN_RUNTIME_MINUTES,
        MAX_RUNTIME_MINUTES);

    addRuntimeField(
        page,
        "mun",
        "Municipal motor",
        settingsManager.getMunicipalRuntimeMinutes(),
        MIN_RUNTIME_MINUTES,
        MAX_RUNTIME_MINUTES);

    page += F("<h2>Wait after power returns, in seconds</h2><p class='muted'>Extra time Auto waits before it can start a motor. 0 means no extra wait. Used the next time the power comes back. Choose 0 to 120.</p>");

    addRuntimeField(
        page,
        "wait",
        "Wait",
        settingsManager.getAutoStartDelaySeconds(),
        MIN_AUTO_START_DELAY_S,
        MAX_AUTO_START_DELAY_S);

    page += F("<button class='btn'>Save settings</button></form>");

    const DateTime now = rtcManager.now();

    char clockText[24];

    snprintf(
        clockText,
        sizeof(clockText),
        "%04u-%02u-%02uT%02u:%02u:%02u",
        static_cast<unsigned>(now.year()),
        static_cast<unsigned>(now.month()),
        static_cast<unsigned>(now.day()),
        static_cast<unsigned>(now.hour()),
        static_cast<unsigned>(now.minute()),
        static_cast<unsigned>(now.second()));

    page += F("<h2>Date and time</h2><p class='muted'>Municipal schedules follow this clock, so changing it can start or stop the municipal motor in Auto.</p><form method='POST' action='/time'><input class='dt' id='dt' name='dt' type='datetime-local' step='1' min='2024-01-01T00:00' max='2099-12-31T23:59' aria-label='Date and time' required value='");
    page += clockText;
    page += F("'><button class='btn alt' type='button' onclick='phone()'>Use this phone's time</button><button class='btn' style='margin-top:14px'>Save date and time</button></form>");

    if (controller.isOHTimeoutLocked())
    {
        page += F("<h2>UG tank motor is locked</h2><p class='muted'>The overhead tank did not fill in time. Check the pump, pipe and probes first. In Auto, the UG tank motor can start within seconds of clearing this.</p>");
        page += F("<form method='POST' action='/clear-lock' onsubmit=\"return confirm('Have you checked the pump, pipe and probes? The UG tank motor may start.')\">");
        page += F("<button class='btn danger'>Clear lock</button></form>");
    }
    else
    {
        page += F("<h2>UG tank motor lock</h2><p class='muted'>Not locked.</p>");
    }

    page += F("</body></html>");

    diagnosticServer.send(
        200,
        "text/html",
        page);
}

//==================================================
// Web history: past pump runs
//==================================================

static const char HISTORY_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Motor History</title><style>
*{box-sizing:border-box}body{margin:0 auto;max-width:480px;padding:18px 20px 24px;background:#10191d;color:#e8eef0;font-family:system-ui,-apple-system,Roboto,Arial,sans-serif;font-size:16px}
h1{margin:0;font-size:22px}h2{margin:22px 0 2px;font-size:17px;color:#fff}a{color:#e8eef0}
.btn{display:flex;align-items:center;justify-content:center;width:100%;min-height:52px;margin-top:26px;border:0;border-radius:10px;background:#e8eef0;color:#10191d;font:600 17px system-ui,-apple-system,Roboto,Arial,sans-serif;text-decoration:none}
.alert{margin-top:16px;padding:14px;border-radius:10px;background:#4a210c;color:#ffd9c2;line-height:1.4}
.muted{color:#c4cfd4;line-height:1.45;margin:4px 0 12px}
.back{display:inline-flex;align-items:center;min-height:44px}
.sum{display:flex;gap:10px;margin-top:14px}.sum a{flex:1;background:#1b272d;border:2px solid #1b272d;border-radius:10px;padding:12px;font-size:14px;line-height:21px;color:#c4cfd4;text-decoration:none}.sum a.sel{border-color:#7cc8f5;color:#fff}
.sum b{display:block;font-size:24px;line-height:32px;color:#7cc8f5}
.ok{background:#12402b;color:#c5f2da}.alt{background:#1b272d;color:#e8eef0;border:2px solid #60727b;margin-top:14px}
.run{border-bottom:1px solid #2a373d;padding:11px 0;line-height:1.45}.run div{display:flex;justify-content:space-between;font-weight:600}
.run span{color:#c4cfd4;font-size:14px}.run .bad{color:#ffb089}.run .on{color:#6fdba4}</style></head><body>
<a class="back" href="/">Back to status</a><h1>Motor history</h1>)HTML";

static void addDuration(
    String &page,
    uint32_t seconds)
{
    if (seconds < 60)
    {
        page += String(static_cast<unsigned>(seconds));
        page += F(" sec");
        return;
    }

    const unsigned minutes = seconds / 60;

    if (minutes >= 60)
    {
        page += String(minutes / 60);
        page += F(" hr ");
    }

    page += String(minutes % 60);
    page += F(" min");
}

static const char *stopReasonText(
    const RunRecord &record)
{
    switch (record.reason)
    {
        case StopReason::TANK_FULL:
            return "tank full";

        case StopReason::UG_EMPTY:
            return "underground tank empty";

        case StopReason::TIME_LIMIT:
            return "time limit reached";

        case StopReason::SENSOR_FAULT:
            return "probe fault";

        case StopReason::MODE_CHANGE:
            return "mode switched";

        case StopReason::SCHEDULE_END:
            return "schedule ended";

        case StopReason::POWER_CUT:
            return "power cut or restart";

        case StopReason::RUNNING:
            return "running now";

        default:
            return "stopped";
    }
}

static void handleHistoryPage()
{
    static const char *const MONTHS[] =
    {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };

    static const char *const NAMES[PUMP_COUNT] =
    {
        "UG tank motor",
        "Municipal motor"
    };

    // Which motor's log to show
    const uint8_t selected =
        diagnosticServer.arg("m") == "1"
            ? 1
            : 0;

    const PumpId selectedPump =
        static_cast<PumpId>(selected);

    const uint8_t count =
        historyManager.getCount(selectedPump);

    const uint32_t today =
        rtcManager.now().unixtime() / 86400UL;

    String page;
    page.reserve(3500 + count * 170);

    page += FPSTR(HISTORY_HEAD);

    const String result = diagnosticServer.arg("r");

    if (result == "cleared")
    {
        page += F("<div class='alert ok' role='status'>Log cleared.</div>");
    }
    else if (result == "error")
    {
        page += F("<div class='alert' role='status'>Could not clear the log.</div>");
    }

    page += F("<div class='sum'>");

    // Tap a motor to see its own log.
    for (uint8_t id = 0; id < PUMP_COUNT; id++)
    {
        const PumpId pump = static_cast<PumpId>(id);

        uint32_t seconds = 0;
        uint8_t runs = 0;

        for (
            uint8_t i = 0;
            i < historyManager.getCount(pump);
            i++)
        {
            const RunRecord record =
                historyManager.getRecord(pump, i);

            if (record.startTime / 86400UL == today)
            {
                seconds += record.durationSeconds;
                runs++;
            }
        }

        page += F("<a href='/history?m=");
        page += String(static_cast<unsigned>(id));

        page += id == selected
            ? F("' class='sel' aria-current='page'>")
            : F("'>");

        page += NAMES[id];
        page += F("<b>");

        addDuration(page, seconds);

        page += F("</b>");
        page += String(static_cast<unsigned>(runs));

        page += runs == 1
            ? F(" run today</a>")
            : F(" runs today</a>");
    }

    page += F("</div><h2>");
    page += NAMES[selected];
    page += F(" log</h2>");

    if (count == 0)
    {
        page += F("<p class='muted'>No runs recorded yet. Each run of 3 seconds or more will appear here.</p>");
    }

    for (uint8_t i = 0; i < count; i++)
    {
        const RunRecord record =
            historyManager.getRecord(
                selectedPump,
                i);

        const DateTime start(record.startTime);

        char startText[40];

        snprintf(
            startText,
            sizeof(startText),
            "%u %s %u, %02u:%02u",
            static_cast<unsigned>(start.day()),
            MONTHS[(start.month() + 11) % 12],
            static_cast<unsigned>(start.year()),
            static_cast<unsigned>(start.hour()),
            static_cast<unsigned>(start.minute()));

        page += F("<div class='run'><div>");
        page += startText;
        page += F("<b>");

        // The last minutes before a power cut are not saved.
        if (record.reason == StopReason::POWER_CUT)
        {
            page += F("at least ");
        }

        addDuration(page, record.durationSeconds);

        page += record.startedInManual
            ? F("</b></div><span>Manual, </span><span")
            : F("</b></div><span>Auto, </span><span");

        if (record.reason == StopReason::RUNNING)
        {
            page += F(" class='on'");
        }
        else if (
            record.reason == StopReason::TIME_LIMIT ||
            record.reason == StopReason::SENSOR_FAULT ||
            record.reason == StopReason::POWER_CUT)
        {
            page += F(" class='bad'");
        }

        page += F(">");
        page += stopReasonText(record);
        page += F("</span></div>");
    }

    page += F("<p class='muted'>Keeps the latest 40 runs of each motor.</p>");

    if (count > 0)
    {
        page += F("<form method='POST' action='/clear-log' onsubmit=\"return confirm('Clear the ");
        page += NAMES[selected];
        page += F(" log? This cannot be undone.')\"><input type='hidden' name='m' value='");
        page += String(static_cast<unsigned>(selected));
        page += F("'><button class='btn alt'>Clear ");
        page += NAMES[selected];
        page += F(" log</button></form>");
    }

    page += F("</body></html>");

    diagnosticServer.sendHeader(
        "Cache-Control",
        "no-store");

    diagnosticServer.send(
        200,
        "text/html",
        page);
}

static void handleClearLog()
{
    const String motor = diagnosticServer.arg("m");

    // Only an exact motor number may clear a log.
    const bool cleared =
        (motor == "0" || motor == "1") &&
        historyManager.clear(
            motor == "1"
                ? PumpId::MUNICIPAL
                : PumpId::MOTOR);

    diagnosticServer.sendHeader(
        "Location",
        String("/history?m=") +
            (motor == "1" ? "1" : "0") +
            (cleared ? "&r=cleared" : "&r=error"));

    diagnosticServer.send(
        303,
        "text/plain",
        "");
}

//==================================================
// Web schedules: view, add, edit and delete
//==================================================

static const char SCHEDULES_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Municipal Schedules</title><style>
*{box-sizing:border-box}body{margin:0 auto;max-width:480px;padding:18px 20px 24px;background:#10191d;color:#e8eef0;font-family:system-ui,-apple-system,Roboto,Arial,sans-serif;font-size:16px}
h1{margin:0;font-size:22px}h2{margin:22px 0 2px;font-size:17px;color:#fff}a{color:#e8eef0}
.btn{display:flex;align-items:center;justify-content:center;width:100%;min-height:52px;margin-top:26px;border:0;border-radius:10px;background:#e8eef0;color:#10191d;font:600 17px system-ui,-apple-system,Roboto,Arial,sans-serif;text-decoration:none}
.alert{margin-top:16px;padding:14px;border-radius:10px;background:#4a210c;color:#ffd9c2;line-height:1.4}
.muted{color:#c4cfd4;line-height:1.45;margin:4px 0 12px}
.back{display:inline-flex;align-items:center;min-height:44px}
.card{background:#1b272d;border-radius:10px;padding:14px;margin-top:14px}.card h2{margin:0;display:flex;justify-content:space-between;gap:10px}
.card h2 b{color:#a3b1b8;font-size:15px}.card h2 b.on{color:#6fdba4}
.times{display:flex;gap:10px;margin-top:12px}.times label{flex:1;min-width:0;font-size:14px;color:#c4cfd4}
.times input{display:block;width:100%;height:52px;margin-top:4px;border:2px solid #60727b;border-radius:10px;background:#10191d;color:#fff;color-scheme:dark;font:600 18px system-ui,-apple-system,Roboto,Arial,sans-serif;padding:0 10px}
.use{display:flex;align-items:center;gap:12px;min-height:48px;margin-top:8px}.use input{width:24px;height:24px;margin:0;accent-color:#6fdba4}
.card .btn{margin-top:8px}.del{background:none;color:#ffb089;border:2px solid #ffb089;margin-top:10px}
.ok{background:#12402b;color:#c5f2da}</style></head><body>
<a class="back" href="/">Back to status</a><h1>Municipal schedules</h1>
<p class="muted">In Auto, the municipal motor can run during these times, every day, until the underground tank is full.</p>)HTML";

// Identifies a schedule by its contents, so an old page
// cannot change the wrong one after the list has moved.
static String scheduleKey(
    const MunicipalSchedule &schedule)
{
    char key[16];

    snprintf(
        key,
        sizeof(key),
        "%02u%02u%02u%02u%u",
        static_cast<unsigned>(schedule.startHour),
        static_cast<unsigned>(schedule.startMinute),
        static_cast<unsigned>(schedule.stopHour),
        static_cast<unsigned>(schedule.stopMinute),
        schedule.enabled ? 1U : 0U);

    return String(key);
}

static void addTimeInput(
    String &page,
    const char *label,
    const char *name,
    uint8_t hour,
    uint8_t minute)
{
    char value[8];

    snprintf(
        value,
        sizeof(value),
        "%02u:%02u",
        static_cast<unsigned>(hour),
        static_cast<unsigned>(minute));

    page += F("<label>");
    page += label;
    page += F("<input type='time' required name='");
    page += name;
    page += F("' value='");
    page += value;
    page += F("'></label>");
}

static void addScheduleFields(
    String &page,
    const MunicipalSchedule &schedule)
{
    page += F("<div class='times'>");

    addTimeInput(
        page,
        "Start",
        "start",
        schedule.startHour,
        schedule.startMinute);

    addTimeInput(
        page,
        "Stop",
        "stop",
        schedule.stopHour,
        schedule.stopMinute);

    page += F("</div><label class='use'><input type='checkbox' name='on' value='1'");

    if (schedule.enabled)
    {
        page += F(" checked");
    }

    page += F(">Use this schedule</label>");
}

static void handleSchedulesPage()
{
    const String result = diagnosticServer.arg("r");

    const uint8_t count =
        settingsManager.getScheduleCount();

    String page;
    page.reserve(4200 + count * 1000);

    page += FPSTR(SCHEDULES_HEAD);

    if (result == "added")
    {
        page += F("<div class='alert ok' role='status'>Schedule added.</div>");
    }
    else if (result == "saved")
    {
        page += F("<div class='alert ok' role='status'>Schedule saved.</div>");
    }
    else if (result == "deleted")
    {
        page += F("<div class='alert ok' role='status'>Schedule deleted.</div>");
    }
    else if (result == "time")
    {
        page += F("<div class='alert' role='status'>Not saved. Enter a start and a stop time that are different.</div>");
    }
    else if (result == "changed")
    {
        page += F("<div class='alert' role='status'>Nothing was changed, because the list had been updated since you opened it. Here is the latest list.</div>");
    }
    else if (result == "full")
    {
        page += F("<div class='alert' role='status'>The list is full. Delete a schedule first.</div>");
    }
    else if (result == "error")
    {
        page += F("<div class='alert' role='status'>Could not save. Nothing was changed.</div>");
    }

    if (count == 0)
    {
        page += F("<p class='muted'><b>No schedules yet.</b> The municipal motor will not run in Auto until you add one.</p>");
    }

    const int8_t active =
        municipalController.getActiveScheduleIndex();

    for (uint8_t i = 0; i < count; i++)
    {
        const MunicipalSchedule &schedule =
            settingsManager.getSchedule(i);

        const String number(
            static_cast<unsigned>(i + 1));

        const String key = scheduleKey(schedule);

        page += F("<div class='card'><h2>Schedule ");
        page += number;

        if (!schedule.enabled)
        {
            page += F("<b>Off</b>");
        }
        else if (i == active)
        {
            page += F("<b class='on'>Active now</b>");
        }
        else
        {
            page += F("<b class='on'>On</b>");
        }

        page += F("</h2><form method='POST' action='/schedule-save'><input type='hidden' name='n' value='");
        page += number;
        page += F("'><input type='hidden' name='k' value='");
        page += key;
        page += F("'>");

        addScheduleFields(page, schedule);

        page += F("<button class='btn'>Save schedule ");
        page += number;
        page += F("</button></form><form method='POST' action='/schedule-delete' onsubmit=\"return confirm('Delete schedule ");
        page += number;
        page += F("?')\"><input type='hidden' name='n' value='");
        page += number;
        page += F("'><input type='hidden' name='k' value='");
        page += key;
        page += F("'><button class='btn del'>Delete schedule ");
        page += number;
        page += F("</button></form></div>");
    }

    if (count < MAX_SAVED_MUNICIPAL_SCHEDULES)
    {
        const MunicipalSchedule suggestion =
        {
            6,
            0,
            6,
            30,
            true
        };

        page += F("<div class='card'><h2>Add a schedule</h2><form method='POST' action='/schedule-add'>");

        addScheduleFields(page, suggestion);

        page += F("<button class='btn'>Add schedule</button></form></div>");
    }
    else
    {
        page += F("<p class='muted'>You have the maximum of 6 schedules. Delete one to add another.</p>");
    }

    page += F("<p class='muted'>If the stop time is earlier than the start time, the schedule runs past midnight.</p></body></html>");

    diagnosticServer.sendHeader(
        "Cache-Control",
        "no-store");

    diagnosticServer.send(
        200,
        "text/html",
        page);
}

static void redirectToSchedules(
    const char *result)
{
    diagnosticServer.sendHeader(
        "Location",
        String("/schedules?r=") + result);

    diagnosticServer.send(
        303,
        "text/plain",
        "");
}

// Accepts HH:MM or HH:MM:SS, which is what a browser time
// field sends. Seconds are ignored.
static bool parseClockTime(
    const String &text,
    uint8_t &hour,
    uint8_t &minute)
{
    const size_t length = text.length();

    if (length != 5 && length != 8)
    {
        return false;
    }

    for (size_t i = 0; i < length; i++)
    {
        const bool separator = i == 2 || i == 5;

        if (
            separator
                ? text[i] != ':'
                : text[i] < '0' || text[i] > '9')
        {
            return false;
        }
    }

    hour =
        (text[0] - '0') * 10 + (text[1] - '0');

    minute =
        (text[3] - '0') * 10 + (text[4] - '0');

    return hour <= 23 && minute <= 59;
}

static bool readScheduleForm(
    MunicipalSchedule &schedule)
{
    if (
        !parseClockTime(
            diagnosticServer.arg("start"),
            schedule.startHour,
            schedule.startMinute) ||
        !parseClockTime(
            diagnosticServer.arg("stop"),
            schedule.stopHour,
            schedule.stopMinute))
    {
        return false;
    }

    schedule.enabled =
        diagnosticServer.arg("on") == "1";

    return
        schedule.startHour != schedule.stopHour ||
        schedule.startMinute != schedule.stopMinute;
}

// Finds the schedule that the page was showing.
static bool findRequestedSchedule(
    uint8_t &index)
{
    const String number = diagnosticServer.arg("n");

    if (
        number.length() != 1 ||
        number[0] < '1' ||
        number[0] > '9')
    {
        return false;
    }

    index = number[0] - '1';

    return
        index < settingsManager.getScheduleCount() &&
        scheduleKey(
            settingsManager.getSchedule(index)) ==
            diagnosticServer.arg("k");
}

static void finishScheduleChange(
    bool changed,
    const char *successResult)
{
    if (
        !changed ||
        !settingsManager.saveSchedules())
    {
        settingsManager.restoreSavedSchedules();

        redirectToSchedules("error");
        return;
    }

    // An OLED screen that was editing a schedule may now point
    // at a different one, so send it back to the list.
    if (
        currentScreen == UIScreen::SCHEDULE_ACTIONS ||
        currentScreen == UIScreen::SCHEDULE_EDITOR ||
        currentScreen ==
            UIScreen::SCHEDULE_SAVE_CONFIRM)
    {
        currentScreen = UIScreen::SCHEDULE_LIST;
    }

    selectedScheduleItem = 0;
    displayRefreshRequired = true;

    redirectToSchedules(successResult);
}

static void handleScheduleAdd()
{
    MunicipalSchedule schedule;

    if (!readScheduleForm(schedule))
    {
        redirectToSchedules("time");
        return;
    }

    if (
        settingsManager.getScheduleCount() >=
        MAX_SAVED_MUNICIPAL_SCHEDULES)
    {
        redirectToSchedules("full");
        return;
    }

    finishScheduleChange(
        settingsManager.addSchedule(schedule),
        "added");
}

static void handleScheduleSave()
{
    uint8_t index = 0;

    if (!findRequestedSchedule(index))
    {
        redirectToSchedules("changed");
        return;
    }

    MunicipalSchedule schedule;

    if (!readScheduleForm(schedule))
    {
        redirectToSchedules("time");
        return;
    }

    finishScheduleChange(
        settingsManager.setSchedule(
            index,
            schedule),
        "saved");
}

static void handleScheduleDelete()
{
    uint8_t index = 0;

    if (!findRequestedSchedule(index))
    {
        redirectToSchedules("changed");
        return;
    }

    finishScheduleChange(
        settingsManager.deleteSchedule(index),
        "deleted");
}

static void redirectToSettings(
    const char *result)
{
    diagnosticServer.sendHeader(
        "Location",
        String("/settings?r=") + result);

    diagnosticServer.send(
        303,
        "text/plain",
        "");
}

// Accepts only plain digits within the allowed range.
static bool parseSetting(
    const String &text,
    uint16_t minimum,
    uint16_t maximum,
    uint16_t &result)
{
    if (text.length() < 1 || text.length() > 3)
    {
        return false;
    }

    uint16_t value = 0;

    for (uint8_t i = 0; i < text.length(); i++)
    {
        if (text[i] < '0' || text[i] > '9')
        {
            return false;
        }

        value = value * 10 + (text[i] - '0');
    }

    if (
        value < minimum ||
        value > maximum)
    {
        return false;
    }

    result = value;

    return true;
}

static void handleSaveLimits()
{
    uint16_t ohMinutes = 0;
    uint16_t municipalMinutes = 0;
    uint16_t delaySeconds = 0;

    if (
        !parseSetting(
            diagnosticServer.arg("oh"),
            MIN_RUNTIME_MINUTES,
            MAX_RUNTIME_MINUTES,
            ohMinutes) ||
        !parseSetting(
            diagnosticServer.arg("mun"),
            MIN_RUNTIME_MINUTES,
            MAX_RUNTIME_MINUTES,
            municipalMinutes) ||
        !parseSetting(
            diagnosticServer.arg("wait"),
            MIN_AUTO_START_DELAY_S,
            MAX_AUTO_START_DELAY_S,
            delaySeconds))
    {
        redirectToSettings("range");
        return;
    }

    const uint16_t previousOH =
        settingsManager.getOHRuntimeMinutes();

    const uint16_t previousMunicipal =
        settingsManager.getMunicipalRuntimeMinutes();

    const uint16_t previousDelay =
        settingsManager.getAutoStartDelaySeconds();

    settingsManager.setOHRuntimeMinutes(ohMinutes);
    settingsManager.setMunicipalRuntimeMinutes(
        municipalMinutes);
    settingsManager.setAutoStartDelaySeconds(
        delaySeconds);

    const bool saved =
        settingsManager.saveRuntimeLimits() &&
        settingsManager.saveAutoStartDelay();

    if (!saved)
    {
        // Put back the previous values, in memory and storage.
        settingsManager.setOHRuntimeMinutes(previousOH);
        settingsManager.setMunicipalRuntimeMinutes(
            previousMunicipal);
        settingsManager.setAutoStartDelaySeconds(
            previousDelay);
        settingsManager.saveRuntimeLimits();

        redirectToSettings("error");
        return;
    }

    displayRefreshRequired = true;

    redirectToSettings("saved");
}

static uint8_t daysInMonth(
    uint16_t year,
    uint8_t month);

// Accepts YYYY-MM-DDTHH:MM or YYYY-MM-DDTHH:MM:SS, which is
// what a browser date and time field sends.
static bool parseDateTime(
    const String &text,
    uint16_t (&parts)[6])
{
    static const char FORMAT[] =
        "dddd-dd-ddTdd:dd:dd";

    const size_t length = text.length();

    if (length != 16 && length != 19)
    {
        return false;
    }

    uint8_t part = 0;

    for (uint8_t i = 0; i < 6; i++)
    {
        parts[i] = 0;
    }

    for (size_t i = 0; i < length; i++)
    {
        if (FORMAT[i] != 'd')
        {
            if (text[i] != FORMAT[i])
            {
                return false;
            }

            part++;
            continue;
        }

        if (text[i] < '0' || text[i] > '9')
        {
            return false;
        }

        parts[part] =
            parts[part] * 10 + (text[i] - '0');
    }

    return
        parts[0] >= 2024 && parts[0] <= 2099 &&
        parts[1] >= 1 && parts[1] <= 12 &&
        parts[2] >= 1 &&
        parts[2] <= daysInMonth(parts[0], parts[1]) &&
        parts[3] <= 23 &&
        parts[4] <= 59 &&
        parts[5] <= 59;
}

static void handleSaveTime()
{
    uint16_t parts[6];

    if (!parseDateTime(
            diagnosticServer.arg("dt"),
            parts))
    {
        redirectToSettings("badtime");
        return;
    }

    const DateTime requested(
        parts[0],
        parts[1],
        parts[2],
        parts[3],
        parts[4],
        parts[5]);

    rtcManager.setDateTime(requested);

    // Read the clock back, so a failed write is not
    // reported as saved.
    const uint32_t elapsed =
        rtcManager.now().unixtime() -
        requested.unixtime();

    displayRefreshRequired = true;

    redirectToSettings(
        elapsed <= 2
            ? "clock"
            : "error");
}

static void handleClearLock()
{
    if (
        controller.isOHTimeoutLocked() &&
        !controller.clearOHTimeoutLock())
    {
        redirectToSettings("error");
        return;
    }

    displayRefreshRequired = true;

    redirectToSettings("cleared");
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

    diagnosticServer.on(
        "/data",
        HTTP_GET,
        handleStatusData);

    diagnosticServer.on(
        "/schedules",
        HTTP_GET,
        handleSchedulesPage);

    diagnosticServer.on(
        "/schedule-add",
        HTTP_POST,
        handleScheduleAdd);

    diagnosticServer.on(
        "/schedule-save",
        HTTP_POST,
        handleScheduleSave);

    diagnosticServer.on(
        "/schedule-delete",
        HTTP_POST,
        handleScheduleDelete);

    diagnosticServer.on(
        "/history",
        HTTP_GET,
        handleHistoryPage);

    diagnosticServer.on(
        "/clear-log",
        HTTP_POST,
        handleClearLog);

    diagnosticServer.on(
        "/settings",
        HTTP_GET,
        handleSettingsPage);

    // Changes are accepted only as POST, so opening or
    // reloading a link can never clear the lock.
    diagnosticServer.on(
        "/limits",
        HTTP_POST,
        handleSaveLimits);

    diagnosticServer.on(
        "/clear-lock",
        HTTP_POST,
        handleClearLock);

    diagnosticServer.on(
        "/time",
        HTTP_POST,
        handleSaveTime);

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

    historyManager.begin();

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
        : editedRuntimeType == 1
            ? settingsManager.getMunicipalRuntimeMinutes()
            : settingsManager.getAutoStartDelaySeconds();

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

    const int minimum =
        editedRuntimeType == 2
            ? MIN_AUTO_START_DELAY_S
            : MIN_RUNTIME_MINUTES;

    const int maximum =
        editedRuntimeType == 2
            ? MAX_AUTO_START_DELAY_S
            : MAX_RUNTIME_MINUTES;

    if (newValue < minimum)
    {
        newValue = maximum;
    }
    else if (newValue > maximum)
    {
        newValue = minimum;
    }

    editedRuntimeMinutes =
        static_cast<uint16_t>(newValue);

    displayRefreshRequired = true;
}

static bool saveEditedRuntimeLimit()
{
    if (editedRuntimeType == 2)
    {
        return
            settingsManager.setAutoStartDelaySeconds(
                editedRuntimeMinutes) &&
            settingsManager.saveAutoStartDelay();
    }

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
    // Clear OH runtime lock confirmation
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::DIAGNOSTICS_LOCK_CLEAR)
    {
        if (direction != 0)
        {
            clearLockSelected =
                !clearLockSelected;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            if (clearLockSelected)
            {
                controller.clearOHTimeoutLock();

                // Show the result on the locks page.
                currentScreen =
                    UIScreen::DIAGNOSTICS_LOCKS;
            }
            else
            {
                currentScreen =
                    UIScreen::DIAGNOSTICS_MENU;
            }

            displayRefreshRequired = true;
        }

        return;
    }

    // While the OH runtime lock is active, pressing the
    // knob on the locks page offers to clear it.
    if (
        currentScreen ==
            UIScreen::DIAGNOSTICS_LOCKS &&
        buttonPressed &&
        controller.isOHTimeoutLocked())
    {
        clearLockSelected = false;

        currentScreen =
            UIScreen::DIAGNOSTICS_LOCK_CLEAR;

        displayRefreshRequired = true;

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
            else if (selectedRuntimeLimitItem == 2)
            {
                startRuntimeLimitEditor(2);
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
        settingsManager.getMunicipalRuntimeMinutes(),
        settingsManager.getAutoStartDelaySeconds());
    break;

case UIScreen::SETTINGS_LIMIT_EDITOR:
    if (editedRuntimeType == 2)
    {
        oled.showRuntimeLimitEditor(
            "POWER WAIT",
            editedRuntimeMinutes,
            "AUTO wait at power on",
            " sec");
    }
    else
    {
        oled.showRuntimeLimitEditor(
            editedRuntimeType == 0
                ? "OH MAX RUNTIME"
                : "MUNICIPAL MAX",
            editedRuntimeMinutes);
    }
    break;

case UIScreen::SETTINGS_LIMIT_CONFIRM:
    if (editedRuntimeType == 2)
    {
        oled.showRuntimeLimitSaveConfirmation(
            "Power wait",
            editedRuntimeMinutes,
            saveRuntimeLimitSelected,
            " seconds");
    }
    else
    {
        oled.showRuntimeLimitSaveConfirmation(
            editedRuntimeType == 0
                ? "OH Pump"
                : "Municipal",
            editedRuntimeMinutes,
            saveRuntimeLimitSelected);
    }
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

case UIScreen::DIAGNOSTICS_LOCK_CLEAR:

    oled.showLockClearConfirmation(
        clearLockSelected);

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

    // Records pump runs. It never controls the relays.
    historyManager.update(
        manualModeActive);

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

    // Hold the pumps off after power returns until every probe
    // has been steady for SENSOR_DEBOUNCE_MS and the optional
    // wait has passed. Runs once per restart.
    static bool powerOnDelayDone = false;

    if (
        !powerOnDelayDone &&
        sensors.isReady() &&
        millis() >=
            settingsManager.getAutoStartDelaySeconds() *
                1000UL)
    {
        powerOnDelayDone = true;

        controller.skipNextStartConfirmation();

        Serial.println(
            "Power-on checks complete - AUTO control active.");
    }

    if (powerOnDelayDone)
    {
        controller.update();

        municipalController.update();
    }
    else
    {
        relayManager.allOff();
    }

    handleEncoder();

    updateDisplay();
}