#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>

const char* WIFI_NAME = "SmartWaterController";
const char* WIFI_PASSWORD = "12345678";

WebServer server(80);

void handleRoot()
{
    String page = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>Smart Water Controller</title>
</head>
<body>
    <h2>Smart Water Controller</h2>

    <p><b>Mode:</b> AUTO</p>

    <p><b>OH Tank:</b> NORMAL</p>
    <p><b>UG Tank:</b> FULL</p>

    <hr>

    <p><b>Municipal Relay:</b> OFF</p>
    <p><b>Main OH Relay:</b> ON</p>
    <p><b>Backup Relay:</b> ON</p>

    <hr>

    <p><b>RTC:</b> 12:32</p>
    <p><b>Status:</b> SYSTEM OK</p>
</body>
</html>
)rawliteral";

    server.send(200, "text/html", page);
}

void setup()
{
    Serial.begin(115200);
    delay(1000);

    WiFi.mode(WIFI_AP);

    if (WiFi.softAP(WIFI_NAME, WIFI_PASSWORD))
    {
        Serial.println("Hotspot started");
        Serial.print("IP: ");
        Serial.println(WiFi.softAPIP());
    }

    server.on("/", handleRoot);
    server.begin();

    Serial.println("Diagnostic web page started");
}

void loop()
{
    server.handleClient();
}