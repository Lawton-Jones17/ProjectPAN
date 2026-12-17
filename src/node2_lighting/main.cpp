#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include "secrets.h"

// ---- Node LED (GP13): this node's own LED, controlled individually or with all ----
const int NODE_LED = 13;
const char* T_LED_CMD   = "pan/node2/led/cmd";
const char* T_LED_ALL   = "pan/all/led/cmd";
const char* T_LED_STATE = "pan/node2/led/state";
bool nodeLedOn = false;
const char* T_AUTO_CMD   = "pan/lights/auto/cmd";
const char* T_AUTO_STATE = "pan/lights/auto/state";
bool motionEnabled = true;

const char* CLIENT_ID    = "pan-node2-lighting";  // must be unique per node
const char* TOPIC_CMD    = "pan/lights/cmd";      // hub -> Pico   (we LISTEN)
const char* TOPIC_STATE  = "pan/lights/state";    // Pico -> hub   (we POST)
const char* TOPIC_STATUS = "pan/node2/status";    // online/offline
const char* TOPIC_MOTION = "pan/lights/motion";

const int PIR_PIN = 16;                    // PIR OUT -> GP16
const unsigned long HOLD_MS = 15000;       // 15 s for testing; ~2-5 min for the real kitchen

bool lightsOn = false;                     // "Kitchen Lights" = ALL node LEDs
bool lightsByMotion = false;               // true only if the PIR turned them on
bool lastPir = false;                      // previous reading, to detect changes
unsigned long lastMotion = 0;
bool lastConnected = false;                // NEW: for the onboard "MQTT connected" LED

WiFiClient wifiClient;              // the network connection
PubSubClient mqtt(wifiClient);      // MQTT running over it

// ---- NEW: report the Kitchen Lights state (for the dashboard switch) ----
void publishLightsState() {
  mqtt.publish(TOPIC_STATE, lightsOn ? "ON" : "OFF", true);
}

// ---- CHANGED: "lights" now means every node's LED, via the shared topic ----
// Node 2 doesn't drive an LED here; it sends pan/all/led/cmd and every node
// (including this one, through the broker) switches its own LED.
void setLights(bool on) {
  lightsOn = on;
  mqtt.publish(T_LED_ALL, on ? "ON" : "OFF");   // command, not retained
  publishLightsState();
  Serial.printf("Lights (all LEDs) %s\n", on ? "ON" : "OFF");
}

void setNodeLed(bool on) {
  nodeLedOn = on;
  digitalWrite(NODE_LED, on ? HIGH : LOW);
  mqtt.publish(T_LED_STATE, on ? "ON" : "OFF", true);
}

// ---- LISTEN: runs automatically whenever a subscribed message arrives ----
void callback(char* topic, byte* payload, unsigned int length) {
  String msg;
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];  // bytes -> text
  String t(topic);
  Serial.printf("Received [%s] %s\n", topic, msg.c_str());

  if (t == T_AUTO_CMD) {
  motionEnabled = (msg == "ON");
  mqtt.publish(T_AUTO_STATE, motionEnabled ? "ON" : "OFF", true);
  Serial.printf("Motion auto-lights %s\n", motionEnabled ? "ON" : "OFF");
  return;
}
  if (t == T_LED_CMD) {                    // only this node's LED
    setNodeLed(msg == "ON");
    return;
  }

  if (t == T_LED_ALL) {                    // all LEDs (dashboard buttons, voice, or our own echo)
    bool on = (msg == "ON");
    setNodeLed(on);
    // NEW: keep the Kitchen Lights switch honest. If "All OFF/ON" came from the
    // dashboard or voice, update our lights state too. Our own echo changes
    // nothing here because lightsOn already matches, so there's no loop.
    if (on != lightsOn) {
      lightsOn = on;
      lightsByMotion = false;              // an outside command counts as manual
      publishLightsState();
    }
    return;
  }

  if (t == T_AUTO_CMD) {
  motionEnabled = (msg == "ON");
  mqtt.publish(T_AUTO_STATE, motionEnabled ? "ON" : "OFF", true);
  Serial.printf("Motion auto-lights %s\n", motionEnabled ? "ON" : "OFF");
  return;
  }

  if (t == TOPIC_CMD) {                    // Kitchen Lights switch / "pan lights on/off"
    if (msg == "ON")  { lightsByMotion = false; setLights(true); }
    if (msg == "OFF") { lightsByMotion = false; setLights(false); }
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
    // Last will: if the Pico drops off, the BROKER publishes "offline" for us
    if (mqtt.connect(CLIENT_ID, TOPIC_STATUS, 0, true, "offline")) {
      Serial.println("connected");
      mqtt.publish(TOPIC_STATUS, "online", true);
      mqtt.subscribe(TOPIC_CMD);          // start listening
      mqtt.subscribe(T_LED_CMD);
      mqtt.subscribe(T_LED_ALL);
      mqtt.subscribe(T_AUTO_CMD);
      mqtt.publish(T_AUTO_STATE, motionEnabled ? "ON" : "OFF", true);
      mqtt.publish(T_LED_STATE, nodeLedOn ? "ON" : "OFF", true);
      publishLightsState();
    } else {
      Serial.printf("failed, rc=%d, retrying in 5 s\n", mqtt.state());
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(PIR_PIN, INPUT);
  pinMode(NODE_LED, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);

  connectWiFi();
  mqtt.setServer(MQTT_BROKER, 1883);
  mqtt.setCallback(callback);
  connectMQTT();
  // CHANGED: was setLights(false). We only report OFF here, so rebooting
  // Node 2 doesn't switch off LEDs someone turned on at the other nodes.
  lightsOn = false;
  publishLightsState();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) connectWiFi();   // recover from drops
  if (!mqtt.connected()) connectMQTT();
  mqtt.loop();                                        // process incoming + keepalive

  // ---- NEW: onboard LED = "connected to the hub" indicator ----
  // Only written when it changes: the Pico W's onboard LED sits on the Wi-Fi
  // chip, so writing it every loop would waste time.
  bool connected = mqtt.connected();
  if (connected != lastConnected) {
    lastConnected = connected;
    digitalWrite(LED_BUILTIN, connected ? HIGH : LOW);
  }

  // ---- PIR: react to motion ----
  bool pir = digitalRead(PIR_PIN) == HIGH;

  if (pir != lastPir) {                    // only act on CHANGES (edges), not every loop
    lastPir = pir;
    mqtt.publish(TOPIC_MOTION, pir ? "1" : "0");
    Serial.printf("Motion %s\n", pir ? "detected" : "cleared");
  }

  if (pir) {
    lastMotion = millis();                 // keep pushing the timeout back while there's motion
    if (!lightsOn && motionEnabled) {
      lightsByMotion = true;
      setLights(true);                     // now turns ALL node LEDs on
    }
  }

  // auto-off: only if motion turned them on, and the room has been still for HOLD_MS
  if (lightsOn && lightsByMotion && millis() - lastMotion > HOLD_MS) {
    lightsByMotion = false;
    setLights(false);
  }
}
