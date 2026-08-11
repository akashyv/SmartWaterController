#include <Arduino.h>
#include <WiFi.h>

const char* WIFI_NAME = "SmartWaterController";
const char* WIFI_PASSWORD = "its12345";

void setup()
{
    Serial.begin(115200);
    delay(1000);

    Serial.println();
    Serial.println("==============================");
    Serial.println(" ESP32 WIFI HOTSPOT TEST");
    Serial.println("==============================");

    WiFi.mode(WIFI_AP);

    bool started = WiFi.softAP(
        WIFI_NAME,
        WIFI_PASSWORD
    );

    if (started)
    {
        Serial.println("WiFi hotspot started successfully");
        Serial.print("WiFi name : ");
        Serial.println(WIFI_NAME);

        Serial.print("Password  : ");
        Serial.println(WIFI_PASSWORD);

        Serial.print("IP address: ");
        Serial.println(WiFi.softAPIP());

        Serial.println();
        Serial.println("Now connect your phone to:");
        Serial.println("SmartWaterController");
    }
    else
    {
        Serial.println("WiFi hotspot FAILED");
    }
}

void loop()
{
    static unsigned long lastPrint = 0;

    if (millis() - lastPrint >= 5000)
    {
        lastPrint = millis();

        Serial.print("Connected devices: ");
        Serial.println(WiFi.softAPgetStationNum());
    }
}