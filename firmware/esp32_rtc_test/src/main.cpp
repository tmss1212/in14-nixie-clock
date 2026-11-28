#include <Arduino.h>
#include <Wire.h>
#include <RTClib.h>
#include <U8g2lib.h>
#include <TinyGPSPlus.h>
#include <Adafruit_NeoPixel.h>

// =====================================================
// 6-Tube Nixie Clock Integrated Code
//
// Features:
// - Boot animation
// - Hourly anti-poisoning
// - Timezone switch roll animation
// - GPS sync success/fail animation
// - BUTTON1 short: LED mode
// - BUTTON1 long : LED brightness
// - BUTTON2 short: timezone switch
// - BUTTON2 long : GPS sync sequence
//
// Upload with 12V disconnected.
// After upload, disconnect USB.
// Install ESP32 back to board.
// Then power from 12V only.
// =====================================================


// =====================================================
// Pin assignment
// =====================================================

// I2C
const int I2C_SCL_PIN = 21;
const int I2C_SDA_PIN = 22;

// GPS
const int GPS_RX_PIN = 16;   // ESP32 RX <- GPS TX
const int GPS_TX_PIN = 17;   // ESP32 TX -> GPS RX
const uint32_t GPS_BAUD = 9600;

// Buttons
const int BUTTON1_PIN = 18;  // short=LED mode, long=LED brightness
const int BUTTON2_PIN = 19;  // short=timezone, long=GPS sync sequence

// HV5122 control
const int HV_DATA_PIN = 23;
const int HV_CLK_PIN  = 27;
const int HV_STR_PIN  = 32;
const int HV_OE_PIN   = 33;

// SK6812 RGBW
const int LED_DIN_PIN = 14;
const int LED_COUNT = 6;


// =====================================================
// Devices
// =====================================================

RTC_DS3231 rtc;

// OLEDがSH1106の場合
U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

// OLEDがSSD1306の場合は上をコメントアウトしてこちらを使う
// U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

HardwareSerial gpsSerial(2);
TinyGPSPlus gps;

Adafruit_NeoPixel strip(
  LED_COUNT,
  LED_DIN_PIN,
  NEO_GRBW + NEO_KHZ800
);


// =====================================================
// HV5122 configuration
// =====================================================

const bool HV_OFF_BIT = false;
const bool HV_ON_BIT  = true;

// 実機で正解だった設定
const bool SHIFT_LSB_FIRST = false;

// ESP32 -> HV5122 #1 DIN, #1 DOUT -> HV5122 #2 DIN
const bool SHIFT_CHIP2_FIRST = true;


// =====================================================
// Nixie mapping
// chip: 1 or 2
// hvout: 1-32
// digit index = displayed digit 0-9
// =====================================================

struct HvPoint {
  uint8_t chip;
  uint8_t hvout;
};

const HvPoint nixieMap[6][10] = {
  // NIXIE1
  {
    {1,  8},  // 0
    {1,  9},  // 1
    {1, 10},  // 2
    {1, 11},  // 3
    {1, 12},  // 4
    {1, 13},  // 5
    {1, 14},  // 6
    {1, 15},  // 7
    {1, 16},  // 8
    {1, 17}   // 9
  },

  // NIXIE2
  {
    {1,  5},  // 0
    {1,  6},  // 1
    {1,  7},  // 2
    {1, 18},  // 3
    {1, 19},  // 4
    {1, 20},  // 5
    {1, 21},  // 6
    {1, 22},  // 7
    {1,  3},  // 8
    {1,  4}   // 9
  },

  // NIXIE3
  {
    {2, 32},  // 0
    {2, 10},  // 1
    {1,  1},  // 2
    {1,  2},  // 3
    {1, 23},  // 4
    {1, 24},  // 5
    {1, 25},  // 6
    {1, 26},  // 7
    {1, 27},  // 8
    {1, 28}   // 9
  },

  // NIXIE4
  {
    {2,  6},  // 0
    {2,  7},  // 1
    {2,  8},  // 2
    {1, 29},  // 3
    {1, 30},  // 4
    {1, 31},  // 5
    {1, 32},  // 6
    {2, 11},  // 7
    {2,  4},  // 8
    {2,  5}   // 9
  },

  // NIXIE5
  {
    {2, 23},  // 0
    {2,  1},  // 1
    {2,  2},  // 2
    {2,  3},  // 3
    {2, 12},  // 4
    {2, 13},  // 5
    {2, 14},  // 6
    {2, 15},  // 7
    {2, 16},  // 8
    {2, 17}   // 9
  },

  // NIXIE6
  {
    {2, 26},  // 0
    {2, 25},  // 1
    {2, 24},  // 2
    {2, 18},  // 3
    {2, 19},  // 4
    {2, 20},  // 5
    {2, 21},  // 6
    {2, 22},  // 7
    {2, 28},  // 8
    {2, 27}   // 9
  }
};


