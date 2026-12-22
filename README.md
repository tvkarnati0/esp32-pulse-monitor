# esp32-pulse-monitor
# ESP32 Pulse Monitor

A heart rate and blood oxygen (SpO2) monitor built with an ESP32, a MAX30102 sensor and a 0.96" OLED. Rest a fingertip on the sensor and the OLED shows your **BPM**, your **SpO2**, and a live **pulse waveform**.

> **Not a medical device.** This is a learning project. The readings are demo values and must not be used for any medical decision. If you have symptoms or health concerns, use a certified medical device or see a doctor.

<!-- Add a photo or short video of the finished build here:
![Pulse monitor](images/pulse-monitor.jpg) -->

## Parts

| Part | Notes |
|---|---|
| ESP32 dev board | ESP32 Dev Module, powered over USB |
| MAX30102 sensor | Pulse oximeter and heart rate sensor |
| 0.96" OLED display | SSD1306, 128x64, 4-pin I2C version |
| Breadboard | Used as a junction for the shared connections |
| Male-to-male jumper wires | Plus male header pins for the sensor |

## Wiring

All three devices share the same I2C bus and the same power. Connect by **pin name**, because the pin order is different on each board.

| Signal | ESP32 | MAX30102 | OLED |
|---|---|---|---|
| Power (3.3 V) | `3V3` | `VIN` | `VCC` |
| Ground | `GND` | `GND` | `GND` |
| I2C data | `GPIO21` | `SDA` | `SDA` |
| I2C clock | `GPIO22` | `SCL` | `SCL` |

Notes:

- Use **3.3 V**, not 5 V.
- Leave the sensor's `INT`, `IRD` and `RD` pins unconnected.
- I2C addresses: OLED `0x3C`, MAX30102 `0x57`.
- Tape the sensor pins down. Loose pins cause the readings to drop to 0.

## Software setup

1. Install [Arduino IDE 2](https://www.arduino.cc/en/software).
2. Add the ESP32 board package: in **File → Preferences**, add `https://espressif.github.io/arduino-esp32/package_esp32_index.json` to "Additional boards manager URLs", then install **esp32** by Espressif in the Boards Manager.
3. Install these libraries from **Sketch → Include Library → Manage Libraries**:
   - Adafruit SSD1306 (and its dependencies: Adafruit GFX, Adafruit BusIO)
   - SparkFun MAX3010x Pulse and Proximity Sensor Library
4. Select **Tools → Board → ESP32 Dev Module** and choose your port.
5. Open `pulse_monitor/pulse_monitor.ino` and click **Upload**. If it says "Connecting...", hold the **BOOT** button on the ESP32.

Serial Monitor speed: **115200 baud**.

## Using it

1. Power the ESP32 over USB.
2. Rest a fingertip **lightly and still** on the sensor window. Pressing hard weakens the signal.
3. The waveform appears within a few seconds, BPM after about 5 to 10 seconds, and SpO2 after about 10 to 15 seconds. Values show `--` until they are ready.

## Repository layout

Each step is its own sketch, so you can follow how the project was built.

| Folder | What it does |
|---|---|
| `step1_i2c_scan` | Scans the I2C bus to confirm the wiring |
| `step2_oled_hello` | Shows text on the OLED |
| `step3_raw_ir` | Reads raw IR values from the sensor |
| `step4_bpm` | Detects heartbeats and calculates BPM |
| `step5_spo2` | Calculates SpO2 with filtering and smoothing |
| `step6_waveform` | Draws the scrolling pulse waveform |
| `pulse_monitor` | **The final project**, combining everything |

## Troubleshooting

| Problem | What to try |
|---|---|
| Scanner doesn't find `0x57` | Check the sensor's four connections and tape the pins down |
| Sensor values stuck at 0 | A loose sensor pin or jumper |
| BPM jumps around | Rest the finger more lightly, keep the hand still, and wait 10 to 15 seconds |
| SpO2 stays `--` | The signal is poor or too weak. Check the debug lines in the Serial Monitor |
| Wave is upside down | Swap `WAVE_BOTTOM` and `WAVE_TOP` in the `map()` calls |
| Nothing prints in the Serial Monitor | Check the baud rate (115200) and press the **EN** button |

## How it works

- **BPM:** the SparkFun beat detector finds heartbeat peaks in the IR signal, and BPM comes from the time between beats, averaged over several beats with outlier rejection.
- **SpO2:** red and infrared light are absorbed differently by oxygenated blood. The Maxim algorithm compares the two, and the result is filtered by signal quality and smoothed.
- **Waveform:** a slow average is subtracted from the IR signal to leave just the pulse ripple, which is scaled to the screen and scrolled.

## Limitations

- A low-cost MAX30102 clone is not calibrated and can read a few points off.
- Movement, cold fingers, bright room light and pressing too hard all reduce accuracy.
- Loose breadboard connections are the most common cause of problems.
