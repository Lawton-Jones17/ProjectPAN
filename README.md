# Project P.A.N. (Pico Automation Network)
 
![Project P.A.N. cover: an isometric kitchen with the Raspberry Pi hub and the Safety, Lighting and Ventilation nodes](docs/banner.png)
 
A kitchen home automation system built from three Raspberry Pi Pico W nodes and a Raspberry Pi 4 hub. The nodes detect smoke and gas, control lights with motion, and monitor temperature and humidity while running a fan. They communicate over Wi-Fi using MQTT, and you can control everything from a full-screen dashboard or by voice.
 
Built by Lawton Jones for EE 3993: Advanced Microcontroller Independent Study at the University of Vermont.
 
> **This is a prototype.** An LED on each node stands in for the kitchen lights, and a small DC motor stands in for the oven fan. The gas sensor is uncalibrated and is not a replacement for a certified smoke or gas alarm.
 
## Features
 
- **Local smoke and gas alarm:** Node 1 makes the alarm decision itself, so the buzzer and alarm LED still work when the hub is down.
- **Automatic ventilation:** a smoke alarm on Node 1 turns on the fan on Node 3, and the fan turns off when the alarm clears.
- **Motion-controlled lights:** lights turn on with motion and off after a hold time. Lights you turn on manually stay on.
- **Live dashboard:** controls, gauges, an adjustable alarm threshold, and the online/offline status of every node.
- **Offline voice control:** speech is recognized on the hub, with no internet connection or cloud service.
 
## How it works
 
```mermaid
flowchart TB
    subgraph HUB["Raspberry Pi 4 hub"]
        MIC["USB microphone"] --> VOICE["Voice service<br/>(Vosk)"]
        VOICE <--> MQTT["Mosquitto<br/>MQTT broker"]
        MQTT <--> NR["Node-RED<br/>logic + dashboard"]
        NR --> SCREEN["Monitor<br/>(Chromium kiosk)"]
    end
    MQTT <-- "Wi-Fi / MQTT" --> N1["Node 1: Safety<br/>MQ-2, buzzer, alarm LED"]
    MQTT <-- "Wi-Fi / MQTT" --> N2["Node 2: Lighting<br/>PIR motion sensor"]
    MQTT <-- "Wi-Fi / MQTT" --> N3["Node 3: Ventilation<br/>DHT11, fan relay"]
```
 
Commands and states use separate topics. The dashboard sends a request on a `cmd` topic, and the node reports what it actually did on a `state` topic. This keeps the dashboard correct whether a change came from a button, the motion sensor, or a voice command.
 
## Hardware
 
| Used on | Parts |
|---|---|
| Hub | Raspberry Pi 4 (1 GB), 1920×1080 monitor, USB mouse, USB microphone |
| Every node | Raspberry Pi Pico W, LED with 330 Ω resistor |
| Node 1 | MQ-2 gas module, buzzer, 2N3904 transistor, red LED, resistors (330 Ω, 1 kΩ, 10 kΩ, 15 kΩ) |
| Node 2 | HC-SR501 PIR motion sensor |
| Node 3 | DHT11 module, 5 V relay module, small DC motor, breadboard power module, 9 V battery |
 
### Wiring
 
Pin numbers in parentheses are physical pins on the Pico W. On every node, the node LED connects to GP13 (pin 17) through a 330 Ω resistor.
 
**Node 1: Safety**
 
| Part | Pico W pin | Notes |
|---|---|---|
| MQ-2 VCC / GND | VBUS 5 V (pin 40) / GND | The heater needs 5 V |
| MQ-2 AO | GP26 / ADC0 (pin 31) | Through a 10 kΩ / 15 kΩ voltage divider |
| Buzzer | GP15 (pin 20) | Through a 1 kΩ resistor and the 2N3904 |
| Alarm LED | GP14 (pin 19) | Through a 330 Ω resistor |
 
> **Use the voltage divider.** The MQ-2 output can reach 5 V, but Pico inputs are limited to 3.3 V.
 
**Node 2: Lighting**
 