// =====================================================
// Time zone
// =====================================================

enum DisplayZone {
  ZONE_NEW_YORK = 0,
  ZONE_MOSCOW,
  ZONE_BERLIN,
  ZONE_BEIJING,
  ZONE_TOKYO,
  ZONE_COUNT
};

DisplayZone currentZone = ZONE_NEW_YORK;


// =====================================================
// Clock mode
// =====================================================

enum ClockMode {
  MODE_NORMAL = 0,
  MODE_HOURLY_ANTI_POISON,
  MODE_GPS_ANTI_POISON,
  MODE_REVEAL_TIME,
  MODE_ROLL_TIME
};

ClockMode clockMode = MODE_NORMAL;


// =====================================================
// Button / states
// =====================================================

const unsigned long DEBOUNCE_MS = 50;
const unsigned long LONG_PRESS_MS = 1500;

bool lastRawButton1 = HIGH;
bool lastRawButton2 = HIGH;
bool stableButton1 = HIGH;
bool stableButton2 = HIGH;

unsigned long lastButton1DebounceMs = 0;
unsigned long lastButton2DebounceMs = 0;

bool button1PressActive = false;
bool button1LongHandled = false;
unsigned long button1PressedAt = 0;

bool button2PressActive = false;
bool button2LongHandled = false;
unsigned long button2PressedAt = 0;


// =====================================================
// LED states
// =====================================================

int ledMode = 0;  // 0=off, 1=red, 2=green, 3=blue, 4=white, 5=RGB pattern

const uint8_t LED_BRIGHTNESS_LEVELS[] = {8, 20, 45, 80};
const int LED_BRIGHTNESS_LEVEL_COUNT = sizeof(LED_BRIGHTNESS_LEVELS) / sizeof(LED_BRIGHTNESS_LEVELS[0]);
int ledBrightnessIndex = 1;


// =====================================================
// Timing states
// =====================================================

unsigned long lastOledMs = 0;
unsigned long lastGpsPrintMs = 0;
unsigned long lastNixieUpdateMs = 0;

int nixieDigits[6] = {0, 0, 0, 0, 0, 0};

uint32_t lastHourlyAntiPoisonKey = 0;


// =====================================================
// Animation states
// =====================================================

const unsigned long ANTI_POISON_DURATION_MS = 5000;
const unsigned long ANTI_POISON_STEP_MS = 90;

const unsigned long REVEAL_STEP_MS = 350;

const unsigned long ROLL_STEP_MS = 55;
const int ROLL_TOTAL_STEPS = 22;

unsigned long antiPoisonStartedMs = 0;
unsigned long lastAntiPoisonStepMs = 0;
int antiPoisonDigit = 0;

unsigned long lastRevealStepMs = 0;
int revealCount = 0;
int revealDigits[6] = {0, 0, 0, 0, 0, 0};

unsigned long lastRollStepMs = 0;
int rollStep = 0;
int rollTargetDigits[6] = {0, 0, 0, 0, 0, 0};

bool lastGpsSyncOk = false;
unsigned long gpsStatusDisplayUntilMs = 0;


// =====================================================
// Function declarations
// =====================================================

void setupHvPins();
void hvForceOffState();
void hvOutputEnableState();
void hvPulseClockFallingEdge();
void hvShiftBit(bool bitValue);
void hvWriteOneChip(bool chipData[33]);
void hvWrite64(bool chip1[33], bool chip2[33]);
void hvAllOff();
void hvShowDigits(const int digits[6]);

void setupLed();
void updateLed();
void cycleLedBrightness();

void handleButton1();
void handleButton2();

void processGpsStream();
bool getUtcFromGps(DateTime& gpsUtc);
void printGpsStatus();

void runBootAnimation();

void updateClockDisplay();
void splitTimeToDigits(const DateTime& dt, int digits[6]);

void checkHourlyAntiPoison();
uint32_t makeHourlyKey(const DateTime& localTime);

void startHourlyAntiPoison();
void startGpsSyncSequence();
void updateAnimations();
void updateAntiPoison();
void showAntiPoisonPattern();
bool syncRtcFromGpsIfAvailable();

void startRevealTimeFromCurrentRtc();
void startRevealTimeFromDigits(const int digits[6]);
void updateRevealTime();
void showRevealDigits();

void startRollToCurrentTime();
void startRollToDigits(const int digits[6]);
void updateRollTime();
void showRollFrame();

const char* getZoneName(DisplayZone zone);
void advanceZone();

bool isDstNewYork(const DateTime& utc);
bool isDstBerlin(const DateTime& utc);
int getUtcOffsetHours(const DateTime& utc, DisplayZone zone);
DateTime applyHourOffset(const DateTime& base, int offsetHours);
DateTime convertUtcToZone(const DateTime& utc, DisplayZone zone);

