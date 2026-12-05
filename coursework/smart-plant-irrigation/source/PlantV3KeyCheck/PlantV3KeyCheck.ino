// Complete V3: preserve V2 controls, live air/hand index, Chinese warnings.
// Sensor guards remain enabled. Fresh DHT reads do not fix electrical interference.
#include <Wire.h>
#include <DHT.h>
#include <BH1750.h>
#include <U8x8lib.h>
#include "StatusGlyphs.h"

DHT dht(7, DHT11);
BH1750 lightMeter;

U8X8_SSD1306_128X64_NONAME_HW_I2C oled(U8X8_PIN_NONE);

const byte RELAY_PIN = 9;
const byte RELAY_ON = LOW;
const byte RELAY_OFF = HIGH;

const unsigned long MAX_RUN_MS = 10000UL;
const unsigned long MANUAL_PAUSE_MS = 30000UL;

const byte KEY_PINS[2] = {2, 3};
bool keyRaw[2] = {HIGH, HIGH};
bool keyStable[2] = {HIGH, HIGH};
unsigned long keyChangedAt[2] = {0, 0};

bool k1Held = false;
bool k1Handled = false;
unsigned long k1PressedAt = 0;

bool pumpOn = false;
bool timeoutLocked = false;
// Latched reason: 1 DHT, 2 light, 3 soil ADC, 4 injected test fault.
byte sensorFault = 0;
bool injectedFault = false;
unsigned long lastDhtGood = 0;
unsigned long lastLightGood = 0;
byte soilBadCount = 0;
bool soilSeen = false;
// Air/hand response index from live ADC; NOT soil water content.
bool autoTest = false;
int testMoisture = -1;
const float AIR_ADC = 610.1f;
const float HAND_ADC = 253.4f;
unsigned long pumpStartedAt = 0;

bool manualPause = false;
unsigned long manualAt = 0;

int soilRaw = 0;
float temperature = NAN;
float humidity = NAN;
// 0: waiting for first read; 1: valid; 2: latest read failed.
byte dhtState = 0;
byte dhtFailCount = 0;
unsigned long dhtFailTotal = 0;
// Stop reason: 0 boot/none, 1 manual, 2 timeout, 3 sensor, 4 q, 5 auto.
byte stopReason = 0;
float lux = -1;
bool lightReady = false;

// 12点滑动窗口：去掉一个最大值和一个最小值，再求平均。
class TrimmedAverage {
public:
  float values[12];
  byte count = 0;
  byte next = 0;

  float add(float value) {
    values[next] = value;
    next = (next + 1) % 12;

    if (count < 12) {
      count++;
    }

    float sum = 0;
    float lowest = values[0];
    float highest = values[0];

    for (byte i = 0; i < count; i++) {
      float item = values[i];
      sum += item;

      if (item < lowest) {
        lowest = item;
      }
      if (item > highest) {
        highest = item;
      }
    }

    // 启动时样本不足，先使用已有样本平均值。
    if (count < 3) {
      return sum / count;
    }

    return (sum - lowest - highest) / (count - 2);
  }
};

TrimmedAverage soilFilter;
TrimmedAverage lightFilter;

int soilInstant = 0;
float luxInstant = -1;


byte page = 0;
bool screenDirty = true;

unsigned long lastSoil = 0;
unsigned long lastDht = 0;
unsigned long lastLight = 0;
unsigned long lastScreen = 0;
unsigned long lastSerial = 0;

// 每行缓存，用于只更新发生变化的行，避免反复清屏。
char screenCache[8][17] = {{0}};

bool sensorsReady(unsigned long now) {
  return !injectedFault && soilSeen && soilBadCount == 0 &&
         dhtState == 1 && lastDhtGood != 0 &&
         now - lastDhtGood <= 6500UL && lightReady &&
         lastLightGood != 0 && now - lastLightGood <= 3000UL;
}

void setPump(bool turnOn) {
  if (turnOn && (timeoutLocked || sensorFault || !sensorsReady(millis()))) {
    return;
  }

  if (turnOn && !pumpOn) {
    pumpStartedAt = millis();
    stopReason = 0;
  }

  pumpOn = turnOn;
  digitalWrite(RELAY_PIN, pumpOn ? RELAY_ON : RELAY_OFF);
  screenDirty = true;
}