| Part | Pico W pin | Notes |
|---|---|---|
| PIR VCC / GND | VBUS 5 V (pin 40) / GND | |
| PIR OUT | GP16 (pin 21) | High when motion is detected |
 
**Node 3: Ventilation**
 
| Part | Pico W pin | Notes |
|---|---|---|
| DHT11 data | GP17 (pin 22) | Follow the labels printed on your module; pin order varies |
| DHT11 VCC / GND | 3V3 (pin 36) / GND | |
| Relay DC+ / DC− | VBUS 5 V (pin 40) / GND | |
| Relay IN | GP16 (pin 21) | Set the trigger jumper to **H** (high level) |
| DC motor | None | Separate 5 V supply, switched through relay COM and NO |
 
## Repository layout
 
```text
├── platformio.ini            Build environments, one per node
├── include/
│   └── secrets.h             Wi-Fi and broker settings (you create this; not committed)
├── src/
│   ├── node1_safety/         Gas alarm
│   ├── node2_lighting/       Motion and lights
│   └── node3_temp/           Temperature, humidity and fan
├── docs/
│   └── banner.png            Image at the top of this page
└── hub/
    ├── listen.py             Voice recognition service
    ├── flows.json            Node-RED flows
    └── pan_dashboard.css     Dashboard styling
```
 
## Setup
 
### 1. Set up the hub
 
These steps assume 64-bit Raspberry Pi OS with desktop.
 
1. Install the Mosquitto broker and its command-line tools:
 
   ```bash
   sudo apt update
   sudo apt install mosquitto mosquitto-clients
   ```
 
2. Create `/etc/mosquitto/conf.d/pan.conf` so the nodes can connect:
 
   ```text
   listener 1883
   allow_anonymous true
   ```
 
   This lets any device on your network send commands, so use it only on a network you trust.
 
3. Restart Mosquitto and find the hub's IP address. You will need the address in the next section.
 
   ```bash
   sudo systemctl restart mosquitto
   hostname -I
   ```
 