void updateOled();
void scanI2C();


// =====================================================
// setup
// =====================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("=====================================");
  Serial.println("6-Tube Nixie Clock Integrated Code");
  Serial.println("Boot / Anti-poison / Roll / GPS Sync");
  Serial.println("SHIFT_LSB_FIRST = false");
  Serial.println("NIXIE3 0 = #2 HVout32");
  Serial.println("=====================================");

  pinMode(BUTTON1_PIN, INPUT_PULLUP);
  pinMode(BUTTON2_PIN, INPUT_PULLUP);

  setupHvPins();

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  scanI2C();

  u8g2.begin();
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 12, "NIXIE CLOCK INIT");
  u8g2.drawStr(0, 28, "BOOT SEQUENCE");
  u8g2.sendBuffer();

  setupLed();

  gpsSerial.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  if (!rtc.begin()) {
    Serial.println("[RTC] ERROR: DS3231 not found");

    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(0, 12, "RTC NOT FOUND");
    u8g2.drawStr(0, 28, "Check wiring");
    u8g2.sendBuffer();
  } else {
    Serial.println("[RTC] DS3231 found");

    if (rtc.lostPower()) {
      Serial.println("[RTC] Lost power. Set to compile time.");
      rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    }
  }

  hvAllOff();

  ledMode = 0;
  updateLed();

  runBootAnimation();

  startRevealTimeFromCurrentRtc();
  updateOled();

  Serial.println("[READY]");
}


// =====================================================
// loop
// =====================================================

void loop() {
  processGpsStream();

  handleButton1();
  handleButton2();

  updateAnimations();

  if (clockMode == MODE_NORMAL && millis() - lastNixieUpdateMs >= 1000) {
    lastNixieUpdateMs = millis();
    updateClockDisplay();
    checkHourlyAntiPoison();
  }

  if (millis() - lastOledMs >= 1000) {
    lastOledMs = millis();
    updateOled();
  }

  if (millis() - lastGpsPrintMs >= 3000) {
    lastGpsPrintMs = millis();
    printGpsStatus();
  }
}


// =====================================================
// HV5122 functions
// =====================================================

void setupHvPins() {
  pinMode(HV_DATA_PIN, OUTPUT);
  pinMode(HV_CLK_PIN, OUTPUT);
  pinMode(HV_STR_PIN, OUTPUT);
  pinMode(HV_OE_PIN, OUTPUT);

  digitalWrite(HV_DATA_PIN, LOW);
  digitalWrite(HV_CLK_PIN, HIGH);

  // STR LOW = All ON, so keep HIGH.
  digitalWrite(HV_STR_PIN, HIGH);

  // OE LOW + STR HIGH = force OFF / load.
  digitalWrite(HV_OE_PIN, LOW);

  delay(10);
}

void hvForceOffState() {
  digitalWrite(HV_STR_PIN, HIGH);
  digitalWrite(HV_OE_PIN, LOW);
  delayMicroseconds(10);
}

void hvOutputEnableState() {
  digitalWrite(HV_STR_PIN, HIGH);
  digitalWrite(HV_OE_PIN, HIGH);
  delayMicroseconds(10);
}

void hvPulseClockFallingEdge() {
  digitalWrite(HV_CLK_PIN, HIGH);
  delayMicroseconds(5);

  digitalWrite(HV_CLK_PIN, LOW);
  delayMicroseconds(5);

  digitalWrite(HV_CLK_PIN, HIGH);
  delayMicroseconds(5);
}

void hvShiftBit(bool bitValue) {
  digitalWrite(HV_DATA_PIN, bitValue ? HIGH : LOW);
  delayMicroseconds(5);
  hvPulseClockFallingEdge();
}

void hvWriteOneChip(bool chipData[33]) {
  if (SHIFT_LSB_FIRST) {
    for (int hvout = 1; hvout <= 32; hvout++) {
      hvShiftBit(chipData[hvout]);
    }
  } else {
    for (int hvout = 32; hvout >= 1; hvout--) {
      hvShiftBit(chipData[hvout]);
    }
  }
}

void hvWrite64(bool chip1[33], bool chip2[33]) {
  hvForceOffState();

  if (SHIFT_CHIP2_FIRST) {
    hvWriteOneChip(chip2);
    hvWriteOneChip(chip1);
  } else {
    hvWriteOneChip(chip1);
    hvWriteOneChip(chip2);
  }

  hvOutputEnableState();
}

void hvAllOff() {
  bool chip1[33];
  bool chip2[33];

  for (int i = 0; i < 33; i++) {
    chip1[i] = HV_OFF_BIT;
    chip2[i] = HV_OFF_BIT;
  }

  hvWrite64(chip1, chip2);
}

