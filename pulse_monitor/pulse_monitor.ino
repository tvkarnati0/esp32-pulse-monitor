#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "MAX30105.h"
#include "heartRate.h"
#include "spo2_algorithm.h"

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define WAVE_TOP 20                       // wave area starts below the header
#define WAVE_BOTTOM 63
#define BUFFER_SIZE 100                   // SpO2 window: 100 samples = 4 seconds at 25/sec

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
MAX30105 particleSensor;

// ===================== SETTINGS YOU CAN TUNE =====================
const long  FINGER_THRESHOLD = 50000;     // IR below this = no finger
const byte  DECIMATE = 4;                 // average 4 samples into 1 (100/sec becomes 25/sec)
const byte  SKIP = 3;                     // waveform keeps 1 of every 3 samples
const byte  RATE_SIZE = 8;                // BPM readings to average
const byte  SPO2_SIZE = 5;                // SpO2 readings to average
const int   SPO2_MIN = 70;                // below this is noise, not oxygen
const int   SPO2_MAX = 100;
const int   MAX_JUMP = 5;                 // reject SpO2 this far from the average
const byte  MAX_REJECTS = 8;              // this many rejects in a row = start over
const float RIPPLE_MIN_PCT = 0.3;         // pulse ripple outside this range = poor signal
const float RIPPLE_MAX_PCT = 6.0;

// ===================== SAVED STATE =====================
bool fingerOn = false;
unsigned long lastDraw = 0;

// waveform (Step 6)
float wave[SCREEN_WIDTH];
float baseline = 0;
float smooth = 0;
byte skipCounter = 0;

// BPM (Step 4)
byte rates[RATE_SIZE];
byte rateSpot = 0;
byte rateCount = 0;
byte beatWarmup = 0;
byte beatRejects = 0;
long lastBeat = 0;
int beatAvg = 0;

// SpO2 (Step 5)
uint32_t irBuffer[BUFFER_SIZE];
uint32_t redBuffer[BUFFER_SIZE];
int32_t spo2;
int8_t validSPO2;
int32_t hrUnused;                         // the algorithm requires these two,
int8_t validHrUnused;                     // but we use the Step 4 BPM instead
unsigned long irSum = 0;                  // running totals for averaging 4 samples
unsigned long redSum = 0;
byte decimateCount = 0;
int bufferCount = 0;                      // how many slots hold real data
byte newSamples = 0;
byte spo2Values[SPO2_SIZE];
byte spo2Spot = 0;
byte spo2Count = 0;
byte spo2Rejects = 0;
int spo2Avg = 0;

// ===================== RESET =====================
// Forget everything: used at startup and when the finger lifts
void resetAll() {
  for (int i = 0; i < SCREEN_WIDTH; i++) wave[i] = 0;
  smooth = 0;
  skipCounter = 0;
  rateSpot = 0; rateCount = 0; beatWarmup = 0; beatRejects = 0; lastBeat = 0; beatAvg = 0;
  irSum = 0; redSum = 0; decimateCount = 0; bufferCount = 0; newSamples = 0;
  spo2Spot = 0; spo2Count = 0; spo2Rejects = 0; spo2Avg = 0;
}

// ===================== JOB 1: WAVEFORM =====================
void updateWave(long ir) {
  baseline = baseline * 0.99 + ir * 0.01;       // slow average of the steady level
  float ripple = ir - baseline;                 // what's left is the pulse
  smooth = smooth * 0.6 + ripple * 0.4;

  skipCounter++;
  if (skipCounter >= SKIP) {
    skipCounter = 0;
    for (int i = 0; i < SCREEN_WIDTH - 1; i++) {
      wave[i] = wave[i + 1];                    // scroll left
    }
    wave[SCREEN_WIDTH - 1] = smooth;            // newest value at the right edge
  }
}

// ===================== JOB 2: BPM =====================
void updateBeat(long ir) {
  if (!checkForBeat(ir)) return;                  // not a beat: nothing to do

  long delta = millis() - lastBeat;             // time since the previous beat
  lastBeat = millis();

  if (beatWarmup < 3) {                         // ignore the first beats after the finger lands
    beatWarmup++;
    return;
  }

  float bpm = 60 / (delta / 1000.0);
  bool plausible = bpm > 40 && bpm < 180;
  bool outlier = rateCount >= 4 && abs(bpm - beatAvg) > 0.3 * beatAvg;

  if (plausible && !outlier) {
    beatRejects = 0;
    rates[rateSpot++] = (byte)bpm;
    rateSpot %= RATE_SIZE;
    if (rateCount < RATE_SIZE) rateCount++;

    int sum = 0;
    for (byte x = 0; x < rateCount; x++) sum += rates[x];
    beatAvg = sum / rateCount;
  } else {
    beatRejects++;
    if (beatRejects > 6) {                      // the average may be wrong: start over
      rateSpot = 0; rateCount = 0; beatRejects = 0; beatAvg = 0;
    }
  }
}