4. Install Node-RED using the [official Raspberry Pi instructions](https://nodered.org/docs/getting-started/raspberrypi), then start it at boot:
 
   ```bash
   sudo systemctl enable --now nodered
   ```
 
5. Open `http://<hub-ip>:1880` in a browser. Under **Manage palette**, install `@flowfuse/node-red-dashboard`.
6. Select **Import**, choose `hub/flows.json`, and deploy. The dashboard is at `http://<hub-ip>:1880/dashboard/hub`.
 
### 2. Upload the node firmware
 
1. Install [VS Code](https://code.visualstudio.com/) with the PlatformIO extension, and open this repository's folder. Git must also be installed, because PlatformIO downloads the Pico W platform with it.
2. Create `include/secrets.h`:
 
   ```cpp
   #pragma once
   #define WIFI_SSID     "your-network"
   #define WIFI_PASS     "your-password"
   #define MQTT_BROKER   "your-hub-ip"
   ```
 
   The Pico W only supports 2.4 GHz Wi-Fi.
 
3. Connect one Pico W at a time and upload its firmware:
 
   ```bash
   pio run -e node1_safety -t upload
   pio run -e node2_lighting -t upload
   pio run -e node3_vent -t upload
   ```
 
   Always choose a specific environment. Otherwise, PlatformIO uploads all three to the same board.
 
On Windows, if the upload can't connect to the Pico, use [Zadig](https://zadig.akeo.ie/) to install the WinUSB driver for **RP2 Boot (Interface 1)**.
 
### 3. Add voice control (optional)
 
1. On the hub, create a folder with a Python environment:
 
   ```bash
   mkdir ~/voice && cd ~/voice
   python3 -m venv env
   env/bin/pip install vosk paho-mqtt
   ```
 
2. Copy `hub/listen.py` into `~/voice`. Download `vosk-model-small-en-us-0.15` from the [Vosk models page](https://alphacephei.com/vosk/models) and unzip it in the same folder.
3. Run `arecord -L` to find your microphone's name, then test recognition:
 
   ```bash
   arecord -D plughw:CARD=Device,DEV=0 -f S16_LE -r 16000 -c 1 -t raw | env/bin/python listen.py
   ```
 
To start it at boot, run the same command from a systemd service.
 
### 4. Show the dashboard full-screen (optional)
 
Add this line to `~/.config/labwc/autostart` on the hub:
 
```bash
(sleep 15 && chromium --kiosk --incognito --password-store=basic http://localhost:1880/dashboard/hub) &
```
 
The layout is designed for a 1920×1080 screen.
 
## Voice commands
 
| Say | Result |
|---|---|
| "pan lights on" / "pan lights off" | Kitchen lights (the LED on every node) |
| "pan fan on" / "pan fan off" | Fan |
| "pan node one on" / "pan node one off" | One node's LED; also works with "two" and "three" |
| "pan all nodes on" / "pan all nodes off" | Every node LED |
 
To add a command, add the phrase to the `PHRASES` list in `listen.py` and to the phrase table in the Node-RED Voice flow.
 
## MQTT topics
 
The broker stores retained messages, so a device that reconnects gets the latest value immediately. `N` is 1, 2 or 3.
 
| Topic | Direction | Message | Retained |
|---|---|---|---|
| `pan/safety/smoke` | Node 1 → hub | 0–4095, every 2 s | Yes |
| `pan/safety/alarm` | Node 1 → hub | `WARMUP`, `CLEAR`, `ALARM` | Yes |
| `pan/safety/threshold` | Hub → Node 1 | 100–4095 | Yes |
| `pan/safety/silence` | Hub → Node 1 | `1` | No |
| `pan/lights/cmd` | Hub → Node 2 | `ON` / `OFF` | No |
| `pan/lights/state` | Node 2 → hub | `ON` / `OFF` | Yes |
| `pan/lights/motion` | Node 2 → hub | `1` / `0` on change | No |
| `pan/lights/auto/cmd` | Hub → Node 2 | `ON` / `OFF` | Yes |
| `pan/lights/auto/state` | Node 2 → hub | `ON` / `OFF` | Yes |
| `pan/vent/temp` | Node 3 → hub | °C, every 5 s | Yes |
| `pan/vent/humidity` | Node 3 → hub | % RH, every 5 s | Yes |
| `pan/fan/cmd` | Hub → Node 3 | `ON` / `OFF` | No |
| `pan/fan/state` | Node 3 → hub | `ON` / `OFF` | Yes |
| `pan/nodeN/status` | Node N or broker → hub | `online` / `offline` | Yes |
| `pan/nodeN/led/cmd` | Hub → Node N | `ON` / `OFF` | No |
| `pan/nodeN/led/state` | Node N → hub | `ON` / `OFF` | Yes |
| `pan/all/led/cmd` | Node 2 or hub → all nodes | `ON` / `OFF` | No |
| `pan/voice/heard` | Voice → Node-RED | Recognized phrase | No |
| `pan/voice/status` | Voice or broker → hub | `online` / `offline` | Yes |
 
To watch all traffic, run this on the hub:
 
```bash
mosquitto_sub -h localhost -t 'pan/#' -v
```
 
## Troubleshooting
 
| Problem | Fix |
|---|---|
| Wi-Fi connects, but MQTT fails with `rc=-2` | Check that `MQTT_BROKER` matches the address from `hostname -I` on the hub |
| Node won't join Wi-Fi | Check the credentials in `secrets.h` and that the network is 2.4 GHz |
| Node stops joining Wi-Fi after many uploads | Unplug the Pico for a few seconds |
| DHT11 readings fail | Follow the labels printed on the module, not an online pinout |
| A new dashboard switch does nothing | Set its values to the strings `ON` and `OFF`, not `true` and `false` |
 
## Known limitations
 
- The broker has no password.
- The hub's address is compiled into the nodes, so changing networks means uploading the firmware again.
- Kitchen Lights control goes through Node 2 and stops working if that node is offline.
- The voltage divider limits gas readings to about 3700. If the threshold is set higher than that, the alarm can't sound.
- The colors on the gas gauge don't follow the alarm threshold.
 
## Acknowledgments
 
Dr. Barsic funded and facilitated this project. Claude (Anthropic) was used for tutoring and debugging, and to write some of the code.
 