void hvShowDigits(const int digits[6]) {
  bool chip1[33];
  bool chip2[33];

  for (int i = 0; i < 33; i++) {
    chip1[i] = HV_OFF_BIT;
    chip2[i] = HV_OFF_BIT;
  }

  for (int tube = 0; tube < 6; tube++) {
    int d = digits[tube];

    if (d < 0 || d > 9) {
      continue;
    }

    HvPoint p = nixieMap[tube][d];

    if (p.hvout < 1 || p.hvout > 32) {
      continue;
    }

    if (p.chip == 1) {
      chip1[p.hvout] = HV_ON_BIT;
    } else if (p.chip == 2) {
      chip2[p.hvout] = HV_ON_BIT;
    }
  }

  hvWrite64(chip1, chip2);
}


// =====================================================
// LED
// =====================================================

void setupLed() {
  strip.begin();
  strip.setBrightness(LED_BRIGHTNESS_LEVELS[ledBrightnessIndex]);
  strip.clear();
  strip.show();
}

void updateLed() {
  strip.setBrightness(LED_BRIGHTNESS_LEVELS[ledBrightnessIndex]);
  strip.clear();

  switch (ledMode) {
    case 0:
      break;

    case 1:
      for (int i = 0; i < LED_COUNT; i++) {
        strip.setPixelColor(i, strip.Color(80, 0, 0, 0));
      }
      break;

    case 2:
      for (int i = 0; i < LED_COUNT; i++) {
        strip.setPixelColor(i, strip.Color(0, 80, 0, 0));
      }
      break;

    case 3:
      for (int i = 0; i < LED_COUNT; i++) {
        strip.setPixelColor(i, strip.Color(0, 0, 80, 0));
      }
      break;

    case 4:
      for (int i = 0; i < LED_COUNT; i++) {
        strip.setPixelColor(i, strip.Color(0, 0, 0, 100));
      }
      break;

    case 5:
      for (int i = 0; i < LED_COUNT; i++) {
        if (i % 3 == 0) {
          strip.setPixelColor(i, strip.Color(80, 0, 0, 0));
        } else if (i % 3 == 1) {
          strip.setPixelColor(i, strip.Color(0, 80, 0, 0));
        } else {
          strip.setPixelColor(i, strip.Color(0, 0, 80, 0));
        }
      }
      break;
  }

  strip.show();

  Serial.print("[LED] Mode = ");
  Serial.print(ledMode);
  Serial.print(" Brightness = ");
  Serial.println(LED_BRIGHTNESS_LEVELS[ledBrightnessIndex]);
}

void cycleLedBrightness() {
  ledBrightnessIndex++;
  if (ledBrightnessIndex >= LED_BRIGHTNESS_LEVEL_COUNT) {
    ledBrightnessIndex = 0;
  }

  updateLed();

  Serial.print("[LED] Brightness index = ");
  Serial.println(ledBrightnessIndex);
}


// =====================================================
// Buttons
// =====================================================

void handleButton1() {
  bool raw = digitalRead(BUTTON1_PIN);

  if (raw != lastRawButton1) {
    lastButton1DebounceMs = millis();
  }

  if ((millis() - lastButton1DebounceMs) > DEBOUNCE_MS) {
    if (raw != stableButton1) {
      stableButton1 = raw;

      if (stableButton1 == LOW) {
        button1PressActive = true;
        button1LongHandled = false;
        button1PressedAt = millis();
      }

      if (stableButton1 == HIGH && button1PressActive) {
        unsigned long pressMs = millis() - button1PressedAt;

        if (!button1LongHandled && pressMs < LONG_PRESS_MS) {
          ledMode++;
          if (ledMode > 5) {
            ledMode = 0;
          }

          updateLed();
          updateOled();
        }

        button1PressActive = false;
      }
    }
  }

  if (button1PressActive && !button1LongHandled) {
    if ((millis() - button1PressedAt) >= LONG_PRESS_MS) {
      button1LongHandled = true;

      cycleLedBrightness();
      updateOled();
    }
  }

  lastRawButton1 = raw;
}

void handleButton2() {
  bool raw = digitalRead(BUTTON2_PIN);

  if (raw != lastRawButton2) {
    lastButton2DebounceMs = millis();
  }

  if ((millis() - lastButton2DebounceMs) > DEBOUNCE_MS) {
    if (raw != stableButton2) {
      stableButton2 = raw;

      if (stableButton2 == LOW) {
        button2PressActive = true;
        button2LongHandled = false;
        button2PressedAt = millis();
      }

      if (stableButton2 == HIGH && button2PressActive) {
        unsigned long pressMs = millis() - button2PressedAt;

        if (!button2LongHandled && pressMs < LONG_PRESS_MS) {
          if (clockMode == MODE_NORMAL) {
            advanceZone();

            Serial.print("[ZONE] ");
            Serial.println(getZoneName(currentZone));

            startRollToCurrentTime();
            updateOled();
          }
        }

        button2PressActive = false;
      }
    }
  }

  if (button2PressActive && !button2LongHandled) {
    if ((millis() - button2PressedAt) >= LONG_PRESS_MS) {
      button2LongHandled = true;

      if (clockMode == MODE_NORMAL) {
        Serial.println("[GPS] Long press: start GPS sync sequence");
        startGpsSyncSequence();
        updateOled();
      }
    }
  }

  lastRawButton2 = raw;
}


