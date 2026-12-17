#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>
#include "secrets.h"

// ---- Identity: must be different from every other node ----
const char* CLIENT_ID    = "pan-node3-vent";
const char* TOPIC_STATUS = "pan/node3/status";

// ---- Topics ----
const char* TOPIC_TEMP     = "pan/vent/temp";      // Pico -> hub
const char* TOPIC_HUMIDITY = "pan/vent/humidity";  // Pico -> hub
const char* TOPIC_FAN_CMD  = "pan/fan/cmd";        // hub -> Pico
const char* TOPIC_FAN_STATE= "pan/fan/state";      // Pico -> hub

// ---- NEW: Node LED (GP13): this node's own LED, controlled individually or with all ----
const int NODE_LED = 13;
const char* T_LED_CMD   = "pan/node3/led/cmd";     // only this node
const char* T_LED_ALL   = "pan/all/led/cmd";       // every node (incl. motion on Node 2)
const char* T_LED_STATE = "pan/node3/led/state";   // Pico -> hub (retained)
bool nodeLedOn = false;

// ---- Hardware ----
const int DHT_PIN = 17;                 // DHT11 S -> GP17
const int FAN_PIN = 16;        // stand-in; later the relay pin, e.g. 15
const unsigned long READ_MS = 5000;     // publish every 5 s

DHT dht(DHT_PIN, DHT11);
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
unsigned long lastRead = 0;

// ---- Fan: act, then report the real state ----
void setFan(bool on) {
  digitalWrite(FAN_PIN, on ? HIGH : LOW);
  mqtt.publish(TOPIC_FAN_STATE, on ? "ON" : "OFF", true);
  Serial.printf("Fan %s\n", on ? "ON" : "OFF");
}

// ---- NEW: Node LED: act, then report the real state ----
void setNodeLed(bool on) {
  nodeLedOn = on;
  digitalWrite(NODE_LED, on ? HIGH : LOW);
  mqtt.publish(T_LED_STATE, on ? "ON" : "OFF", true);
  Serial.printf("Node LED %s\n", on ? "ON" : "OFF");
}

void callback(char* topic, byte* payload, unsigned int length) {
  String msg;
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];
  String t(topic);                                   // NEW: compare once, below
  Serial.printf("Received [%s] %s\n", topic, msg.c_str());

  if (t == T_LED_CMD || t == T_LED_ALL) {            // NEW: LED commands
    setNodeLed(msg == "ON");
    return;                                          // never reaches the fan code
  }
  if (t == TOPIC_FAN_CMD) {
    if (msg == "ON")  setFan(true);
    if (msg == "OFF") setFan(false);
  }
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.noLowPowerMode();                 // keep the radio awake: fewer dropouts
  while (WiFi.status() != WL_CONNECTED) {
    Serial.printf("Connecting to %s", WIFI_SSID);
    WiFi.disconnect();                   // clear any half-finished attempt
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
      delay(500);
      Serial.print(".");
    }
    if (WiFi.status() != WL_CONNECTED) {
      Serial.printf("\nWi-Fi failed (status %d), retrying...\n", WiFi.status());
      delay(2000);
    }
  }
  Serial.print("\nConnected! Pico IP: ");
  Serial.println(WiFi.localIP());
}

void connectMQTT() {
  while (!mqtt.connected()) {
    Serial.print("Connecting to MQTT... ");
    if (mqtt.connect(CLIENT_ID, TOPIC_STATUS, 0, true, "offline")) {
      Serial.println("connected");
      mqtt.publish(TOPIC_STATUS, "online", true);
      mqtt.subscribe(TOPIC_FAN_CMD);
      mqtt.subscribe(T_LED_CMD);                                  // NEW
      mqtt.subscribe(T_LED_ALL);                                  // NEW
      mqtt.publish(T_LED_STATE, nodeLedOn ? "ON" : "OFF", true);  // NEW: re-announce after a drop-out
    } else {
      Serial.printf("failed, rc=%d, retrying in 5 s\n", mqtt.state());
      delay(5000);
    }
  }
}

// ---- Read the DHT11 and publish ----
void publishClimate() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (isnan(t) || isnan(h)) {               // skip bad reads instead of sending garbage
    Serial.println("DHT read failed");
    return;
  }
  String ts = String(t, 1);                 // float -> "21.0" (printf can't do floats here)
  String hs = String(h, 0);                 // float -> "38"
  mqtt.publish(TOPIC_TEMP, ts.c_str(), true);
  mqtt.publish(TOPIC_HUMIDITY, hs.c_str(), true);
  Serial.println("Temp " + ts + " C, Humidity " + hs + " %");
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 10000) delay(10);
  Serial.println("P.A.N. Node 3 - Ventilation");
  pinMode(FAN_PIN, OUTPUT);
  pinMode(NODE_LED, OUTPUT);                // NEW
  digitalWrite(NODE_LED, LOW);              // NEW: start off
  dht.begin();

  connectWiFi();
  mqtt.setServer(MQTT_BROKER, 1883);
  mqtt.setCallback(callback);
  connectMQTT();
  setFan(false);                            // known starting state
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) connectWiFi();
  if (!mqtt.connected()) connectMQTT();
  mqtt.loop();

  // non-blocking timer: read every READ_MS without delay(), so mqtt.loop() keeps running
  if (millis() - lastRead >= READ_MS) {
    lastRead = millis();
    publishClimate();
  }
}