void checkSafety(unsigned long now) {
  byte fault = 0;
  if (injectedFault) fault = 4;
  else if (now - lastDhtGood > 6500UL) fault = 1;
  else if (!lightReady || now - lastLightGood > 3000UL) fault = 2;
  else if (soilBadCount >= 5) fault = 3;

  if (fault && sensorFault == 0) {
    sensorFault = fault;
    autoTest = false;
    setPump(false);
    stopReason = 3;
    Serial.print(F("SENSOR FAULT: pump OFF, latched reason="));
    Serial.println(sensorFault);
  }

  if (pumpOn && now - pumpStartedAt >= MAX_RUN_MS) {
    setPump(false);
    stopReason = 2;
    timeoutLocked = true;
    autoTest = false;
    Serial.println(F("TIMEOUT: pump OFF, LOCKED"));
  }

  if (manualPause && now - manualAt >= MANUAL_PAUSE_MS) {
    manualPause = false;
    screenDirty = true;
    Serial.println(F("MANUAL PAUSE ENDED"));
  }
}

void scanKeys(unsigned long now) {
  for (byte i = 0; i < 2; i++) {
    bool reading = digitalRead(KEY_PINS[i]);

    if (reading != keyRaw[i]) {
      keyRaw[i] = reading;
      keyChangedAt[i] = now;
    }

    if (now - keyChangedAt[i] >= 35UL &&
        keyStable[i] != keyRaw[i]) {
      keyStable[i] = keyRaw[i];
      Serial.print(F("KEY ")); Serial.print(i + 1);
      Serial.println(keyStable[i] == LOW ? F(" PRESSED") : F(" RELEASED"));

      if (i == 0) {
        if (keyStable[i] == LOW) {
          k1Held = true;
          k1Handled = false;
          k1PressedAt = now;
        } else {
          if (k1Held && !k1Handled) {
            page = 1 - page;
            Serial.print(F("PAGE CHANGED TO ")); Serial.println(page + 1);
            screenDirty = true;
          }
          k1Held = false;
        }
      } else if (keyStable[i] == LOW && (timeoutLocked || sensorFault)) {
        setPump(false);
        if (sensorFault && !sensorsReady(now)) {
          Serial.println(F("CLEAR BLOCKED: sensors not ready"));
          continue;
        }
        sensorFault = 0;
        timeoutLocked = false;
        autoTest = false;

        if (k1Held) {
          k1Handled = true;
        }

        Serial.println(F("LOCK CLEARED: pump remains OFF"));
        screenDirty = true;
      }
    }
  }

  if (k1Held && keyStable[0] == LOW && !k1Handled &&
      now - k1PressedAt >= 1000UL) {
    k1Handled = true;

    // Stopping is always allowed, even if a sensor temporarily fails.
    if (pumpOn) {
      setPump(false);
      stopReason = 1;
      manualPause = true;
      manualAt = millis();
      Serial.println(F("MANUAL: pump OFF; AUTO PAUSED 30s"));
    } else if (timeoutLocked || sensorFault || !sensorsReady(now)) {
      Serial.println(F("START BLOCKED: sensor not ready or lock; check K2"));
    } else {
      setPump(true);
      manualPause = true;
      manualAt = millis();
      Serial.println(F("MANUAL: pump ON; AUTO PAUSED 30s"));
    }

    screenDirty = true;
  }
}

