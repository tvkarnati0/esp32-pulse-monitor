#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "MAX30105.h"

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define WAVE_TOP 16                       // top pixel row of the wave area
#define WAVE_BOTTOM 63                    // bottom pixel row

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
MAX30105 particleSensor;

float wave[SCREEN_WIDTH];                 // one stored value per screen column
float baseline = 0;                       // slow average = the steady IR level
float smooth = 0;                         // lightly smoothed ripple
bool fingerOn = false;
byte skipCounter = 0;
const byte SKIP = 3;                      // store 1 of every 3 samples (3.8 seconds on screen)
unsigned long lastDraw = 0;

// Draw the stored wave on the screen
void drawWave() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Pulse wave");

  // find the smallest and largest stored values
  float minV = wave[0];
  float maxV = wave[0];
  for (int i = 1; i < SCREEN_WIDTH; i++) {
    if (wave[i] < minV) minV = wave[i];
    if (wave[i] > maxV) maxV = wave[i];
  }
  // don't magnify tiny noise: keep at least a 200-wide range
  if (maxV - minV < 200) {
    float mid = (maxV + minV) / 2;
    minV = mid - 100;
    maxV = mid + 100;
  }

  // draw a line between each pair of neighboring points
  for (int x = 1; x < SCREEN_WIDTH; x++) {
    int y1 = map((long)wave[x - 1], (long)minV, (long)maxV, WAVE_BOTTOM, WAVE_TOP);
    int y2 = map((long)wave[x],     (long)minV, (long)maxV, WAVE_BOTTOM, WAVE_TOP);
    display.drawLine(x-1, y1, x, y2, SSD1306_WHITE);
  }
  display.display();
}

void showNoFinger() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 20);
  display.println("Place finger on");
  display.println("the sensor");
  display.display();
}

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
  // power, averaging, LED mode, 400 samples/sec / 4 = 100 per second, pulse width, ADC range
  particleSensor.setup(0x1F, 4, 2, 400, 411, 4096);
}

void loop() {
  particleSensor.check();                    // pull new samples from the sensor

  while (particleSensor.available()) {
    long ir = particleSensor.getFIFOIR();    // next unread IR sample
    particleSensor.nextSample();

    if (ir < 50000) {                         // no finger
      fingerOn = false;
      continue;                               // skip to the next sample
    }

    if (!fingerOn) {                          // finger just landed: start fresh
      fingerOn = true;
      baseline = ir;
      smooth = 0;
      for (int i = 0; i < SCREEN_WIDTH; i++) wave[i] = 0;
    }

    baseline = baseline * 0.99 + ir * 0.01;   // slow average of the steady level
    float ripple = ir - baseline;             // what's left is the pulse
    smooth = smooth * 0.6 + ripple * 0.4;     // light smoothing

    skipCounter++;
    if (skipCounter >= SKIP) {
      skipCounter = 0;
      for (int i = 0; i < SCREEN_WIDTH - 1; i++) {
        wave[i] = wave[i + 1];               // slide everything one column left
      }
      wave[SCREEN_WIDTH - 1] = smooth;        // newest value at the right edge
    }
  }

  // redraw every 100 ms
  if (millis() - lastDraw > 100) {
    lastDraw = millis();
    if (fingerOn) drawWave();
    else showNoFinger();
  
  }
}