// =====================================================
// GPS / RTC
// =====================================================

void processGpsStream() {
  while (gpsSerial.available() > 0) {
    char c = gpsSerial.read();
    gps.encode(c);
  }
}

bool getUtcFromGps(DateTime& gpsUtc) {
  if (!gps.date.isValid() || !gps.time.isValid()) {
    return false;
  }

  int year   = gps.date.year();
  int month  = gps.date.month();
  int day    = gps.date.day();
  int hour   = gps.time.hour();
  int minute = gps.time.minute();
  int second = gps.time.second();

  if (year < 2024 || year > 2099) {
    return false;
  }

  gpsUtc = DateTime(year, month, day, hour, minute, second);
  return true;
}

void printGpsStatus() {
  Serial.print("[GPS] ");

  if (gps.location.isValid()) {
    Serial.print("FIX ");
  } else {
    Serial.print("NO FIX ");
  }

  Serial.print("SAT=");
  if (gps.satellites.isValid()) {
    Serial.print(gps.satellites.value());
  } else {
    Serial.print("?");
  }

  Serial.print(" HDOP=");
  if (gps.hdop.isValid()) {
    Serial.print(gps.hdop.hdop(), 1);
  } else {
    Serial.print("?");
  }

  if (gps.date.isValid() && gps.time.isValid()) {
    Serial.print(" UTC=");
    Serial.print(gps.date.year());
    Serial.print("-");
    if (gps.date.month() < 10) Serial.print("0");
    Serial.print(gps.date.month());
    Serial.print("-");
    if (gps.date.day() < 10) Serial.print("0");
    Serial.print(gps.date.day());
    Serial.print(" ");
    if (gps.time.hour() < 10) Serial.print("0");
    Serial.print(gps.time.hour());
    Serial.print(":");
    if (gps.time.minute() < 10) Serial.print("0");
    Serial.print(gps.time.minute());
    Serial.print(":");
    if (gps.time.second() < 10) Serial.print("0");
    Serial.print(gps.time.second());
  }

  Serial.println();
}


// =====================================================
// Boot animation
// =====================================================

void runBootAnimation() {
  Serial.println("[BOOT] Start boot animation");

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 12, "NIXIE CLOCK");
  u8g2.drawStr(0, 28, "BOOT SEQUENCE");
  u8g2.drawStr(0, 44, "ANTI-POISON");
  u8g2.sendBuffer();

  int tempDigits[6];

  for (int cycle = 0; cycle < 2; cycle++) {
    for (int d = 0; d <= 9; d++) {
      for (int i = 0; i < 6; i++) {
        tempDigits[i] = d;
      }

      hvShowDigits(tempDigits);

      unsigned long startMs = millis();
      while (millis() - startMs < 70) {
        processGpsStream();
        delay(1);
      }
    }
  }

  hvAllOff();
  delay(120);

  Serial.println("[BOOT] Finished");
}


// =====================================================
// Clock display
// =====================================================

void updateClockDisplay() {
  DateTime utcNow = rtc.now();
  DateTime localTime = convertUtcToZone(utcNow, currentZone);

  splitTimeToDigits(localTime, nixieDigits);
  hvShowDigits(nixieDigits);
}

void splitTimeToDigits(const DateTime& dt, int digits[6]) {
  int hour   = dt.hour();
  int minute = dt.minute();
  int second = dt.second();

  digits[0] = hour / 10;
  digits[1] = hour % 10;
  digits[2] = minute / 10;
  digits[3] = minute % 10;
  digits[4] = second / 10;
  digits[5] = second % 10;
}


// =====================================================
// Hourly anti-poisoning
// =====================================================

uint32_t makeHourlyKey(const DateTime& localTime) {
  uint32_t key = 0;
  key += (uint32_t)localTime.year() * 1000000UL;
  key += (uint32_t)localTime.month() * 10000UL;
  key += (uint32_t)localTime.day() * 100UL;
  key += (uint32_t)localTime.hour();
  return key;
}

void checkHourlyAntiPoison() {
  DateTime utcNow = rtc.now();
  DateTime localTime = convertUtcToZone(utcNow, currentZone);

  if (localTime.minute() == 0 && localTime.second() == 0) {
    uint32_t key = makeHourlyKey(localTime);

    if (key != lastHourlyAntiPoisonKey) {
      lastHourlyAntiPoisonKey = key;
      startHourlyAntiPoison();
    }
  }
}