// a: explicitly arm live air/hand demo; q: stop/disarm; x/r: fault test.
// Old d/m/w/l/h test-moisture commands are deliberately disabled.
void readTestCommands(unsigned long now) {
  for (byte n = 0; n < 8 && Serial.available() > 0; n++) {
    char command = Serial.read();
    if (command == 'q') {
      autoTest = false;
      manualPause = false;
      setPump(false);
      stopReason = 4;
      Serial.println(F("DEMO DISARMED: pump OFF"));
    } else if (command == 'x') {
      injectedFault = true;
    } else if (command == 'r') {
      injectedFault = false;
      Serial.println(F("INJECTION REMOVED: K2 clears when healthy"));
    } else if (command == 'a') {
      if (!timeoutLocked && !sensorFault && sensorsReady(now) && testMoisture >= 0) {
        autoTest = true;
        Serial.println(F("LIVE AIR/HAND DEMO ARMED - not soil moisture"));
      } else {
        Serial.println(F("ARM BLOCKED: check sensors and locks"));
      }
      screenDirty = true;
    } else if (command == 'd' || command == 'm' || command == 'w' ||
               command == 'l' || command == 'h') {
      Serial.println(F("IGNORED: this version uses live probe ADC"));
    }
  }
}

void runAutoTest(unsigned long now) {
  if (!autoTest) return;
  if (timeoutLocked || sensorFault || manualPause || !sensorsReady(now)) return;

  // Strict comparisons: equality and the band preserve the previous state.
  if (!pumpOn && testMoisture < 30) {
    setPump(true);
    Serial.println(F("AIR/HAND DEMO: pump ON (<30)"));
  } else if (pumpOn && testMoisture > 40) {
    setPump(false);
    stopReason = 5;
    Serial.println(F("AIR/HAND DEMO: pump OFF (>40)"));
  }
}

// 固定写满16个字符，不先清空，防止闪烁和旧字残留。
void writeLine(byte row, const char *text) {
  char line[17];
  byte i = 0;

  while (i < 16 && text[i] != '\0') {
    line[i] = text[i];
    i++;
  }

  while (i < 16) {
    line[i++] = ' ';
  }
  line[16] = '\0';

  if (strcmp(screenCache[row], line) != 0) {
    strcpy(screenCache[row], line);
    oled.setCursor(0, row);
    oled.print(line);
  }
}

// Draw only on status changes; copy flash tiles into a small RAM buffer.
void drawChineseStatus(byte status) {
  static byte previous = 255;
  if (status == previous) return;
  previous = status;

  // Clear only the status area when switching text/bitmap modes.
  memset(screenCache[6], 0, sizeof(screenCache[6]));
  memset(screenCache[7], 0, sizeof(screenCache[7]));
  writeLine(6, "");
  writeLine(7, "");
  if (status == 0) return;

  const uint8_t *glyph = status == 2 ? STATUS_TIMEOUT : STATUS_LOW_LIGHT;
  uint8_t tiles[64];
  for (byte row = 0; row < 2; row++) {
    memcpy_P(tiles, glyph + row * 64, sizeof(tiles));
    oled.drawTile(0, 6 + row, 8, tiles);
  }
  // Fill right half with an action hint using the 8x8 ASCII font.
  oled.setCursor(9, 6);
  oled.print(status == 2 ? "LOCKED" : "<50 lx");
  oled.setCursor(9, 7);
  oled.print(status == 2 ? "K2:CLR" : "NOTICE");
}

