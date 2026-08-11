#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>

const char* WIFI_NAME = "SmartWaterController";
const char* WIFI_PASSWORD = "12345678";

WebServer server(80);

void handleRoot()
{
    server.send(
        200,
        "text/html",
        "<h1>Smart Water Controller</h1>"
        "<p>WiFi communication test successful.</p>"
    );
}

void setup()
{
    Serial.begin(115200);
    delay(1000);

    WiFi.mode(WIFI_AP);

    if (WiFi.softAP(WIFI_NAME, WIFI_PASSWORD))
    {
        Serial.println("Hotspot started");
        Serial.print("IP address: ");
        Serial.println(WiFi.softAPIP());
    }
    else
    {
        Serial.println("Hotspot failed");
        return;
    }

    server.on("/", handleRoot);
    server.begin();

    Serial.println("Web server started");
}

void loop()
{
    server.handleClient();
}