void startHourlyAntiPoison() {
  clockMode = MODE_HOURLY_ANTI_POISON;

  antiPoisonStartedMs = millis();
  lastAntiPoisonStepMs = 0;
  antiPoisonDigit = 0;

  Serial.println("[HOURLY ANTI-POISON] Start");

  showAntiPoisonPattern();
}


// =====================================================
// GPS sync sequence / anti-poisoning
// =====================================================

void startGpsSyncSequence() {
  clockMode = MODE_GPS_ANTI_POISON;

  antiPoisonStartedMs = millis();
  lastAntiPoisonStepMs = 0;
  antiPoisonDigit = 0;

  lastGpsSyncOk = false;
  gpsStatusDisplayUntilMs = 0;

  Serial.println("[GPS ANTI-POISON] Start 5 sec before GPS sync");

  showAntiPoisonPattern();
}

void updateAnimations() {
  if (clockMode == MODE_HOURLY_ANTI_POISON || clockMode == MODE_GPS_ANTI_POISON) {
    updateAntiPoison();
  }

  if (clockMode == MODE_REVEAL_TIME) {
    updateRevealTime();
  }

  if (clockMode == MODE_ROLL_TIME) {
    updateRollTime();
  }
}

void updateAntiPoison() {
  unsigned long nowMs = millis();

  if (nowMs - antiPoisonStartedMs >= ANTI_POISON_DURATION_MS) {
    Serial.println("[ANTI-POISON] Finished");

    if (clockMode == MODE_GPS_ANTI_POISON) {
      lastGpsSyncOk = syncRtcFromGpsIfAvailable();
      gpsStatusDisplayUntilMs = millis() + 4000;

      if (lastGpsSyncOk) {
        Serial.println("[GPS] Sync success. Start reveal animation.");
      } else {
        Serial.println("[GPS] Sync failed. Reveal current RTC time.");
      }

      startRevealTimeFromCurrentRtc();
      updateOled();
      return;
    }

    if (clockMode == MODE_HOURLY_ANTI_POISON) {
      clockMode = MODE_NORMAL;
      updateClockDisplay();
      updateOled();
      Serial.println("[HOURLY ANTI-POISON] Back to normal");
      return;
    }
  }

  if (nowMs - lastAntiPoisonStepMs >= ANTI_POISON_STEP_MS) {
    lastAntiPoisonStepMs = nowMs;

    showAntiPoisonPattern();

    antiPoisonDigit++;
    if (antiPoisonDigit > 9) {
      antiPoisonDigit = 0;
    }
  }
}

void showAntiPoisonPattern() {
  int tempDigits[6];

  for (int i = 0; i < 6; i++) {
    tempDigits[i] = antiPoisonDigit;
  }

  hvShowDigits(tempDigits);

  Serial.print("[ANTI-POISON] Digit ");
  Serial.println(antiPoisonDigit);
}

bool syncRtcFromGpsIfAvailable() {
  DateTime gpsUtc;

  if (getUtcFromGps(gpsUtc)) {
    rtc.adjust(gpsUtc);

    Serial.print("[RTC] Synced from GPS UTC: ");
    Serial.print(gpsUtc.year());
    Serial.print("-");
    Serial.print(gpsUtc.month());
    Serial.print("-");
    Serial.print(gpsUtc.day());
    Serial.print(" ");
    Serial.print(gpsUtc.hour());
    Serial.print(":");
    Serial.print(gpsUtc.minute());
    Serial.print(":");
    Serial.println(gpsUtc.second());

    return true;
  }

  return false;
}


// =====================================================
// Reveal animation
// =====================================================

void startRevealTimeFromCurrentRtc() {
  DateTime utcNow = rtc.now();
  DateTime localTime = convertUtcToZone(utcNow, currentZone);

  int targetDigits[6];
  splitTimeToDigits(localTime, targetDigits);

  startRevealTimeFromDigits(targetDigits);
}

void startRevealTimeFromDigits(const int digits[6]) {
  clockMode = MODE_REVEAL_TIME;

  lastRevealStepMs = 0;
  revealCount = 0;

  for (int i = 0; i < 6; i++) {
    revealDigits[i] = digits[i];
  }

  Serial.print("[REVEAL] Target digits: ");
  for (int i = 0; i < 6; i++) {
    Serial.print(revealDigits[i]);
  }
  Serial.println();

  showRevealDigits();
}

