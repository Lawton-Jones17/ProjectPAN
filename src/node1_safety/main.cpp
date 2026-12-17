// Project P.A.N. - Node 1: Safety (MQ gas/smoke sensor + local alarm)
// Goes in: src/node1_safety/main.cpp
//
// What it does
//  - Reads the MQ sensor (AO, through a 10k/15k divider) on GP26 / ADC0
//  - Publishes the level to pan/safety/smoke every 2 s (0-4095 raw counts)
//  - If the level crosses the threshold: buzzer beeps + red LED on, LOCALLY,
//    even if Wi-Fi or the hub is down; publishes pan/safety/alarm = ALARM
//  - Threshold can be changed from the dashboard (pan/safety/threshold)
//  - Dashboard "Silence" button quiets the buzzer until the alarm clears
//  - Node LED controllable on its own (pan/node1/led/cmd) or with all nodes
//    (pan/all/led/cmd)
//
// NOTE: match the names below (WIFI_SSID, WIFI_PASSWORD, MQTT_BROKER)
// to whatever you called them in include/secrets.h.

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include "secrets.h"

// ---------------- Section 1: pins and settings ----------------
const int GAS_PIN    = 26;   // GP26 = ADC0 (pin 31), MQ AO through divider
const int BUZZER_PIN = 15;   // GP15 -> 1k -> NPN base, buzzer on collector
const int ALARM_LED  = 14;   // GP14 -> 330R -> red LED -> GND
const int NODE_LED   = 13;   // GP13 -> 330R -> LED -> GND (the "per-node" LED)

int alarmOn = 1500;                       // raw counts; CALIBRATE (Section 6)
const int HYSTERESIS = 200;               // must drop this far below to clear
const unsigned long WARMUP_MS = 60000;    // ignore readings while heater warms
const unsigned long READ_MS = 500;
const unsigned long PUBLISH_MS = 2000;

// ---------------- Section 2: MQTT topics ----------------
const char* CLIENT_ID   = "pan-node1-safety";
const char* T_STATUS    = "pan/node1/status";      // online/offline (last will)
const char* T_SMOKE     = "pan/safety/smoke";      // level, retained
const char* T_ALARM     = "pan/safety/alarm";      // WARMUP / CLEAR / ALARM
const char* T_THRESH    = "pan/safety/threshold";  // dashboard -> node
const char* T_SILENCE   = "pan/safety/silence";    // dashboard -> node
const char* T_LED_CMD   = "pan/node1/led/cmd";     // this node's LED only
const char* T_LED_ALL   = "pan/all/led/cmd";       // every node's LED
const char* T_LED_STATE = "pan/node1/led/state";

WiFiClient net;
PubSubClient mqtt(net);

int level = 0;
bool alarmActive = false;
bool silenced = false;
bool warmedUp = false;
bool ledOn = false;
unsigned long lastRead = 0, lastPublish = 0, lastNetTry = 0;

// ---------------- Section 3: helpers ----------------
int readGas() {
  long sum = 0;
  for (int i = 0; i < 8; i++) {        // average 8 samples to calm the noise
    sum += analogRead(GAS_PIN);
    delayMicroseconds(200);
  }
  return sum / 8;
}

const char* alarmText() {
  if (!warmedUp) return "WARMUP";
  return alarmActive ? "ALARM" : "CLEAR";
}

void publishAlarm() {
  mqtt.publish(T_ALARM, alarmText(), true);   // retained: dashboard is right on load
}

void setAlarm(bool on) {
  alarmActive = on;
  if (!on) silenced = false;                  // next alarm beeps again
  Serial.printf("%s (level %d, threshold %d)\n", on ? "ALARM" : "Alarm cleared",
                level, alarmOn);
  publishAlarm();                             // just returns false if offline
}

void setNodeLed(bool on) {
  ledOn = on;
  digitalWrite(NODE_LED, on ? HIGH : LOW);
  mqtt.publish(T_LED_STATE, on ? "ON" : "OFF", true);
}

