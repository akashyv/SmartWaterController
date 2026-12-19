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
    SCHEDULE_DELETE_CONFIRM,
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
static bool deleteScheduleSelected = false;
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
static constexpr uint8_t RUNTIME_LIMIT_ITEM_COUNT = 5;

static uint8_t selectedRuntimeLimitItem = 0;
// 0 = OH runtime, 1 = municipal runtime,
// 2 = AUTO start delay, 3 = probe time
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

//==================================================
// Web pages: shared look and navigation
//==================================================

// The phone keeps this file, so each page only has to send
// its own content. Change ?v= in beginPage() after editing it.
static const char STYLE_CSS[] PROGMEM = R"CSS(*{box-sizing:border-box}
body{margin:0;background:#10191d;color:#e8eef0;color-scheme:dark;font:16px/1.45 system-ui,-apple-system,Roboto,Arial,sans-serif}
main{max-width:480px;margin:0 auto;padding:18px 16px 100px}
h1{font-size:22px;line-height:1.3;margin:0}h2{font-size:17px;margin:0}p{margin:0}a{color:#7cc8f5}
button,input{font:inherit}:focus-visible{outline:3px solid #7cc8f5;outline-offset:2px}[hidden]{display:none!important}
.top,.row,.f,.sch{display:flex;justify-content:space-between;align-items:center;gap:12px}
.muted{color:#b4c0c6;font-size:15px;margin-top:4px}
.card{background:#1b272d;border-radius:12px;padding:16px;margin-top:12px}
.msg{border-radius:10px;padding:12px 14px;margin-top:12px;background:#12402b;color:#c5f2da}.msg.bad{background:#4a210c;color:#ffd9c2}
.btn{display:flex;align-items:center;justify-content:center;width:100%;min-height:50px;margin-top:14px;border:2px solid #e8eef0;border-radius:10px;background:#e8eef0;color:#10191d;font-weight:600;text-decoration:none;cursor:pointer}
.alt{background:none;color:#e8eef0;border-color:#60727b}.del{background:none;color:#ffb089;border-color:#ffb089}.warnb{background:#ffb089;border-color:#ffb089}
.now{background:#1b272d;border-radius:12px;padding:16px;margin-top:14px}.now b{display:block;font-size:21px;line-height:1.3}.now span{color:#d5dee2}
.now.run{background:#12402b}.now.warn{background:#4a210c}.now .btn{margin-top:12px}
.two{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-top:12px}.two>*{background:#1b272d;border-radius:12px;padding:14px;min-width:0}
.two small{display:block;font-size:14px;color:#b4c0c6}.two b{display:block;font-size:24px;line-height:1.3}
.tank{position:relative;overflow:hidden;min-height:112px}.tank i{position:absolute;left:0;right:0;bottom:0;height:0;background:#1d567c;border-top:3px solid #7cc8f5;transition:height .6s}
.tank small,.tank b{position:relative}.tank small{color:#d5dee2}.bad{color:#ffb089!important}.on{color:#6fdba4!important}
.row{min-height:38px;border-bottom:1px solid #2f3e45;font-size:15px}.row:last-child{border:0}.row span{color:#b4c0c6}.row b{text-align:right}
summary{display:flex;align-items:center;min-height:44px;color:#7cc8f5;cursor:pointer;list-style:none}summary::-webkit-details-marker{display:none}
summary::after{content:"";width:8px;height:8px;margin:-4px 4px 0 auto;border:solid;border-width:0 2px 2px 0;transform:rotate(45deg)}details[open]>summary::after{transform:rotate(225deg);margin-top:4px}
.old{opacity:.45}
.f{margin-top:12px}.n{display:flex;gap:6px}.n button,.n input{width:46px;height:48px;border:2px solid #60727b;border-radius:10px;background:#10191d;color:#fff;font-size:22px;text-align:center;padding:0}
.n input{width:62px;font-size:19px;font-weight:700;-moz-appearance:textfield}.n input::-webkit-inner-spin-button{-webkit-appearance:none}
.t{display:block;width:100%;height:50px;margin-top:4px;border:2px solid #60727b;border-radius:10px;background:#10191d;color:#fff;padding:0 10px;font-weight:600}
.times{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-top:6px}.times label{font-size:14px;color:#b4c0c6;min-width:0}
.sch b{display:block;font-size:20px;line-height:1.3}.sch form{display:flex}
.sw{width:60px;height:44px;border:0;background:none;padding:6px 2px;cursor:pointer}.sw::before{content:"";display:block;height:32px;border-radius:16px;background:radial-gradient(circle at 16px 16px,#fff 11px,transparent 12px) #60727b}
.sw[aria-checked=true]::before{background:radial-gradient(circle at 40px 16px,#fff 11px,transparent 12px) #1f9a61}
.two a{display:block;color:#b4c0c6;text-decoration:none;border:2px solid #1b272d}.two a b{color:#7cc8f5}.two a[aria-current]{border-color:#7cc8f5}.two a[aria-current] small{color:#fff}
.day{margin:20px 0 2px;color:#b4c0c6;font-size:15px}.log{padding:10px 0;border-bottom:1px solid #2f3e45}.log div{display:flex;justify-content:space-between;font-weight:600}.log span{font-size:15px;color:#b4c0c6}
nav{position:fixed;left:0;right:0;bottom:0;background:#1b272d;border-top:1px solid #2f3e45;padding-bottom:env(safe-area-inset-bottom)}nav div{display:flex;max-width:480px;margin:0 auto}
nav a{flex:1;display:flex;flex-direction:column;align-items:center;justify-content:center;min-height:60px;color:#b4c0c6;font-size:13px;text-decoration:none}nav a[aria-current]{color:#7cc8f5;font-weight:600}
nav svg{width:24px;height:24px;fill:none;stroke:currentColor;stroke-width:2;stroke-linecap:round;stroke-linejoin:round}
@media(prefers-reduced-motion:reduce){*{transition:none!important}})CSS";

enum class WebTab : uint8_t
{
    STATUS,
    SCHEDULES,
    HISTORY,
    SETTINGS
};

static void handleStyle()
{
    diagnosticServer.sendHeader(
        "Cache-Control",
        "max-age=604800");

    diagnosticServer.send_P(
        200,
        "text/css",
        STYLE_CSS);
}

static void beginPage(
    String &page,
    const char *title)
{
    page += F("<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1,viewport-fit=cover'><meta name='theme-color' content='#10191d'><title>");
    page += title;
    page += F("</title><link rel='stylesheet' href='/style.css?v=2'></head><body><main>");
}

static void addTab(
    String &page,
    bool current,
    const char *address,
    const char *label,
    const char *icon)
{
    page += F("<a href='");
    page += address;
    page += current
        ? F("' aria-current='page'>")
        : F("'>");
    page += F("<svg viewBox='0 0 24 24' aria-hidden='true'>");
    page += icon;
    page += F("</svg>");
    page += label;
    page += F("</a>");
}

static void sendPage(
    String &page,
    WebTab tab)
{
    page += F("</main><nav aria-label='Main'><div>");

    addTab(
        page,
        tab == WebTab::STATUS,
        "/",
        "Status",
        "<path d='M12 3s7 7.5 7 12a7 7 0 0 1-14 0c0-4.5 7-12 7-12z'/>");

    addTab(
        page,
        tab == WebTab::SCHEDULES,
        "/schedules",
        "Schedules",
        "<circle cx='12' cy='12' r='9'/><path d='M12 7v5l3 2'/>");

    addTab(
        page,
        tab == WebTab::HISTORY,
        "/history",
        "History",
        "<path d='M5 6h14M5 12h14M5 18h9'/>");

    addTab(
        page,
        tab == WebTab::SETTINGS,
        "/settings",
        "Settings",
        "<path d='M4 8h9M19 8h1M4 16h1M11 16h9'/><circle cx='16' cy='8' r='3'/><circle cx='8' cy='16' r='3'/>");

    page += F("</div></nav></body></html>");

    diagnosticServer.sendHeader(
        "Cache-Control",
        "no-store");

    diagnosticServer.send(
        200,
        "text/html",
        page);
}

static void addMessage(
    String &page,
    bool success,
    const char *text)
{
    page += success
        ? F("<p class='msg' role='status'>")
        : F("<p class='msg bad' role='alert'>");
    page += text;
    page += F("</p>");
}

//==================================================
// Web status
//==================================================

// The page asks only for /data every 2 seconds, and stops
// asking while the phone is showing something else.
static const char STATUS_BODY[] PROGMEM = R"HTML(<div class="top"><h1 id="mode">Connecting</h1><span id="time"></span></div>
<p class="msg bad" id="lost" role="alert" hidden>No connection to the controller. These readings may be old.</p>
<div id="live" class="old">
<div class="now warn" id="clk" role="alert" hidden><b id="ch">Set the clock</b><span id="cs">The clock stopped, so schedules are paused. Set the time, and check the clock battery.</span><a class="btn warnb" id="cb" href="/settings">Go to clock</a></div>
<div class="now" id="now" role="status"><b id="h">Reading the tanks</b><span id="s"></span><a class="btn warnb" id="fix" href="/settings" hidden>Go to lock reset</a></div>
<div class="two"><div class="tank"><i id="ohl"></i><small>Overhead tank</small><b id="oh">-</b></div>
<div class="tank"><i id="ugl"></i><small>Underground tank</small><b id="ug">-</b></div></div>
<div class="two"><div><small>UG tank motor</small><b id="m0">-</b><small id="t0"></small></div>
<div><small>Municipal motor</small><b id="m1">-</b><small id="t1"></small></div></div>
<div class="card" style="padding:6px 16px"><div class="row"><span>Municipal schedule</span><b id="sch">-</b></div></div>
<details class="card" style="padding:6px 16px"><summary id="dt">Probes and locks</summary>
<div class="row"><span>Overhead top probe</span><b id="p0">-</b></div><div class="row"><span>Overhead middle probe</span><b id="p1">-</b></div>
<div class="row"><span>Underground top probe</span><b id="p2">-</b></div><div class="row"><span>Underground middle probe</span><b id="p3">-</b></div>
<div class="row"><span>UG tank motor lock</span><b id="l0">-</b></div><div class="row"><span>Waiting for underground refill</span><b id="l1">-</b></div>
<div class="row"><span>Municipal motor lock</span><b id="l2">-</b></div><div class="row"><span>Municipal probe fault</span><b id="l3">-</b></div></details></div>
<script>
var T=["Empty","Normal","Full","Fault"],H=["6px","38%","100%","6px"],w=0,x=null;
function E(i){return document.getElementById(i)}
function S(i,t,c){var e=E(i);if(e.textContent!=t)e.textContent=t;e.className=c||""}
function tank(i,v){S(i,T[v],v==3?"bad":"");E(i+"l").style.height=H[v]}
function ago(s){return s<60?"for "+s+" sec":s<3600?"for "+Math.floor(s/60)+" min":"for "+Math.floor(s/3600)+" hr "+Math.floor(s%3600/60)+" min"}
function motor(i,on,s){S("m"+i,on?"On":"Off",on?"on":"");E("t"+i).textContent=on?ago(s):""}
function lock(i,v,a,b){S("l"+i,v?a:b,v?"bad":"")}
function say(d){
if(d.man)return["warn","Both motors stay on","Manual mode has no safety stops. Switch to Auto before you leave."];
if(!d.rdy)return["","Checking the probes","This takes a few seconds after power-on."];
if(d.ohl)return["warn","UG tank motor is locked","The overhead tank did not fill in time. Check the pump, pipe and probes, then clear the lock."];
if(d.oh==3||d.ug==3)return["warn",(d.oh==3?"Overhead":"Underground")+" probe problem","The top probe is wet but the middle one is dry. Check the wires and probes."];
if(d.main&&d.mun)return["run","Both tanks are filling","Each motor stops when its tank is full."];
if(d.main)return["run","Filling the overhead tank","The motor stops when the tank is full."];
if(d.mun)return["run","Filling the underground tank","The motor stops when the tank is full."];
if(d.muf)return["warn","Municipal motor is locked","A probe fault stopped it. It can run again at the next schedule."];
if(d.mul)return["warn","Municipal motor is locked","It reached its time limit. It can run again at the next schedule."];
if(d.ref)return["","Waiting for underground water",d.oh==2?"The overhead tank is full.":"The UG tank motor can start once the underground tank is full."];
return["","Motors are off",d.oh==2?"The overhead tank is full.":d.oh==1?"The overhead tank has water.":""]}
function show(d){
S("mode",d.man?"Manual mode":"Auto mode");E("time").textContent=d.time;
var a=say(d);E("now").className="now "+a[0];E("h").textContent=a[1];E("s").textContent=a[2];E("fix").hidden=!d.ohl||!!d.man;
tank("oh",d.oh);tank("ug",d.ug);motor(0,d.main,d.ms);motor(1,d.mun,d.us);
E("clk").hidden=!!d.clk;if(d.noc){E("ch").textContent="Clock not found";E("cs").textContent="Schedules are paused. Check the four wires of the clock module. Manual mode and the UG tank motor still work."}else{E("ch").textContent="Set the clock";E("cs").textContent="The clock stopped, so schedules are paused. Set the time, and check the clock battery."}E("cb").hidden=!!d.noc;S("sch",!d.clk?"Paused":d.sch?"Active until "+d.till:d.nxt?"Next at "+d.nxt:"None set",!d.clk?"bad":d.sch?"on":"");
[d.oht,d.ohm,d.ugt,d.ugm].forEach(function(v,i){S("p"+i,v?"Wet":"Dry")});
lock(0,d.ohl,"Locked","Clear");lock(1,d.ref,"Yes","No");lock(2,d.mul,"Locked","Clear");lock(3,d.muf,"Yes","No");
E("lost").hidden=true;E("live").className=""}
function lost(){E("live").className="old";E("lost").hidden=false}
function later(){clearTimeout(w);w=setTimeout(go,2000)}
function go(){if(document.hidden||x)return;x=new XMLHttpRequest();x.open("GET","/data");x.timeout=4000;
x.onload=function(){try{show(JSON.parse(x.responseText))}catch(e){lost()}};x.onerror=x.ontimeout=lost;x.onloadend=function(){x=null;later()};x.send()}
document.addEventListener("visibilitychange",function(){if(!document.hidden)go()});go();
</script>)HTML";

static void handleDiagnosticPage()
{
    String page;
    page.reserve(
        sizeof(STATUS_BODY) + 1600);

    beginPage(page, "Smart Water Controller");

    page += FPSTR(STATUS_BODY);

    sendPage(page, WebTab::STATUS);
}

// Fills in when the active schedule stops, or when the next
// enabled one starts. Leaves both empty if there is neither.
static void describeSchedules(
    const DateTime &now,
    char (&until)[6],
    char (&next)[6])
{
    until[0] = '\0';
    next[0] = '\0';

    if (!rtcManager.isTimeValid())
    {
        return;
    }

    const int8_t active =
        municipalController.getActiveScheduleIndex();

    if (
        active >= 0 &&
        active < settingsManager.getScheduleCount())
    {
        const MunicipalSchedule &schedule =
            settingsManager.getSchedule(active);

        snprintf(
            until,
            sizeof(until),
            "%02u:%02u",
            schedule.stopHour % 24U,
            schedule.stopMinute % 60U);
        return;
    }

    const int nowMinutes =
        now.hour() * 60 + now.minute();

    int nearest = 24 * 60 + 1;

    for (
        uint8_t i = 0;
        i < settingsManager.getScheduleCount();
        i++)
    {
        const MunicipalSchedule &schedule =
            settingsManager.getSchedule(i);

        const int startMinutes =
            schedule.startHour * 60 +
            schedule.startMinute;

        int wait = startMinutes - nowMinutes;

        if (wait <= 0)
        {
            wait += 24 * 60;
        }

        if (schedule.enabled && wait < nearest)
        {
            nearest = wait;

            snprintf(
                next,
                sizeof(next),
                "%02u:%02u",
                schedule.startHour % 24U,
                schedule.startMinute % 60U);
        }
    }
}

static void handleStatusData()
{
    const DateTime now = rtcManager.now();

    char until[6];
    char next[6];

    describeSchedules(now, until, next);

    char json[450];

    // Tank values: 0 EMPTY, 1 NORMAL, 2 FULL, 3 FAULT.
    // Schedule: 0 means none is active.
    snprintf(
        json,
        sizeof(json),
        "{\"man\":%d,\"noc\":%d,\"clk\":%d,\"time\":\"%02u:%02u:%02u\","
        "\"oh\":%d,\"oht\":%d,\"ohm\":%d,"
        "\"ug\":%d,\"ugt\":%d,\"ugm\":%d,"
        "\"main\":%d,\"mun\":%d,\"sch\":%d,"
        "\"ohl\":%d,\"ref\":%d,\"mul\":%d,\"muf\":%d,"
        "\"rdy\":%d,\"ohr\":%u,\"mur\":%u,\"wait\":%u,"
        "\"ms\":%lu,\"us\":%lu,\"till\":\"%s\",\"nxt\":\"%s\"}",
        manualModeActive ? 1 : 0,
        rtcManager.isFound() ? 0 : 1,
        rtcManager.isTimeValid() ? 1 : 0,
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
            settingsManager.getAutoStartDelaySeconds()),
        static_cast<unsigned long>(
            historyManager.getRunningSeconds(
                PumpId::MOTOR)),
        static_cast<unsigned long>(
            historyManager.getRunningSeconds(
                PumpId::MUNICIPAL)),
        until,
        next);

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

static const char SETTINGS_SCRIPT[] PROGMEM = R"HTML(<script>
function step(i,d){var e=document.getElementById(i),v=(parseInt(e.value,10)||0)+d;e.value=Math.max(+e.min,Math.min(+e.max,v))}
function p(n){return(n<10?"0":"")+n}
function phone(){var d=new Date(),e=document.getElementById("dt");
e.value=d.getFullYear()+"-"+p(d.getMonth()+1)+"-"+p(d.getDate())+"T"+p(d.getHours())+":"+p(d.getMinutes())+":"+p(d.getSeconds());e.form.submit()}
(function(){var e=document.getElementById("dt"),m=/(\d+)-(\d+)-(\d+)T(\d+):(\d+):?(\d*)/.exec(e.defaultValue);if(!m)return;
var s=Math.abs(new Date(m[1],m[2]-1,m[3],m[4],m[5],m[6]||0)-new Date())/1000;
document.getElementById("cmp").textContent=s<60?"Matches this phone.":s<5400?"About "+Math.round(s/60)+" min different from this phone.":"Different from this phone. Please set it."})()
</script>)HTML";

static void addRuntimeField(
    String &page,
    const char *id,
    const char *label,
    uint16_t value,
    uint16_t minimum,
    uint16_t maximum,
    uint8_t step = 5)
{
    const String change = String(step);

    page += F("<div class='f'><label for='");
    page += id;
    page += F("'>");
    page += label;
    page += F("</label><div class='n'><button type='button' aria-label='Less' onclick=\"step('");
    page += id;
    page += F("',-");
    page += change;
    page += F(")\">&minus;</button><input type='number' inputmode='numeric' min='");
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
    page += F("',");
    page += change;
    page += F(")\">+</button></div></div>");
}

static void addClearLockCard(
    String &page)
{
    page += F("<section class='card'><h2 class='bad'>UG tank motor is locked</h2><p class='muted'>The overhead tank did not fill in time. Check the pump, pipe and probes first. In Auto, the motor can start within seconds of clearing this.</p>");
    page += F("<form method='POST' action='/clear-lock' onsubmit=\"return confirm('Have you checked the pump, pipe and probes? The UG tank motor may start.')\">");
    page += F("<button class='btn warnb'>Clear lock</button></form></section>");
}

static void addClockCard(
    String &page,
    const DateTime &now)
{
    char dateText[40];
    char clockText[24];

    snprintf(
        dateText,
        sizeof(dateText),
        "%02u:%02u, %02u-%02u-%04u",
        static_cast<unsigned>(now.hour()),
        static_cast<unsigned>(now.minute()),
        static_cast<unsigned>(now.day()),
        static_cast<unsigned>(now.month()),
        static_cast<unsigned>(now.year()));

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

    page += F("<form class='card' method='POST' action='/time'><div class='top'><h2>Clock</h2><b>");
    page += dateText;
    page += F("</b></div>");

    if (!rtcManager.isTimeValid())
    {
        page += rtcManager.isFound()
            ? F("<p class='bad'>The clock stopped, so schedules are paused. Set the time, and check the clock battery.</p>")
            : F("<p class='bad'>The clock was not found, so schedules are paused. Check its four wires. The time can be set once it is found.</p>");
    }

    page += F("<p class='muted'><span id='cmp'></span> Schedules follow this clock, so changing it can start or stop the municipal motor.</p><button class='btn alt' type='button' onclick='phone()'>Use this phone's time</button><details><summary>Set it by hand</summary><input class='t' id='dt' name='dt' type='datetime-local' step='1' min='2024-01-01T00:00' max='2099-12-31T23:59' aria-label='Date and time' required value='");
    page += clockText;
    page += F("'><button class='btn alt'>Save date and time</button></details></form>");
}

static void handleSettingsPage()
{
    const String result = diagnosticServer.arg("r");

    const DateTime now = rtcManager.now();

    String page;
    page.reserve(8000);

    beginPage(page, "Settings");

    page += F("<h1>Settings</h1>");

    if (result == "saved")
    {
        addMessage(page, true, "Settings saved.");
    }
    else if (result == "cleared")
    {
        addMessage(page, true, "UG tank motor lock cleared.");
    }
    else if (result == "clock")
    {
        addMessage(page, true, "Date and time saved.");
    }
    else if (result == "range")
    {
        addMessage(page, false, "Not saved. Use whole numbers: 5 to 180 minutes for the limits, 0 to 120 seconds for the wait, 1 to 30 seconds for the probe time.");
    }
    else if (result == "badtime")
    {
        addMessage(page, false, "Date and time not saved. Enter a full date and time from 2024 to 2099.");
    }
    else if (result == "error")
    {
        addMessage(page, false, "Could not save. Nothing was changed.");
    }

    // A lock needs attention, so it comes first.
    if (controller.isOHTimeoutLocked())
    {
        addClearLockCard(page);
    }

    if (!rtcManager.isTimeValid())
    {
        addClockCard(page, now);
    }

    page += F("<form class='card' method='POST' action='/limits'><h2>Longest run time, in minutes</h2><p class='muted'>In Auto, a motor that runs longer than this is switched off.</p>");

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

    page += F("<h2 style='margin-top:22px'>After a power cut</h2><p class='muted'>Extra time Auto waits before starting a motor. 0 means no extra wait.</p>");

    addRuntimeField(
        page,
        "wait",
        "Wait, seconds",
        settingsManager.getAutoStartDelaySeconds(),
        MIN_AUTO_START_DELAY_S,
        MAX_AUTO_START_DELAY_S);

    page += F("<h2 style='margin-top:22px'>Probe time</h2><p class='muted'>How long a probe must stay wet or dry before it counts. Shorter reacts faster. Longer ignores more splashes.</p>");

    addRuntimeField(
        page,
        "probe",
        "Time, seconds",
        settingsManager.getProbeTimeSeconds(),
        MIN_PROBE_TIME_S,
        MAX_PROBE_TIME_S,
        1);

    page += F("<button class='btn'>Save settings</button></form>");

    if (rtcManager.isTimeValid())
    {
        addClockCard(page, now);
    }

    page += FPSTR(SETTINGS_SCRIPT);

    sendPage(page, WebTab::SETTINGS);
}

//==================================================
// Web history: past pump runs
//==================================================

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

    const String result = diagnosticServer.arg("r");

    String page;
    page.reserve(3400 + count * 170);

    beginPage(page, "Motor history");

    page += F("<h1>Motor history</h1>");

    if (result == "cleared")
    {
        addMessage(page, true, "Log cleared.");
    }
    else if (result == "error")
    {
        addMessage(page, false, "Could not clear the log.");
    }

    page += F("<div class='two'>");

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
            ? F("' aria-current='true'><small>")
            : F("'><small>");

        page += NAMES[id];
        page += F("</small><b>");

        addDuration(page, seconds);

        page += F("</b>");
        page += String(static_cast<unsigned>(runs));

        page += runs == 1
            ? F(" run today</a>")
            : F(" runs today</a>");
    }

    page += F("</div>");

    if (count == 0)
    {
        page += F("<div class='card'><h2>No runs yet</h2><p class='muted'>Each ");
        page += NAMES[selected];
        page += F(" run of 3 seconds or more will appear here.</p></div>");
    }

    uint32_t shownDay = 0;

    for (uint8_t i = 0; i < count; i++)
    {
        const RunRecord record =
            historyManager.getRecord(
                selectedPump,
                i);

        const DateTime start(record.startTime);

        const uint32_t day =
            record.startTime / 86400UL;

        if (i == 0 || day != shownDay)
        {
            shownDay = day;

            page += F("<h2 class='day'>");

            if (day == today)
            {
                page += F("Today");
            }
            else if (day + 1 == today)
            {
                page += F("Yesterday");
            }
            else
            {
                char dayText[24];

                snprintf(
                    dayText,
                    sizeof(dayText),
                    "%u %s %u",
                    static_cast<unsigned>(start.day()),
                    MONTHS[(start.month() + 11) % 12],
                    static_cast<unsigned>(start.year()));

                page += dayText;
            }

            page += F("</h2>");
        }

        char startText[8];

        snprintf(
            startText,
            sizeof(startText),
            "%02u:%02u",
            start.hour() % 24U,
            start.minute() % 60U);

        page += F("<div class='log'><div>");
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

    if (count > 0)
    {
        page += F("<p class='muted' style='margin-top:14px'>Keeps the latest 40 runs of each motor.</p><form method='POST' action='/clear-log' onsubmit=\"return confirm('Clear the ");
        page += NAMES[selected];
        page += F(" log? This cannot be undone.')\"><input type='hidden' name='m' value='");
        page += String(static_cast<unsigned>(selected));
        page += F("'><button class='btn alt'>Clear ");
        page += NAMES[selected];
        page += F(" log</button></form>");
    }

    sendPage(page, WebTab::HISTORY);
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
    page += F("<input class='t' type='time' required name='");
    page += name;
    page += F("' value='");
    page += value;
    page += F("'></label>");
}

static void addTimeInputs(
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

    page += F("</div>");
}

static void addHiddenField(
    String &page,
    const char *name,
    const char *value)
{
    page += F("<input type='hidden' name='");
    page += name;
    page += F("' value='");
    page += value;
    page += F("'>");
}

static void addScheduleCard(
    String &page,
    uint8_t index,
    bool active)
{
    const MunicipalSchedule &schedule =
        settingsManager.getSchedule(index);

    const String key = scheduleKey(schedule);

    char number[4];
    char start[6];
    char stop[6];

    snprintf(
        number,
        sizeof(number),
        "%u",
        static_cast<unsigned>(index + 1));

    snprintf(
        start,
        sizeof(start),
        "%02u:%02u",
        schedule.startHour % 24U,
        schedule.startMinute % 60U);

    snprintf(
        stop,
        sizeof(stop),
        "%02u:%02u",
        schedule.stopHour % 24U,
        schedule.stopMinute % 60U);

    page += F("<section class='card' style='padding-bottom:6px'><div class='sch'><div><b>");
    page += start;
    page += F(" to ");
    page += stop;

    page += !schedule.enabled
        ? F("</b><span class='muted'>Off")
        : active
            ? F("</b><span class='on'>Active now")
            : F("</b><span class='muted'>Every day");

    // One tap turns the schedule on or off.
    page += F("</span></div><form method='POST' action='/schedule-save'>");

    addHiddenField(page, "n", number);
    addHiddenField(page, "k", key.c_str());
    addHiddenField(page, "start", start);
    addHiddenField(page, "stop", stop);
    addHiddenField(
        page,
        "on",
        schedule.enabled ? "0" : "1");

    page += F("<button class='sw' role='switch' aria-checked='");
    page += schedule.enabled
        ? F("true' aria-label='Use schedule ")
        : F("false' aria-label='Use schedule ");
    page += number;
    page += F("'></button></form></div><details><summary>Edit or delete</summary><form method='POST' action='/schedule-save'>");

    addHiddenField(page, "n", number);
    addHiddenField(page, "k", key.c_str());
    addHiddenField(
        page,
        "on",
        schedule.enabled ? "1" : "0");

    addTimeInputs(page, schedule);

    page += F("<button class='btn'>Save times</button></form><form method='POST' action='/schedule-delete' onsubmit=\"return confirm('Delete the ");
    page += start;
    page += F(" to ");
    page += stop;
    page += F(" schedule?')\">");

    addHiddenField(page, "n", number);
    addHiddenField(page, "k", key.c_str());

    page += F("<button class='btn del' style='margin-bottom:10px'>Delete schedule</button></form></details></section>");
}

static void handleSchedulesPage()
{
    const String result = diagnosticServer.arg("r");

    const uint8_t count =
        settingsManager.getScheduleCount();

    String page;
    page.reserve(3400 + count * 1500);

    beginPage(page, "Municipal schedules");

    page += F("<h1>Municipal schedules</h1><p class='muted'>In Auto, the municipal motor can run at these times until the underground tank is full.</p>");

    if (!rtcManager.isTimeValid())
    {
        addMessage(page, false, rtcManager.isFound()
            ? "Schedules are paused because the clock stopped. Set the time in Settings."
            : "Schedules are paused because the clock was not found. Check its four wires.");
    }

    if (result == "added")
    {
        addMessage(page, true, "Schedule added.");
    }
    else if (result == "saved")
    {
        addMessage(page, true, "Schedule saved.");
    }
    else if (result == "deleted")
    {
        addMessage(page, true, "Schedule deleted.");
    }
    else if (result == "time")
    {
        addMessage(page, false, "Not saved. Enter a start and a stop time that are different.");
    }
    else if (result == "changed")
    {
        addMessage(page, false, "Nothing was changed, because the list had been updated since you opened it. Here is the latest list.");
    }
    else if (result == "full")
    {
        addMessage(page, false, "The list is full. Delete a schedule first.");
    }
    else if (result == "error")
    {
        addMessage(page, false, "Could not save. Nothing was changed.");
    }

    for (uint8_t i = 0; i < count; i++)
    {
        addScheduleCard(
            page,
            i,
            i == municipalController
                     .getActiveScheduleIndex());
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

        // Open straight away when there is nothing else here.
        page += count == 0
            ? F("<details class='card' open><summary>Add your first schedule</summary>")
            : F("<details class='card' style='padding:6px 16px'><summary>Add a schedule</summary>");

        page += F("<form method='POST' action='/schedule-add'>");

        addHiddenField(page, "on", "1");
        addTimeInputs(page, suggestion);

        page += F("<p class='muted'>If the stop time is earlier than the start time, it runs past midnight.</p><button class='btn' style='margin-bottom:10px'>Add schedule</button></form></details>");
    }
    else
    {
        page += F("<p class='muted' style='margin-top:14px'>You have the maximum of 6 schedules. Delete one to add another.</p>");
    }

    sendPage(page, WebTab::SCHEDULES);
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
        currentScreen ==
            UIScreen::SCHEDULE_DELETE_CONFIRM ||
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
    uint16_t probeSeconds = 0;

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
            delaySeconds) ||
        !parseSetting(
            diagnosticServer.arg("probe"),
            MIN_PROBE_TIME_S,
            MAX_PROBE_TIME_S,
            probeSeconds))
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

    const uint16_t previousProbe =
        settingsManager.getProbeTimeSeconds();

    settingsManager.setOHRuntimeMinutes(ohMinutes);
    settingsManager.setMunicipalRuntimeMinutes(
        municipalMinutes);
    settingsManager.setAutoStartDelaySeconds(
        delaySeconds);
    settingsManager.setProbeTimeSeconds(
        probeSeconds);

    const bool saved =
        settingsManager.saveRuntimeLimits() &&
        settingsManager.saveAutoStartDelay() &&
        settingsManager.saveProbeTime();

    if (!saved)
    {
        // Put back the previous values, in memory and storage.
        settingsManager.setOHRuntimeMinutes(previousOH);
        settingsManager.setMunicipalRuntimeMinutes(
            previousMunicipal);
        settingsManager.setAutoStartDelaySeconds(
            previousDelay);
        settingsManager.setProbeTimeSeconds(
            previousProbe);
        settingsManager.saveRuntimeLimits();
        settingsManager.saveAutoStartDelay();
        settingsManager.saveProbeTime();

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
        "/style.css",
        HTTP_GET,
        handleStyle);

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

    // A missing clock only pauses schedules. MANUAL and the
    // UG tank motor do not need it, so startup continues.
    const bool clockFound = rtcManager.begin();

    printComponentStatus(
        "RTC",
        clockFound);

    if (!clockFound)
    {
        Serial.println(
            "Check RTC power and I2C wiring. "
            "Schedules are paused.");
    }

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
        settingsManager.getProbeTimeSeconds());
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

    // A clock that was reset shows a year such as 2000.
    if (editedYear < 2024 || editedYear > 2099)
    {
        editedYear = 2026;
        editedMonth = 1;
        editedDay = 1;
        editedHour = 0;
        editedMinute = 0;
    }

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
        : editedRuntimeType == 2
            ? settingsManager.getAutoStartDelaySeconds()
            : settingsManager.getProbeTimeSeconds();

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
        : editedRuntimeType == 3
            ? MIN_PROBE_TIME_S
            : MIN_RUNTIME_MINUTES;

    const int maximum =
        editedRuntimeType == 2
            ? MAX_AUTO_START_DELAY_S
        : editedRuntimeType == 3
            ? MAX_PROBE_TIME_S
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

    if (editedRuntimeType == 3)
    {
        return
            settingsManager.setProbeTimeSeconds(
                editedRuntimeMinutes) &&
            settingsManager.saveProbeTime();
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

static constexpr unsigned long MENU_TIMEOUT_MS =
    60UL * 1000UL;

static bool isMenuScreen(
    UIScreen screen)
{
    switch (screen)
    {
        case UIScreen::MAIN_MENU:
        case UIScreen::SCHEDULE_LIST:
        case UIScreen::SCHEDULE_ACTIONS:
        case UIScreen::SCHEDULE_DELETE_CONFIRM:
        case UIScreen::SCHEDULE_MESSAGE:
        case UIScreen::OPERATING_MODE:
        case UIScreen::SETTINGS_MENU:
        case UIScreen::SETTINGS_LIMITS_MENU:
        case UIScreen::SETTINGS_FIRMWARE:
        case UIScreen::DIAGNOSTICS_MENU:
            return true;

        default:
            return false;
    }
}

static void handleEncoder()
{
    const int8_t direction =
        encoderManager.getDirection();

    const bool buttonPressed =
        encoderManager.wasButtonPressed();

    // Go back to the home screen when a menu is left open.
    // Editing screens and live diagnostics stay open.
    static unsigned long lastInputTime = 0;

    if (direction != 0 || buttonPressed)
    {
        lastInputTime = millis();
    }
    else if (
        isMenuScreen(currentScreen) &&
        millis() - lastInputTime >=
            MENU_TIMEOUT_MS)
    {
        selectedMainMenuItem = 0;
        currentScreen = UIScreen::HOME;
        displayRefreshRequired = true;
        return;
    }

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
                    deleteScheduleSelected = false;

                    currentScreen =
                        UIScreen::
                            SCHEDULE_DELETE_CONFIRM;

                    displayRefreshRequired = true;
                    break;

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
    // Schedule delete confirmation
    //--------------------------------------------------

    if (
        currentScreen ==
        UIScreen::SCHEDULE_DELETE_CONFIRM)
    {
        if (direction != 0)
        {
            deleteScheduleSelected =
                !deleteScheduleSelected;

            displayRefreshRequired = true;
        }

        if (buttonPressed)
        {
            if (deleteScheduleSelected)
            {
                bool success =
                    settingsManager.deleteSchedule(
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
            }
            else
            {
                currentScreen =
                    UIScreen::SCHEDULE_ACTIONS;

                displayRefreshRequired = true;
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
            else if (selectedRuntimeLimitItem == 3)
            {
                startRuntimeLimitEditor(3);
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
                selectedMainMenuItem,
                manualModeActive);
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

        case UIScreen::SCHEDULE_DELETE_CONFIRM:
            oled.showScheduleDeleteConfirmation(
                settingsManager.getSchedule(
                    selectedScheduleIndex),
                deleteScheduleSelected);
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
        settingsManager.getAutoStartDelaySeconds(),
        settingsManager.getProbeTimeSeconds());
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
    else if (editedRuntimeType == 3)
    {
        oled.showRuntimeLimitEditor(
            "PROBE TIME",
            editedRuntimeMinutes,
            "Steady wet or dry for",
            " sec");
    }
    else
    {
        oled.showRuntimeLimitEditor(
            editedRuntimeType == 0
                ? "UG MOTOR LIMIT"
                : "MUNICIPAL LIMIT",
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
    else if (editedRuntimeType == 3)
    {
        oled.showRuntimeLimitSaveConfirmation(
            "Probe time",
            editedRuntimeMinutes,
            saveRuntimeLimitSelected,
            " seconds");
    }
    else
    {
        oled.showRuntimeLimitSaveConfirmation(
            editedRuntimeType == 0
                ? "UG motor"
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

    rtcManager.update();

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
    // has been steady for the probe time and the optional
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