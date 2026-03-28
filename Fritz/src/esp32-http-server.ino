#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include "DHTesp.h"

#define WIFI_SSID "Wokwi-GUEST"
#define WIFI_PASSWORD ""
#define WIFI_CHANNEL 6

const int DHT_PIN = 4;
const int LDR_PIN = 34;
const int FAN_PIN = 18;
const int LIGHT_PIN = 19;

DHTesp dht;
WebServer server(80);

// Set initial values to -99 to detect if sensor hasn't read yet
float currentTemp = -99.0;
float currentHum = -99.0;
int currentBrightness = 0;
bool autoMode = true;
bool fanStatus = false;
bool lightStatus = false;

unsigned long lastSensorRead = 0;
const unsigned long readInterval = 2000; // DHT22 needs 2 seconds between reads

String getDashboard() {
  String html = R"rawliteral(
    <!DOCTYPE html><html><head>
    <title>Warehouse Command Center</title>
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <style>
      body { font-family: 'Segoe UI', sans-serif; background: #0b0e14; color: #ffffff; text-align: center; margin: 0; padding: 20px; }
      .container { max-width: 600px; margin: auto; }
      .grid { display: grid; grid-template-columns: 1fr 1fr; gap: 15px; margin-top: 20px; }
      .card { background: #1a1f2b; padding: 20px; border-radius: 12px; border: 1px solid #2e3440; }
      .full-width { grid-column: span 2; }
      .label { color: #81a1c1; font-size: 0.9rem; margin-bottom: 8px; text-transform: uppercase; }
      .value { font-size: 2.2rem; font-weight: bold; color: #88c0d0; }
      .unit { font-size: 1.2rem; color: #4c566a; }
      .status-pill { padding: 5px 15px; border-radius: 20px; font-size: 0.8rem; font-weight: bold; }
      .active { background: #a3be8c; color: #2e3440; box-shadow: 0 0 10px rgba(163, 190, 140, 0.4); }
      .idle { background: #bf616a; color: #eceff4; }
      .btn { display: inline-block; padding: 12px 24px; background: #5e81ac; color: white; text-decoration: none; border-radius: 6px; margin: 10px; font-weight: bold; transition: 0.2s; }
      .btn:hover { background: #81a1c1; }
    </style>
    <script>setInterval(() => { location.reload(); }, 2500);</script>
    </head><body>
      <div class="container">
        <h2>WAREHOUSE REAL-TIME MONITOR</h2>
        <div style="background:#2e3440; padding: 10px; border-radius: 8px;">Mode: <strong>MODE_LABEL</strong></div>
        
        <div class="grid">
          <div class="card"><div class="label">Temperature</div><div class="value">TEMP_VAL<span class="unit">°C</span></div></div>
          <div class="card"><div class="label">Brightness</div><div class="value">BRIGHT_VAL<span class="unit">%</span></div></div>
          
          <div class="card"><div class="label">Fan Output</div><div class="status-pill FAN_CLASS">FAN_STATUS</div></div>
          <div class="card"><div class="label">Light Output</div><div class="status-pill LIGHT_CLASS">LIGHT_STATUS</div></div>

          <div class="card full-width"><div class="label">Humidity</div><div class="value">HUM_VAL<span class="unit">%</span></div></div>
        </div>

        <div style="margin-top: 20px;">
          <a href="/toggleAuto" class="btn">Toggle Mode</a>
          <a href="/toggleFan" class="btn">Manual Fan</a>
          <a href="/toggleLight" class="btn">Manual Light</a>
        </div>
      </div>
    </body></html>
  )rawliteral";

  // Logical check: If temp is still -99, show "Syncing..."
  html.replace("TEMP_VAL", (currentTemp < -50) ? "--" : String(currentTemp, 1));
  html.replace("HUM_VAL", (currentHum < -50) ? "--" : String(currentHum, 1));
  html.replace("BRIGHT_VAL", String(currentBrightness));
  
  html.replace("MODE_LABEL", autoMode ? "AUTOMATIC" : "MANUAL");
  html.replace("FAN_STATUS", fanStatus ? "ON" : "OFF");
  html.replace("LIGHT_STATUS", lightStatus ? "ON" : "OFF");
  html.replace("FAN_CLASS", fanStatus ? "active" : "idle");
  html.replace("LIGHT_CLASS", lightStatus ? "active" : "idle");

  return html;
}

void setup() {
  Serial.begin(115200);
  
  // Setup Sensors
  dht.setup(DHT_PIN, DHTesp::DHT22);
  pinMode(LDR_PIN, INPUT);
  pinMode(FAN_PIN, OUTPUT);
  pinMode(LIGHT_PIN, OUTPUT);

  // WiFi
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD, WIFI_CHANNEL);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  
  Serial.println("\nDashboard Active: http://localhost:8180");

  server.on("/", []() { server.send(200, "text/html", getDashboard()); });
  server.on("/toggleAuto", []() { autoMode = !autoMode; server.sendHeader("Location", "/"); server.send(303); });
  server.on("/toggleFan", []() { if(!autoMode) fanStatus = !fanStatus; server.sendHeader("Location", "/"); server.send(303); });
  server.on("/toggleLight", []() { if(!autoMode) lightStatus = !lightStatus; server.sendHeader("Location", "/"); server.send(303); });

  server.begin();
}

void loop() {
  server.handleClient();
  
  unsigned long now = millis();

  // 1. Read Sensors every 2 seconds
  if (now - lastSensorRead > readInterval) {
    // Read Temperature & Humidity
    TempAndHumidity data = dht.getTempAndHumidity();
    if (dht.getStatus() == DHTesp::ERROR_NONE) {
      currentTemp = data.temperature;
      currentHum = data.humidity;
      Serial.print("IoT Sync - Temp: "); Serial.print(currentTemp); 
      Serial.print("C, Hum: "); Serial.println(currentHum);
    }

    // Read Brightness and force to 0-100% scale
    int rawLDR = analogRead(LDR_PIN);
    // Wokwi LDR: 0 is Brightest (100%), 4095 is Darkest (0%)
    currentBrightness = map(rawLDR, 4095, 0, 0, 100);
    currentBrightness = constrain(currentBrightness, 0, 100); // Clean noise
    
    lastSensorRead = now;
  }

  // 2. Automation Logic (Updates every loop)
  if (autoMode) {
    // Only automate if we have a valid temperature reading
    if (currentTemp > -50) {
      fanStatus = (currentTemp > 30.0);
    }
    lightStatus = (currentBrightness < 30);
  }

  // 3. Update Hardware
  digitalWrite(FAN_PIN, fanStatus ? HIGH : LOW);
  digitalWrite(LIGHT_PIN, lightStatus ? HIGH : LOW);
}