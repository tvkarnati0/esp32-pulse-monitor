#include <Wire.h>
#include "MAX30105.h"
#include "heartRate.h"

MAX30105 particleSensor;

const byte RATE_SIZE = 8;              // average over 8 beats (was 4)
byte rates[RATE_SIZE];
byte rateSpot = 0;
byte rateCount = 0;                    // how many slots hold real readings
byte warmup = 0;                       // beats to ignore after the finger lands
byte rejectCount = 0;                  // how many bad readings in a row
long lastBeat = 0;
float beatsPerMinute = 0;
int beatAvg = 0;

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    Serial.println("Sensor not found");
    for (;;);
  }

  // CHANGED: lower LED power (0x1F) and 400 samples/sec (100/sec after averaging)
  particleSensor.setup(0x1F, 4, 2, 400, 411, 4096);
}

void loop() {
  long irValue = particleSensor.getIR();

  if (irValue < 50000) {
    Serial.println("No finger");
    warmup = 0;
    rateCount = 0;                     // start fresh when the finger lifts
    rateSpot = 0;
    rejectCount = 0;
    lastBeat = 0;
    delay(200);
    return;
  }

  if (checkForBeat(irValue)) {
    long delta = millis() - lastBeat;
    lastBeat = millis();
    beatsPerMinute = 60 / (delta / 1000.0);
    if (warmup < 3) {                  // still settling, throw this beat away
      warmup++;
      return;
    }

    // NEW: two checks instead of one
    bool plausible = beatsPerMinute < 180 && beatsPerMinute > 40;
    bool outlier = rateCount >= 4 && abs(beatsPerMinute - beatAvg) > 0.3 * beatAvg;

    if (plausible && !outlier) {
      rejectCount = 0;
      rates[rateSpot++] = (byte)beatsPerMinute;
      rateSpot %= RATE_SIZE;
      if (rateCount < RATE_SIZE) rateCount++;

      beatAvg = 0;
      for (byte x = 0; x < rateCount; x++) {     // CHANGED: only the real readings
        beatAvg += rates[x];
      }
      beatAvg /= rateCount;

      Serial.print("BPM=");
      Serial.print(beatsPerMinute);
      Serial.print("  Avg BPM=");
      Serial.println(beatAvg);
    } else {
      rejectCount++;
      if (rejectCount > 6) {           // too many bad readings: the average may be wrong
        Serial.println("Signal unstable, resetting average");
        rateCount = 0;
        rateSpot = 0;
        rejectCount = 0;
      }
    }
  }
}