// ---------------- Section 4: incoming commands ----------------
void onMessage(char* topic, byte* payload, unsigned int len) {
  String msg;
  for (unsigned int i = 0; i < len; i++) msg += (char)payload[i];
  String t(topic);
  Serial.printf("Received [%s] %s\n", topic, msg.c_str());

  if (t == T_THRESH) {
    int v = msg.toInt();
    if (v >= 100 && v <= 4095) alarmOn = v;   // ignore junk values
  } else if (t == T_SILENCE) {
    if (alarmActive) silenced = true;         // LED + dashboard alert stay on
  } else if (t == T_LED_CMD || t == T_LED_ALL) {
    setNodeLed(msg == "ON");
  }
}

// ---------------- Section 5: network that never blocks the alarm ----------------
// Unlike Nodes 2 and 3, this loop must NOT sit in a long Wi-Fi retry loop:
// the buzzer has to keep working with no network. So we try at most every few
// seconds and otherwise carry on.
bool connectMqtt() {
  Serial.print("Connecting to MQTT... ");
  if (!mqtt.connect(CLIENT_ID, T_STATUS, 1, true, "offline")) {
    Serial.printf("failed, rc=%d\n", mqtt.state());
    return false;
  }
  Serial.println("connected");
  mqtt.publish(T_STATUS, "online", true);
  mqtt.subscribe(T_THRESH);       // retained threshold arrives right away
  mqtt.subscribe(T_SILENCE);
  mqtt.subscribe(T_LED_CMD);
  mqtt.subscribe(T_LED_ALL);
  publishAlarm();                 // re-announce current state after a drop-out
  mqtt.publish(T_LED_STATE, ledOn ? "ON" : "OFF", true);
  return true;
}

void maintainNetwork(unsigned long now) {
  if (WiFi.status() != WL_CONNECTED) {
    if (now - lastNetTry > 10000) {
      lastNetTry = now;
      Serial.println("Wi-Fi down, retrying in the background");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASS);   // returns quickly
    }
    return;
  }
  if (!mqtt.connected()) {
    if (now - lastNetTry > 5000) {
      lastNetTry = now;
      connectMqtt();
    }
    return;
  }
  mqtt.loop();
}

// ---------------- Section 6: setup and loop ----------------
void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 5000) delay(10);  // shorter wait: alarm node

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(ALARM_LED, OUTPUT);
  pinMode(NODE_LED, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  analogReadResolution(12);                      // 0-4095

  WiFi.mode(WIFI_STA);
  WiFi.noLowPowerMode();
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) delay(250);
  Serial.println(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString()
                                               : String("No Wi-Fi yet - alarm still active"));

  mqtt.setServer(MQTT_BROKER, 1883);
  mqtt.setCallback(onMessage);
  mqtt.setKeepAlive(15);
  if (WiFi.status() == WL_CONNECTED) connectMqtt();
}

void loop() {
  unsigned long now = millis();
  maintainNetwork(now);

  // Read the sensor and decide (alarm logic runs with or without network)
  if (now - lastRead >= READ_MS) {
    lastRead = now;
    level = readGas();

    if (!warmedUp && now >= WARMUP_MS) {
      warmedUp = true;
      Serial.println("Warm-up done");
      publishAlarm();
    }
    if (warmedUp) {
      if (!alarmActive && level >= alarmOn) setAlarm(true);
      else if (alarmActive && level <= alarmOn - HYSTERESIS) setAlarm(false);
    }
  }

  // Report the level (CALIBRATE: watch these numbers in clean air, then near
  // an unlit butane lighter, and set the threshold between the two)
  if (now - lastPublish >= PUBLISH_MS) {
    lastPublish = now;
    Serial.printf("Gas level: %d  (threshold %d)\n", level, alarmOn);
    mqtt.publish(T_SMOKE, String(level).c_str(), true);
  }

  // Local alarm outputs: beep 4x per second, red LED steady
  bool beep = alarmActive && !silenced && ((now / 250) % 2 == 0);
  digitalWrite(BUZZER_PIN, beep ? HIGH : LOW);
  digitalWrite(ALARM_LED, alarmActive ? HIGH : LOW);
}
