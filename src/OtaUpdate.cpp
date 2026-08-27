#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>

#include "OtaUpdate.h"

namespace
{
const char *OTA_HOSTNAME = "magic-mouse";

// Override at build time with -DOTA_PASSWORD=\"your-long-password\".
#ifndef OTA_PASSWORD
#define OTA_PASSWORD "magicmouse-update"
#endif

bool otaStarted = false;
}

void beginOtaUpdate()
{
    if (WiFi.getMode() == WIFI_MODE_NULL)
    {
        Serial.println("OTA not started: Wi-Fi is off");
        return;
    }

    ArduinoOTA.setHostname(OTA_HOSTNAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);

    // ArduinoOTA writes the new firmware to the inactive OTA partition. The
    // currently running image is not selected for boot until the upload has
    // completed successfully, so a dropped connection does not replace it.
    ArduinoOTA.onStart([]()
    {
        Serial.println("OTA update starting - keep power connected");
    });
    ArduinoOTA.onEnd([]()
    {
        Serial.println("\nOTA update verified; restarting");
    });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total)
    {
        if (total != 0)
        {
            Serial.printf("\rOTA progress: %u%%", (progress * 100U) / total);
        }
    });
    ArduinoOTA.onError([](ota_error_t error)
    {
        Serial.printf("\nOTA error [%u]: ", error);
        switch (error)
        {
            case OTA_AUTH_ERROR:    Serial.println("authentication failed"); break;
            case OTA_BEGIN_ERROR:   Serial.println("could not begin update"); break;
            case OTA_CONNECT_ERROR: Serial.println("connection failed"); break;
            case OTA_RECEIVE_ERROR: Serial.println("upload was interrupted"); break;
            case OTA_END_ERROR:     Serial.println("firmware verification failed"); break;
            default:                Serial.println("unknown error"); break;
        }
        Serial.println("Existing firmware remains available; retry the upload.");
    });

    ArduinoOTA.begin();
    otaStarted = true;

    Serial.print("OTA ready at ");
    Serial.print(WiFi.softAPIP());
    Serial.print(" (hostname: ");
    Serial.print(OTA_HOSTNAME);
    Serial.println(")");
}

void handleOtaUpdate()
{
    if (otaStarted)
    {
        ArduinoOTA.handle();
    }
}