void updateRevealTime() {
  unsigned long nowMs = millis();

  if (nowMs - lastRevealStepMs >= REVEAL_STEP_MS) {
    lastRevealStepMs = nowMs;

    revealCount++;

    if (revealCount > 6) {
      revealCount = 6;
      showRevealDigits();

      clockMode = MODE_NORMAL;

      Serial.println("[REVEAL] Finished. Back to normal mode.");

      updateClockDisplay();
      updateOled();
      return;
    }

    showRevealDigits();
  }
}

void showRevealDigits() {
  int tempDigits[6] = {-1, -1, -1, -1, -1, -1};

  for (int i = 0; i < revealCount && i < 6; i++) {
    tempDigits[i] = revealDigits[i];
  }

  hvShowDigits(tempDigits);

  Serial.print("[REVEAL] Count ");
  Serial.println(revealCount);
}


// =====================================================
// Roll animation
// =====================================================

void startRollToCurrentTime() {
  DateTime utcNow = rtc.now();
  DateTime localTime = convertUtcToZone(utcNow, currentZone);

  int targetDigits[6];
  splitTimeToDigits(localTime, targetDigits);

  startRollToDigits(targetDigits);
}

void startRollToDigits(const int digits[6]) {
  clockMode = MODE_ROLL_TIME;

  lastRollStepMs = 0;
  rollStep = 0;

  for (int i = 0; i < 6; i++) {
    rollTargetDigits[i] = digits[i];
  }

  Serial.print("[ROLL] Target digits: ");
  for (int i = 0; i < 6; i++) {
    Serial.print(rollTargetDigits[i]);
  }
  Serial.println();

  showRollFrame();
}

void updateRollTime() {
  unsigned long nowMs = millis();

  if (nowMs - lastRollStepMs >= ROLL_STEP_MS) {
    lastRollStepMs = nowMs;

    rollStep++;

    if (rollStep >= ROLL_TOTAL_STEPS) {
      hvShowDigits(rollTargetDigits);
      clockMode = MODE_NORMAL;

      Serial.println("[ROLL] Finished. Back to normal mode.");

      updateClockDisplay();
      updateOled();
      return;
    }

    showRollFrame();
  }
}

void showRollFrame() {
  int tempDigits[6];

  for (int i = 0; i < 6; i++) {
    int offset = (ROLL_TOTAL_STEPS - rollStep + i) % 10;
    tempDigits[i] = (rollTargetDigits[i] + offset) % 10;
  }

  // 最後の数ステップは左から順に確定していく
  if (rollStep > ROLL_TOTAL_STEPS - 7) {
    int fixedCount = rollStep - (ROLL_TOTAL_STEPS - 7);

    for (int i = 0; i < fixedCount && i < 6; i++) {
      tempDigits[i] = rollTargetDigits[i];
    }
  }

  hvShowDigits(tempDigits);

  Serial.print("[ROLL] Step ");
  Serial.println(rollStep);
}


// =====================================================
// Time zone helpers
// =====================================================

const char* getZoneName(DisplayZone zone) {
  switch (zone) {
    case ZONE_NEW_YORK: return "NEW YORK";
    case ZONE_MOSCOW:   return "MOSCOW";
    case ZONE_BERLIN:   return "BERLIN";
    case ZONE_BEIJING:  return "BEIJING";
    case ZONE_TOKYO:    return "TOKYO";
    default:            return "UNKNOWN";
  }
}

void advanceZone() {
  currentZone = static_cast<DisplayZone>((currentZone + 1) % ZONE_COUNT);
}

bool isDstNewYork(const DateTime& utc) {
  int year = utc.year();

  DateTime march1(year, 3, 1, 0, 0, 0);
  int dowMarch1 = march1.dayOfTheWeek();
  int secondSundayMarch = 1 + ((7 - dowMarch1) % 7) + 7;

  DateTime nov1(year, 11, 1, 0, 0, 0);
  int dowNov1 = nov1.dayOfTheWeek();
  int firstSundayNov = 1 + ((7 - dowNov1) % 7);

  DateTime dstStartUtc(year, 3, secondSundayMarch, 7, 0, 0);
  DateTime dstEndUtc(year, 11, firstSundayNov, 6, 0, 0);

  return utc.unixtime() >= dstStartUtc.unixtime() &&
         utc.unixtime() <  dstEndUtc.unixtime();
}

bool isDstBerlin(const DateTime& utc) {
  int year = utc.year();

  int lastSundayMarch = 31;
  while (DateTime(year, 3, lastSundayMarch, 0, 0, 0).dayOfTheWeek() != 0) {
    lastSundayMarch--;
  }

  int lastSundayOct = 31;
  while (DateTime(year, 10, lastSundayOct, 0, 0, 0).dayOfTheWeek() != 0) {
    lastSundayOct--;
  }

  DateTime dstStartUtc(year, 3, lastSundayMarch, 1, 0, 0);
  DateTime dstEndUtc(year, 10, lastSundayOct, 1, 0, 0);

  return utc.unixtime() >= dstStartUtc.unixtime() &&
         utc.unixtime() <  dstEndUtc.unixtime();
}

