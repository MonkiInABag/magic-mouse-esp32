#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>

#include "DpiWebControl.h"

const int DPI_OUT = 41;

namespace
{
const char *WIFI_NAME = "MagicMouse-DPI";
const char *WIFI_PASSWORD = "magicmouse";

WebServer server(80);
DNSServer dnsServer;
const IPAddress AP_ADDRESS(192, 168, 4, 1);
const int DPI_VALUES[] = {800, 1200, 1600, 2400};
const int DPI_VALUE_COUNT = sizeof(DPI_VALUES) / sizeof(DPI_VALUES[0]);
int currentDpiIndex = 0;

// The mouse PCB is approximately 1.5 V. Never drive this line HIGH.
void releasePin(int pin)
{
    pinMode(pin, INPUT);
}

void pullLow(int pin)
{
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
}

void changeDPI()
{
    Serial.println("DPI button pulse");

    pullLow(DPI_OUT);
    delay(100);
    releasePin(DPI_OUT);
}

void selectDPI(int targetIndex)
{
    int pulses = (targetIndex - currentDpiIndex + DPI_VALUE_COUNT) % DPI_VALUE_COUNT;

    for (int i = 0; i < pulses; i++)
    {
        changeDPI();
        delay(100);
    }

    currentDpiIndex = targetIndex;
    Serial.print("Selected DPI: ");
    Serial.println(DPI_VALUES[currentDpiIndex]);
}

void sendDpiStatus()
{
    String response = String("{\"dpi\":") + DPI_VALUES[currentDpiIndex] + "}";
    server.send(200, "application/json", response);
}

void showControlPage()
{
    server.send(200, "text/html", R"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>Magic Mouse DPI</title>
  <style>
    body { margin: 0; min-height: 100vh; display: grid; place-items: center;
           background: #111; color: #fff; font-family: system-ui, sans-serif; }
    main { width: min(88vw, 420px); text-align: center; }
    .value { margin: .3rem 0 1.5rem; font-size: 3.2rem; font-weight: 750; }
    .value small { font-size: 1rem; color: #aaa; }
    .presets { display: grid; grid-template-columns: 1fr 1fr; gap: .8rem; }
    button { padding: 1rem; border: 2px solid #333; border-radius: 14px;
             background: #222; color: white; font-size: 1.15rem; font-weight: 650; }
    button.active { border-color: #0a84ff; background: #0a84ff; }
    #status { min-height: 1.5em; color: #aaa; }
  </style>
</head>
<body><main>
  <h1>Magic Mouse</h1>
  <p>Current setting</p>
  <div class="value"><span id="current">800</span> <small>DPI</small></div>
  <div class="presets">
    <button data-dpi="800" onclick="selectDpi(800)">800 DPI</button>
    <button data-dpi="1200" onclick="selectDpi(1200)">1200 DPI</button>
    <button data-dpi="1600" onclick="selectDpi(1600)">1600 DPI</button>
    <button data-dpi="2400" onclick="selectDpi(2400)">2400 DPI</button>
  </div>
  <p id="status"></p>
  <script>
    function displayDpi(dpi) {
      document.getElementById('current').textContent = dpi;
      document.querySelectorAll('[data-dpi]').forEach(button =>
        button.classList.toggle('active', Number(button.dataset.dpi) === dpi));
    }
    async function selectDpi(dpi) {
      const status = document.getElementById('status');
      status.textContent = 'Changing...';
      try {
        const response = await fetch('/dpi?value=' + dpi, {method: 'POST'});
        if (!response.ok) throw new Error();
        const result = await response.json();
        displayDpi(result.dpi);
        status.textContent = 'DPI set';
      } catch (_) {
        status.textContent = 'Could not reach the mouse';
      }
    }
    fetch('/status').then(response => response.json())
      .then(result => displayDpi(result.dpi));
  </script>
</main></body>
</html>
)HTML");
}

void redirectToControlPage()
{
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
}
} // namespace

void beginDpiWebControl()
{
    releasePin(DPI_OUT);

    WiFi.mode(WIFI_AP);
    WiFi.setSleep(false);
    if (!WiFi.softAPConfig(AP_ADDRESS, AP_ADDRESS, IPAddress(255, 255, 255, 0)))
    {
        Serial.println("Failed to configure DPI Wi-Fi address");
        return;
    }
    if (!WiFi.softAP(WIFI_NAME, WIFI_PASSWORD))
    {
        Serial.println("Failed to start DPI Wi-Fi access point");
        return;
    }

    dnsServer.start(53, "*", AP_ADDRESS);

    server.on("/", HTTP_GET, showControlPage);
    server.on("/generate_204", HTTP_ANY, redirectToControlPage);
    server.on("/gen_204", HTTP_ANY, redirectToControlPage);
    server.on("/hotspot-detect.html", HTTP_ANY, redirectToControlPage);
    server.on("/connecttest.txt", HTTP_ANY, redirectToControlPage);
    server.on("/ncsi.txt", HTTP_ANY, redirectToControlPage);
    server.on("/status", HTTP_GET, sendDpiStatus);
    server.on("/dpi", HTTP_POST, []()
    {
        if (!server.hasArg("value"))
        {
            server.send(400, "text/plain", "Missing DPI value");
            return;
        }

        int requestedDpi = server.arg("value").toInt();
        for (int i = 0; i < DPI_VALUE_COUNT; i++)
        {
            if (DPI_VALUES[i] == requestedDpi)
            {
                selectDPI(i);
                sendDpiStatus();
                return;
            }
        }

        server.send(400, "text/plain", "Unsupported DPI value");
    });
    server.onNotFound(redirectToControlPage);
    server.begin();

    Serial.println("DPI web control ready");
    Serial.print("Connect to Wi-Fi: ");
    Serial.println(WIFI_NAME);
    Serial.print("Open http://");
    Serial.println(WiFi.softAPIP());
}

void handleDpiWebControl()
{
    dnsServer.processNextRequest();
    server.handleClient();
}