void drawScreen(unsigned long now) {
  char text[24];
  char number[16];

  writeLine(0, page == 0 ? "PAGE 1 SOIL/LUX" : "PAGE 2 AIR/PUMP");
  if (pumpOn) {
    snprintf(text, sizeof(text), "RUN: %lus / 10s", (now - pumpStartedAt) / 1000UL);
    writeLine(1, text);
  } else if (testMoisture >= 0) {
    snprintf(text, sizeof(text), "DEMO INDEX: %d%%", testMoisture);
    writeLine(1, text);
  } else {
    writeLine(1, "DEMO INDEX: WAIT");
  }

  if (page == 0) {
    snprintf(text, sizeof(text), "Soil ADC: %d", soilRaw);
    writeLine(2, text);
    writeLine(3, "AIR/HAND ONLY");

    if (lux >= 0) {
      dtostrf(lux, 1, 0, number);
      snprintf(text, sizeof(text), "Lux: %s lx", number);
      writeLine(4, text);
    } else {
      writeLine(4, "Lux: ERROR");
    }

    writeLine(5, autoTest ? "AUTO: PROBE DEMO" : "AUTO: DISABLED");
  } else {
    if (isnan(temperature)) {
      writeLine(2, dhtState == 0 ? "Temp: WAIT" : "Temp: ERROR");
    } else {
      dtostrf(temperature, 1, 1, number);
      snprintf(text, sizeof(text), "Temp: %s C", number);
      writeLine(2, text);
    }

    if (isnan(humidity)) {
      writeLine(3, dhtState == 0 ? "RH: WAIT" : "RH: ERROR");
    } else {
      dtostrf(humidity, 1, 1, number);
      snprintf(text, sizeof(text), "RH: %s %%", number);
      writeLine(3, text);
    }

    writeLine(4, pumpOn ? "Pump cmd: ON" : "Pump cmd: OFF");

  }

  if (manualPause) {
    unsigned long elapsed = now - manualAt;
    unsigned long remaining = elapsed >= MANUAL_PAUSE_MS ? 0 :
        (MANUAL_PAUSE_MS - elapsed + 999UL) / 1000UL;
    snprintf(text, sizeof(text), "AUTO PAUSE: %lus", remaining);
    writeLine(5, text);
  } else {
    writeLine(5, autoTest ? "AUTO: PROBE DEMO" : "AUTO: DISABLED");
  }

  // Chinese uses the bottom two 8-pixel tile rows.
  // Timeout has priority over light warnings.
  if (sensorFault) {
    drawChineseStatus(0);
    const char *reason = sensorFault == 1 ? "FAULT: DHT11" :
                         sensorFault == 2 ? "FAULT: BH1750" :
                         sensorFault == 3 ? "FAULT: SOIL ADC" : "FAULT: TEST";
    writeLine(6, reason);
    writeLine(7, "FIX THEN K2 CLR");
  } else if (timeoutLocked) {
    drawChineseStatus(2);
  } else if (lux >= 0 && lux < 50) {
    drawChineseStatus(1);
  } else {
    drawChineseStatus(0);
    writeLine(6, lux < 0 ? "LIGHT ERROR" : "LIGHT OK");
    writeLine(7, "K1:TAP/HOLD 1s");
  }
}

void setup() {
  // 低电平继电器：上电后先发出关闭指令。
  digitalWrite(RELAY_PIN, RELAY_OFF);
  pinMode(RELAY_PIN, OUTPUT);

  pinMode(2, INPUT_PULLUP);
  pinMode(3, INPUT_PULLUP);

  Serial.begin(9600);
  Wire.begin();

#if defined(WIRE_HAS_TIMEOUT)
  Wire.setWireTimeout(25000, true);
#endif

  dht.begin();

  oled.setI2CAddress(0x3C << 1);
  oled.begin();
  oled.setFont(u8x8_font_chroma48medium8_r);
  oled.clearDisplay();

  lightReady =
      lightMeter.begin(BH1750::CONTINUOUS_HIGH_RES_MODE, 0x23);

  soilRaw = analogRead(A0);

  Serial.println(F("Plant V3 KEY CHECK - all V3 functions retained"));
  Serial.println(F("Start disarmed. a=arm live probe demo; q=stop"));
  Serial.println(F("Disconnect pump power for relay-only testing."));
  Serial.println(F("x=inject fault, r=remove injection, K2=clear when healthy"));
}