// ===================== JOB 3: SpO2 =====================
// Runs the algorithm on the full buffer and applies the filters from Step 5
void updateSpO2() {
  maxim_heart_rate_and_oxygen_saturation(irBuffer, BUFFER_SIZE, redBuffer,
                                         &spo2, &validSPO2, &hrUnused, &validHrUnused);

  // ripple size as a percentage of the steady level
  uint32_t irMin = irBuffer[0];
  uint32_t irMax = irBuffer[0];
  unsigned long levelSum = 0;
  for (int i = 0; i < BUFFER_SIZE; i++) {
    if (irBuffer[i] < irMin) irMin = irBuffer[i];
    if (irBuffer[i] > irMax) irMax = irBuffer[i];
    levelSum += irBuffer[i];
  }
  float ripplePct = (irMax - irMin) * 100.0 / (levelSum / (float)BUFFER_SIZE);

  // debug line: delete once it works
  Serial.print("raw SpO2="); Serial.print(spo2);
  Serial.print(" valid="); Serial.print(validSPO2);
  Serial.print(" ripple%="); Serial.println(ripplePct, 1);

  if (ripplePct < RIPPLE_MIN_PCT || ripplePct > RIPPLE_MAX_PCT) return;       // poor signal
  if (validSPO2 != 1 || spo2 < SPO2_MIN || spo2 > SPO2_MAX) return;           // not trusted

  if (spo2Count >= 3 && abs(spo2 - spo2Avg) > MAX_JUMP) {                     // far from average
    spo2Rejects++;
    if (spo2Rejects > MAX_REJECTS) {
      spo2Spot = 0; spo2Count = 0; spo2Rejects = 0; spo2Avg = 0;
    }
    return;
  }

  spo2Rejects = 0;
  spo2Values[spo2Spot++] = (byte)spo2;
  spo2Spot %= SPO2_SIZE;
  if (spo2Count < SPO2_SIZE) spo2Count++;

  int sum = 0;
  for (byte x = 0; x < spo2Count; x++) sum += spo2Values[x];
  spo2Avg = sum / spo2Count;
}

// Collects 4 samples, averages them into 1, and adds that to the SpO2 buffers
void addSpO2Sample(long red, long ir) {
  redSum += red;
  irSum += ir;
  decimateCount++;
  if (decimateCount < DECIMATE) return;         // not enough samples yet

  uint32_t redAvg = redSum / 4;          // average of the 4 samples
  uint32_t irAvg = irSum / DECIMATE;
  redSum = 0; irSum = 0; decimateCount = 0;

  for (int i = 0; i < BUFFER_SIZE - 1; i++) {   // shift everything one slot left
    redBuffer[i] = redBuffer[i + 1];
    irBuffer[i] = irBuffer[i + 1];
  }
  redBuffer[BUFFER_SIZE - 1] = redAvg;          // newest value at the end
  irBuffer[BUFFER_SIZE - 1] = irAvg;

  if (bufferCount < BUFFER_SIZE) bufferCount++;
  newSamples++;

  // run once the buffer is full, then again after every 25 new samples (about 1 second)
  if (bufferCount == BUFFER_SIZE && newSamples >= 25) {
    newSamples = 0;
    updateSpO2();
  }
}

// ===================== DISPLAY =====================
void drawScreen() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  // BPM, big, on the left
  display.setTextSize(2);
  display.setCursor(0, 0);
  if (beatAvg > 0) display.print(beatAvg); else display.print("--");
  display.setTextSize(1);
  display.setCursor(38, 8);
  display.print("bpm");

  // SpO2, big, on the right
  display.setTextSize(2);
  display.setCursor(70, 0);
  if (spo2Avg > 0) display.print(spo2Avg); else display.print("--");
  display.setTextSize(1);
  display.setCursor(108, 8);
  display.print("%");

  // divider line between the numbers and the wave
  display.drawFastHLine(0, 18, SCREEN_WIDTH, SSD1306_WHITE);

  if (!fingerOn) {
    display.setCursor(20, 38);
    display.print("Place finger on");
    display.setCursor(35, 48);
    display.print("the sensor");
    display.display();
    return;
  }

  // scale the stored wave to the screen
  float minV = wave[0];
  float maxV = wave[0];
  for (int i = 1; i < SCREEN_WIDTH; i++) {
    if (wave[i] < minV) minV = wave[i];
    if (wave[i] > maxV) maxV = wave[i];
  }
  if (maxV - minV < 200) {                       // don't magnify tiny noise
    float mid = (maxV + minV) / 2;
    minV = mid - 100;
    maxV = mid + 100;
  }
  for (int x = 1; x < SCREEN_WIDTH; x++) {
    int y1 = map((long)wave[x - 1], (long)minV, (long)maxV, WAVE_BOTTOM, WAVE_TOP);
    int y2 = map((long)wave[x],     (long)minV, (long)maxV, WAVE_BOTTOM, WAVE_TOP);
    display.drawLine(x - 1, y1, x, y2, SSD1306_WHITE);
  }
  display.display();
}

// ===================== SETUP & LOOP =====================
void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("Display failed");
    for (;;);
  }
  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    Serial.println("Sensor not found");
    for (;;);
  }
  // 400 samples/sec averaged by 4 = 100 samples/sec
  particleSensor.setup(0x1F, 4, 2, 400, 411, 4096);
  resetAll();
}

void loop() {
  particleSensor.check();                        // pull new samples from the sensor

  while (particleSensor.available()) {
    long ir = particleSensor.getFIFOIR();
    long red = particleSensor.getFIFORed();      // the matching red sample
    particleSensor.nextSample();

    if (ir < FINGER_THRESHOLD) {                 // no finger
      if (fingerOn) {
        fingerOn = false;
        resetAll();                              // forget old readings
      }
      continue;                                  // next sample
    }

    if (!fingerOn) {                             // finger just landed
      fingerOn = true;
      baseline = ir;
    }

    updateWave(ir);                              // job 1
    updateBeat(ir);                              // job 2
    addSpO2Sample(red, ir);                      // job 3
  }

  if (millis() - lastDraw > 150) {               // redraw every 150 ms
    lastDraw = millis();
    drawScreen();
  }
}