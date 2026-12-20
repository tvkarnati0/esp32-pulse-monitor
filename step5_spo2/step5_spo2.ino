#include <Wire.h>
#include "MAX30105.h"
#include "spo2_algorithm.h"

MAX30105 particleSensor;

// ===================== SETTINGS YOU CAN TUNE =====================
#define BUFFER_SIZE 100                 // samples analysed at once (4 seconds at 25/sec)

const long  FINGER_THRESHOLD = 50000;   // IR below this = no finger on the sensor
const int   SPO2_MIN = 70;              // reject SpO2 below this (junk for a healthy finger)
const int   SPO2_MAX = 100;             // reject SpO2 above this (impossible)
const float RIPPLE_MIN_PCT = 0.3;       // pulse ripple smaller than this % = too weak
const float RIPPLE_MAX_PCT = 4.0;       // ripple bigger than this % = motion, not a pulse
const int   MAX_JUMP = 5;               // reject a reading this far from the average
const byte  MAX_REJECTS = 8;            // after this many rejections in a row, start over
const byte  SPO2_SIZE = 5;              // how many accepted readings to average

// ===================== DATA STORAGE =====================
uint32_t irBuffer[BUFFER_SIZE];         // last 100 infrared samples
uint32_t redBuffer[BUFFER_SIZE];        // last 100 red samples

// The algorithm writes its answers into these (it needs all four)
int32_t spo2;
int8_t  validSPO2;
int32_t heartRate;                      // not used: this value is unreliable on your sensor
int8_t  validHeartRate;

// Smoothing storage (same pattern as the Step 4 BPM average)
byte spo2Values[SPO2_SIZE];             // the last accepted readings
byte spo2Spot = 0;                      // which slot to fill next
byte spo2Count = 0;                     // how many slots hold real readings
int  spo2Avg = 0;                       // the smoothed result
byte rejectCount = 0;                   // consecutive rejected readings

// ===================== HELPER FUNCTIONS =====================

// Forget the smoothed history (used when the finger lifts or the average goes bad)
void resetAverage() {
  spo2Spot = 0;
  spo2Count = 0;
  spo2Avg = 0;
  rejectCount = 0;
}

// Read one new red + IR sample from the sensor into slot i of the buffers
void readSample(byte i) {
  while (particleSensor.available() == false) {
    particleSensor.check();             // ask the sensor for new data
  }
  redBuffer[i] = particleSensor.getRed();
  irBuffer[i]  = particleSensor.getIR();
  particleSensor.nextSample();          // done with this sample, move to the next
}

// ===================== SETUP =====================
void setup() {
  Serial.begin(115200);
  delay(1500);                          // time for the Serial Monitor to connect
  Wire.begin(21, 22);

  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    Serial.println("Sensor not found");
    for (;;);
  }

  // LED power 0x1F (medium, avoids saturation), 8-sample hardware averaging,
  // mode 2 (red + IR), 200 samples/sec / 8 = 25 samples/sec output,
  // pulse width 411, ADC range 4096.
  // The SpO2 algorithm expects 25 samples/sec.
  particleSensor.setup(0x1F, 8, 2, 200, 411, 4096);

  Serial.println("Rest a finger lightly on the sensor and hold still...");

  // Collect the first full buffer of samples
  for (byte i = 0; i < BUFFER_SIZE; i++) {
    readSample(i);
  }
}

// ===================== MAIN LOOP =====================
void loop() {
  // 1. Slide the window: move the newest 75 samples to the front
  for (byte i = 25; i < BUFFER_SIZE; i++) {
    redBuffer[i - 25] = redBuffer[i];
    irBuffer[i - 25]  = irBuffer[i];
  }

  // 2. Collect 25 fresh samples into the empty end
  for (byte i = 75; i < BUFFER_SIZE; i++) {
    readSample(i);
  }

  // 3. Run the library's SpO2 algorithm on the buffers
  maxim_heart_rate_and_oxygen_saturation(irBuffer, BUFFER_SIZE, redBuffer,
                                         &spo2, &validSPO2, &heartRate, &validHeartRate);

  // FILTER 1: is a finger on the sensor?
  if (irBuffer[BUFFER_SIZE - 1] < FINGER_THRESHOLD) {
    Serial.println("No finger");
    resetAverage();                     // start fresh next time a finger lands
    return;                             // end this pass of loop()
  }

  // Measure the pulse ripple: how much IR varies compared to its average level
  uint32_t irMin = irBuffer[0];
  uint32_t irMax = irBuffer[0];
  unsigned long irSum = 0;
  for (byte i = 0; i < BUFFER_SIZE; i++) {
    if (irBuffer[i] < irMin) irMin = irBuffer[i];
    if (irBuffer[i] > irMax) irMax = irBuffer[i];
    irSum += irBuffer[i];
  }
  float irMean = irSum / (float)BUFFER_SIZE;
  float ripplePct = (irMax - irMin) * 100.0 / irMean;

  // FILTER 2: is the ripple a believable heartbeat size?
  if (ripplePct < RIPPLE_MIN_PCT || ripplePct > RIPPLE_MAX_PCT) {
    Serial.print("Signal poor, ripple ");
    Serial.print(ripplePct, 1);
    Serial.println("%");
    return;
  }

  // FILTER 3: did the algorithm trust its result, and is it a believable value?
  if (validSPO2 != 1 || spo2 < SPO2_MIN || spo2 > SPO2_MAX) {
    Serial.println("Calculating...");
    return;
  }

  // FILTER 4: is it far from the running average? (ignored until 3 readings exist)
  if (spo2Count >= 3 && abs(spo2 - spo2Avg) > MAX_JUMP) {
    rejectCount++;
    Serial.println("Reading rejected (jump)");
    if (rejectCount > MAX_REJECTS) {    // the average itself may be wrong
      Serial.println("Starting over");
      resetAverage();
    }
    return;
  }

  // The reading passed every filter: store it and update the average
  rejectCount = 0;
  spo2Values[spo2Spot++] = (byte)spo2;
  spo2Spot %= SPO2_SIZE;                // wrap around, overwriting the oldest
  if (spo2Count < SPO2_SIZE) spo2Count++;

  int sum = 0;
  for (byte x = 0; x < spo2Count; x++) {
    sum += spo2Values[x];
  }
  spo2Avg = sum / spo2Count;            // divide by real readings, not by 5

  Serial.print("SpO2 avg=");
  Serial.print(spo2Avg);
  Serial.print("%   (raw ");
  Serial.print(spo2);
  Serial.print(", ripple ");
  Serial.print(ripplePct, 1);
  Serial.print("%)");
  if (spo2Avg < 90) {
    Serial.print("  LOW or poor signal: verify with a real oximeter");
  }
  Serial.println();
}