#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define OLED_SDA 4
#define OLED_SCL 5
#define TOUCH_PIN 3
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDRESS 0x3C

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
const char* VERSION = "0.1.0";
const char* pages[] = {
  "EVENT FEED", "SEISMIC ACTIVITY", "RADIATION MONITOR",
  "COSMIC RAYS", "SOLAR ACTIVITY", "NEAR EARTH OBJECTS",
  "EARTH EVENTS", "DEEP UNIVERSE", "STATION STATUS"
};
const int PAGE_COUNT = 9;
int currentPage = 0;
bool lastTouch = LOW;
unsigned long lastTouchTime = 0;
unsigned long lastFrame = 0;

void centeredText(const char* text, int y, int size) {
  display.setTextSize(size);
  int x = (128 - strlen(text) * 6 * size) / 2;
  display.setCursor(max(0, x), y);
  display.print(text);
}

void bootScreen() {
  for (int frame = 0; frame < 36; frame++) {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    centeredText("ANOMALY", 2, 2);
    centeredText("STATION 0.1", 21, 1);
    int cx = 64, cy = 44;
    display.drawCircle(cx, cy, 12, WHITE);
    display.drawCircle(cx, cy, 7, WHITE);
    display.drawPixel(cx, cy, WHITE);
    float angle = frame * PI / 18.0;
    display.drawLine(cx, cy, cx + cos(angle) * 12, cy + sin(angle) * 12, WHITE);
    centeredText("INITIALIZING", 57, 1);
    display.display();
    delay(45);
  }
}

void drawHeader(const char* title) {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(title);
  display.drawFastHLine(0, 10, 128, WHITE);
}

void drawFooter() {
  display.setCursor(0, 57);
  display.print("DEMO MODE");
  display.setCursor(110, 57);
  display.print(currentPage + 1);
  display.print("/");
  display.print(PAGE_COUNT);
}

void drawRadar(int cx, int cy, int r) {
  display.drawCircle(cx, cy, r, WHITE);
  display.drawCircle(cx, cy, r * 2 / 3, WHITE);
  display.drawCircle(cx, cy, r / 3, WHITE);
  display.drawFastHLine(cx-r, cy, r*2, WHITE);
  display.drawFastVLine(cx, cy-r, r*2, WHITE);
  float a = millis() / 600.0;
  display.drawLine(cx, cy, cx + cos(a)*r, cy + sin(a)*r, WHITE);
}

void drawPage() {
  display.clearDisplay();
  display.setTextColor(WHITE);
  drawHeader(pages[currentPage]);
  switch (currentPage) {
    case 0:
      centeredText("MONITORING", 20, 1);
      centeredText("08 CHANNELS", 33, 1);
      centeredText("AWAITING DATA", 45, 1);
      break;
    case 1:
      display.setTextSize(2);
      display.setCursor(0, 18);
      display.print("M --");
      display.setTextSize(1);
      display.setCursor(0, 39);
      display.print("NO DATA");
      drawRadar(104, 34, 20);
      break;
    case 2:
      centeredText("--.---", 19, 2);
      centeredText("uSv/h", 38, 1);
      centeredText("NO DATA", 47, 1);
      break;
    case 3:
      display.setTextSize(2);
      display.setCursor(0, 20);
      display.print("--%");
      display.setTextSize(1);
      display.setCursor(0, 42);
      display.print("NEUTRON FLUX");
      display.drawFastVLine(85, 17, 35, WHITE);
      display.drawFastHLine(85, 52, 42, WHITE);
      break;
    case 4:
      display.drawCircle(23, 33, 13, WHITE);
      for (int i = 0; i < 12; i++) {
        float a = i * PI / 6;
        display.drawLine(23 + cos(a)*16, 33 + sin(a)*16,
                         23 + cos(a)*19, 33 + sin(a)*19, WHITE);
      }
      display.setCursor(48, 18);
      display.print("FLARE: --");
      display.setCursor(48, 30);
      display.print("WIND: --");
      display.setCursor(48, 42);
      display.print("KP: --");
      break;
    case 5:
      display.drawCircle(25, 35, 13, WHITE);
      display.drawCircle(25, 35, 20, WHITE);
      display.setCursor(51, 18);
      display.print("NEO: --");
      display.setCursor(51, 30);
      display.print("DIST: --");
      display.setCursor(51, 42);
      display.print("ETA: --");
      break;
    case 6:
      display.setCursor(0, 16);
      display.print("VOLCANO .... --");
      display.setCursor(0, 26);
      display.print("WILDFIRE ... --");
      display.setCursor(0, 36);
      display.print("STORM ...... --");
      display.setCursor(0, 46);
      display.print("FLOOD ...... --");
      break;
    case 7:
      centeredText("DEEP UNIVERSE", 18, 1);
      centeredText("AWAITING SIGNAL", 33, 1);
      centeredText("NO LIVE FEED", 45, 1);
      break;
    case 8:
      display.setCursor(0, 16);
      display.print("OLED ....... OK");
      display.setCursor(0, 26);
      display.print("TOUCH ...... OK");
      display.setCursor(0, 36);
      display.print("WIFI ....... OFF");
      display.setCursor(0, 46);
      display.print("VERSION ... ");
      display.print(VERSION);
      break;
  }
  drawFooter();
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(TOUCH_PIN, INPUT);
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    Serial.println("OLED initialization failed");
    while (true) { delay(1000); }
  }
  bootScreen();
  lastTouch = digitalRead(TOUCH_PIN);
  Serial.println("ANOMALY STATION 0.1.0");
  Serial.println("Hardware test mode");
  drawPage();
}

void loop() {
  bool touch = digitalRead(TOUCH_PIN);
  if (touch == HIGH && lastTouch == LOW && millis() - lastTouchTime > 250) {
    currentPage = (currentPage + 1) % PAGE_COUNT;
    lastTouchTime = millis();
    Serial.print("Page: ");
    Serial.println(pages[currentPage]);
    drawPage();
  }
  lastTouch = touch;
  if (millis() - lastFrame >= 50) {
    lastFrame = millis();
    drawPage();
  }
  delay(5);
}