int getUtcOffsetHours(const DateTime& utc, DisplayZone zone) {
  switch (zone) {
    case ZONE_NEW_YORK:
      return isDstNewYork(utc) ? -4 : -5;
    case ZONE_MOSCOW:
      return 3;
    case ZONE_BERLIN:
      return isDstBerlin(utc) ? 2 : 1;
    case ZONE_BEIJING:
      return 8;
    case ZONE_TOKYO:
      return 9;
    default:
      return 0;
  }
}

DateTime applyHourOffset(const DateTime& base, int offsetHours) {
  uint32_t t = base.unixtime();
  int32_t shifted = static_cast<int32_t>(t) + offsetHours * 3600;
  return DateTime(static_cast<uint32_t>(shifted));
}

DateTime convertUtcToZone(const DateTime& utc, DisplayZone zone) {
  int offset = getUtcOffsetHours(utc, zone);
  return applyHourOffset(utc, offset);
}


// =====================================================
// OLED
// =====================================================

void updateOled() {
  DateTime utcNow = rtc.now();
  DateTime localTime = convertUtcToZone(utcNow, currentZone);

  char lineDate[24];
  char lineUtc[24];
  char lineGps[32];
  char lineLed[32];

  snprintf(
    lineDate,
    sizeof(lineDate),
    "%04d/%02d/%02d",
    localTime.year(),
    localTime.month(),
    localTime.day()
  );

  snprintf(
    lineUtc,
    sizeof(lineUtc),
    "UTC %02d:%02d:%02d",
    utcNow.hour(),
    utcNow.minute(),
    utcNow.second()
  );

  int sat = gps.satellites.isValid() ? gps.satellites.value() : 0;
  double hdop = gps.hdop.isValid() ? gps.hdop.hdop() : 99.9;

  if (clockMode == MODE_GPS_ANTI_POISON) {
    snprintf(lineGps, sizeof(lineGps), "GPS ANTI-POISON");
  } else if (clockMode == MODE_HOURLY_ANTI_POISON) {
    snprintf(lineGps, sizeof(lineGps), "HOURLY ANTI-POISON");
  } else if (clockMode == MODE_REVEAL_TIME) {
    if (millis() < gpsStatusDisplayUntilMs) {
      if (lastGpsSyncOk) {
        snprintf(lineGps, sizeof(lineGps), "GPS SYNC OK");
      } else {
        snprintf(lineGps, sizeof(lineGps), "GPS SYNC FAIL");
      }
    } else {
      snprintf(lineGps, sizeof(lineGps), "REVEAL TIME");
    }
  } else if (clockMode == MODE_ROLL_TIME) {
    snprintf(lineGps, sizeof(lineGps), "ROLL %s", getZoneName(currentZone));
  } else if (millis() < gpsStatusDisplayUntilMs) {
    if (lastGpsSyncOk) {
      snprintf(lineGps, sizeof(lineGps), "GPS SYNC OK");
    } else {
      snprintf(lineGps, sizeof(lineGps), "GPS SYNC FAIL");
    }
  } else if (gps.date.isValid() && gps.time.isValid()) {
    snprintf(lineGps, sizeof(lineGps), "GPS TIME SAT:%d H:%.1f", sat, hdop);
  } else {
    snprintf(lineGps, sizeof(lineGps), "NO GPS SAT:%d H:%.1f", sat, hdop);
  }

  snprintf(
    lineLed,
    sizeof(lineLed),
    "LED M:%d B:%d",
    ledMode,
    LED_BRIGHTNESS_LEVELS[ledBrightnessIndex]
  );

  u8g2.clearBuffer();

  u8g2.setFont(u8g2_font_6x12_tf);
  u8g2.drawStr(0, 10, getZoneName(currentZone));

  // Large date display for selected timezone
  u8g2.setFont(u8g2_font_9x18B_tf);
  u8g2.drawStr(0, 34, lineDate);

  u8g2.setFont(u8g2_font_5x8_tf);
  u8g2.drawStr(0, 48, lineUtc);
  u8g2.drawStr(0, 56, lineGps);
  u8g2.drawStr(0, 64, lineLed);

  u8g2.sendBuffer();
}


// =====================================================
// I2C scan
// =====================================================

void scanI2C() {
  byte count = 0;

  Serial.println("[I2C] Scanning...");

  for (byte address = 1; address < 127; address++) {
    Wire.beginTransmission(address);
    byte error = Wire.endTransmission();

    if (error == 0) {
      Serial.print("[I2C] Found 0x");
      if (address < 16) {
        Serial.print("0");
      }
      Serial.println(address, HEX);
      count++;
    }
  }

  Serial.print("[I2C] Count = ");
  Serial.println(count);
}