void loop() {
  unsigned long now = millis();

  checkSafety(now);
  scanKeys(now);
  readTestCommands(now);
  checkSafety(millis());
  runAutoTest(millis());

  if (now - lastSoil >= 50UL) {
    lastSoil = now;
    soilInstant = analogRead(A0);
    soilSeen = true;
    // Electrical rail check only; a disconnected analog pin may float.
    if (soilInstant <= 3 || soilInstant >= 1020) {
      if (soilBadCount < 5) soilBadCount++;
    } else {
      soilBadCount = 0;
    }
    float filteredAdc = soilFilter.add(soilInstant);
    soilRaw = (int)(filteredAdc + 0.5f);
    // Index maps this session's air mean to 0 and hand mean to 100.
    // It is an operational response scale, not measured soil moisture.
    float index = (AIR_ADC - filteredAdc) * 100.0f / (AIR_ADC - HAND_ADC);
    if (index < 0) index = 0;
    if (index > 100) index = 100;
    testMoisture = (int)(index + 0.5f);
  }

  if (now - lastDht >= 2000UL) {
    lastDht = now;
    // Read a fresh frame once per 2-second task. Temperature uses the same frame.
    // This avoids reusing a failed cached read near the library's interval boundary.
    humidity = dht.readHumidity(true);
    temperature = dht.readTemperature();
    dhtState = (isnan(humidity) || isnan(temperature) ||
                temperature < 0 || temperature > 50 ||
                humidity < 0 || humidity > 100) ? 2 : 1;
    if (dhtState == 1) {
      lastDhtGood = millis();
      dhtFailCount = 0;
    } else {
      if (dhtFailCount < 255) dhtFailCount++;
      dhtFailTotal++;
    }
  }

  if (now - lastLight >= 150UL) {
  lastLight = now;

  if (lightReady && lightMeter.measurementReady()) {
    luxInstant = lightMeter.readLightLevel();

    if (!isnan(luxInstant) && !isinf(luxInstant) &&
        luxInstant >= 0) {
      lastLightGood = millis();
      lux = lightFilter.add(luxInstant);
    } else {
      lux = -1;
    }
  }
}

  // 采集后再次检查保护，避免沿用采集前的时间。
  now = millis();
  checkSafety(now);

  if (screenDirty || now - lastScreen >= 200UL) {
    lastScreen = now;
    screenDirty = false;
    drawScreen(now);
  }

  // 显示操作结束后再检查一次。
  now = millis();
  checkSafety(now);

  if (now - lastSerial >= 1000UL) {
    lastSerial = now;

    Serial.print(F("Soil raw: "));
    Serial.print(soilInstant);
    Serial.print(F(" | Soil avg: "));
    Serial.print(soilRaw);
    Serial.print(F(" | DHT: "));
    if (dhtState == 0) Serial.print(F("WAIT"));
    else if (dhtState == 1) Serial.print(F("OK"));
    else Serial.print(F("ERROR"));
    Serial.print(F(" | Temp: "));
    Serial.print(temperature, 1);
    Serial.print(F(" C | RH: "));
    Serial.print(humidity, 1);
    Serial.print(F(" % | Lux raw: "));
    Serial.print(luxInstant, 1);
    Serial.print(F(" | Lux avg: "));
    Serial.print(lux, 1);
    Serial.print(F(" | PumpCmd: "));
    Serial.print(pumpOn ? F("ON") : F("OFF"));
    Serial.print(F(" | K1_D2: ")); Serial.print(digitalRead(2));
    Serial.print(F(" | K2_D3: ")); Serial.print(digitalRead(3));
    Serial.print(F(" | Page: ")); Serial.print(page + 1);
    Serial.print(F(" | Run_s: "));
    Serial.print(pumpOn ? (millis() - pumpStartedAt) / 1000UL : 0);
    Serial.print(F(" | DHTfail: "));
    Serial.print(dhtFailCount);
    Serial.print(F("/"));
    Serial.print(dhtFailTotal);
    Serial.print(F(" | StopCode: "));
    Serial.print(stopReason);
    Serial.print(F(" | DemoIndex: "));
    Serial.print(testMoisture);
    Serial.print(F(" | AutoDemo: "));
    Serial.print(autoTest ? F("ON") : F("OFF"));
    Serial.print(F(" | Fault: "));
    Serial.print(sensorFault);
    Serial.print(F(" | Ready: "));
    Serial.print(sensorsReady(now) ? F("YES") : F("NO"));
    Serial.print(F(" | Pause_s: "));
    unsigned long elapsedPause = now - manualAt;
    Serial.print(manualPause && elapsedPause < MANUAL_PAUSE_MS ?
        (MANUAL_PAUSE_MS - elapsedPause + 999UL) / 1000UL : 0);
    Serial.print(F(" | Lock: "));
    Serial.println(timeoutLocked ? F("YES") : F("NO"));
  }
}
