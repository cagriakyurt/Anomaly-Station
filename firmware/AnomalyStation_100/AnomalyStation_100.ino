
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <math.h>

// ==========================================
// ANOMALY STATION v0.1.5.2
// ==========================================

#define VERSION "1.0.0"

#define OLED_SDA 4
#define OLED_SCL 5
#define TOUCH_PIN 3
#define OLED_ADDRESS 0x3C

#define WHITE SSD1306_WHITE
#define BLACK SSD1306_BLACK

const double HOME_LAT = 40.1553;
const double HOME_LON = 26.4142;

const double AU_KM = 149597870.7;
const double LD_KM = 384400.0;

const unsigned long USGS_INTERVAL = 60000UL;
const unsigned long NOAA_INTERVAL = 120000UL;
const unsigned long NASA_INTERVAL = 600000UL;
const unsigned long NEO_INTERVAL = 1800000UL;
const unsigned long EONET_INTERVAL = 900000UL;
const unsigned long EONET_RETRY = 60000UL;

Adafruit_SSD1306 display(128, 64, &Wire, -1);
WiFiManager wm;

// ==========================================
// API ENDPOINTS
// ==========================================

const char* USGS_API =
  "https://earthquake.usgs.gov/fdsnws/event/1/query";

const char* NOAA_WIND_API =
  "https://services.swpc.noaa.gov/products/summary/solar-wind-speed.json";

const char* NOAA_KP_API =
  "https://services.swpc.noaa.gov/products/noaa-planetary-k-index.json";

const char* NASA_FLR_API =
  "https://ccmc.gsfc.nasa.gov/DONKI-API/get/FLR";

const char* JPL_NEO_API =
  "https://ssd-api.jpl.nasa.gov/cad.api"
  "?date-min=now"
  "&date-max=%2B7"
  "&dist-max=10LD"
  "&diameter=true"
  "&kind=a"
  "&sort=date";

const char* EONET_API =
  "https://eonet.gsfc.nasa.gov/api/v3/events"
  "?status=open&days=30&limit=20"
  "&category=volcanoes,wildfires,severeStorms,"
  "floods,dustHaze,landslides,seaLakeIce";

// ==========================================
// SCREEN MANAGER
// ==========================================

const char* pages[] = {
  "LATEST TRANSMISSION",
  "ANOMALY // LOG",
  "SEISMIC ACTIVITY",
  "RADIATION MONITOR",
  "COSMIC RAYS",
  "SOLAR ACTIVITY",
  "NEAR EARTH OBJECTS",
  "EARTH EVENTS",
  "DEEP UNIVERSE",
  "STATION STATUS"
};

const int PAGE_COUNT = 10;
int currentPage = 0;

bool lastTouch = false;

unsigned long lastTouchTime = 0;
unsigned long lastFrame = 0;
unsigned long pageEntered = 0;

unsigned long lastUSGS = 0;
unsigned long lastNOAA = 0;
unsigned long lastNASA = 0;
unsigned long lastNEO = 0;
unsigned long lastEONET = 0;
unsigned long lastRAD = 0;
const unsigned long RAD_INTERVAL = 900000UL;
int radHTTP = 0;
bool radOK = false;
float radValue = NAN;
float radDistance = NAN;
time_t radStamp = 0;


int regionalHTTP = 0;
int globalHTTP = 0;
int windHTTP = 0;
int kpHTTP = 0;
int nasaHTTP = 0;
int neoHTTP = 0;
int eonetHTTP = 0;

// ==========================================
// EARTHQUAKE DATA
// ==========================================

struct Quake {
  String id;
  String place;
  float mag = 0;
  float depth = 0;
  double lat = 0;
  double lon = 0;
  float distance = 0;
  int64_t timestamp = 0;
  bool valid = false;
};

Quake regional;
Quake globalQuake;

bool regionalOK = false;
bool globalOK = false;

// ==========================================
// SOLAR DATA
// ==========================================

float windSpeed = NAN;
float kp = NAN;

String flareClass = "--";

bool windOK = false;
bool kpOK = false;
bool nasaOK = false;

// ==========================================
// ASTEROID DATA
// ==========================================

struct Asteroid {
  String name;
  String id;
  double distanceLD = 0;
  float speed = 0;
  float diameterM = NAN;
  time_t approachTime = 0;
  bool valid = false;
};

const int MAX_NEO = 48;

Asteroid asteroids[MAX_NEO];
Asteroid nextAsteroid;

int asteroidCount = 0;

bool neoOK = false;
bool neoInitialized = false;

// ==========================================
// EONET DATA
// ==========================================

const int EARTH_CATEGORY_COUNT = 7;

const char* earthCategoryIDs[] = {
  "volcanoes",
  "wildfires",
  "severeStorms",
  "floods",
  "dustHaze",
  "landslides",
  "seaLakeIce"
};

const char* earthCategoryNames[] = {
  "VOLCANO",
  "WILDFIRE",
  "STORM",
  "FLOOD",
  "DUST",
  "LANDSLIDE",
  "ICE"
};

int earthCounts[EARTH_CATEGORY_COUNT] = {};
int earthTotal = 0;

struct EarthEvent {
  String id;
  String title;
  int category = -1;
  time_t observed = 0;
  time_t firstObserved = 0;
  bool valid = false;
};

EarthEvent latestEarth;

bool eonetOK = false;
bool eonetInitialized = false;

unsigned long earthLastSuccess = 0;

// ==========================================
// EVENT ENGINE
// ==========================================

struct Event {
  String id;
  String type;
  String value;
  String detail;
  String source;
  time_t timestamp = 0;
};

const int MAX_EVENTS = 30;

Event events[MAX_EVENTS];
Event activeAlert;

int eventCount = 0;

bool alertActive = false;
bool regionalInitialized = false;
bool globalInitialized = false;
bool nasaInitialized = false;

unsigned long alertStarted = 0;

// ==========================================
// TIME UTILITIES
// ==========================================

bool clockReady() {
  return time(nullptr) > 1700000000;
}

String localClock() {
  if (!clockReady()) return "--:--";

  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);

  char buffer[8];

  strftime(buffer, sizeof(buffer), "%H:%M", &t);

  return String(buffer);
}

String formatEventTime(time_t value) {
  if (value <= 0) return "--:--";

  struct tm t;
  gmtime_r(&value, &t);

  char buffer[8];

  strftime(buffer, sizeof(buffer), "%H:%M", &t);

  return String(buffer);
}

String dateUTC(int daysAgo) {
  time_t now = time(nullptr) - daysAgo * 86400L;

  struct tm t;
  gmtime_r(&now, &t);

  char buffer[12];

  strftime(buffer, sizeof(buffer), "%Y-%m-%d", &t);

  return String(buffer);
}

time_t parseUTC(const String& value) {
  int y, m, d, hh, mm;
  int ss = 0;

  int fields = sscanf(
    value.c_str(),
    "%d-%d-%dT%d:%d:%d",
    &y, &m, &d, &hh, &mm, &ss
  );

  if (fields < 5) return 0;

  struct tm t = {};

  t.tm_year = y - 1900;
  t.tm_mon = m - 1;
  t.tm_mday = d;
  t.tm_hour = hh;
  t.tm_min = mm;
  t.tm_sec = ss;
  t.tm_isdst = 0;

  return mktime(&t) + 10800;
}

time_t julianToUnix(double jd) {
  return (time_t)llround(
    (jd - 2440587.5) * 86400.0 - 69.184
  );
}

String countdown(time_t target) {
  if (!clockReady() || target <= 0)
    return "--";

  int64_t diff = (int64_t)target - time(nullptr);

  if (diff <= 0) return "PASSED";

  long days = diff / 86400;
  long hours = (diff % 86400) / 3600;
  long minutes = (diff % 3600) / 60;
  long seconds = diff % 60;

  char buffer[24];

  if (days > 0) {
    snprintf(
      buffer, sizeof(buffer),
      "%ldD%02ldH%02ldM",
      days, hours, minutes
    );
  } else if (hours > 0) {
    snprintf(
      buffer, sizeof(buffer),
      "%02ldH%02ldM",
      hours, minutes
    );
  } else {
    snprintf(
      buffer, sizeof(buffer),
      "%02ldM%02ldS",
      minutes, seconds
    );
  }

  return String(buffer);
}

// ==========================================
// GENERAL UTILITIES
// ==========================================

String shorten(String text, int length) {
  text.toUpperCase();

  if ((int)text.length() > length)
    text = text.substring(0, length);

  return text;
}

String scrollingText(String text, int width) {
  text.toUpperCase();

  if ((int)text.length() <= width)
    return text;

  String repeated = text + "   " + text;

  int offset =
    (millis() / 350) % (text.length() + 3);

  return repeated.substring(
    offset, offset + width
  );
}

double rad(double degrees) {
  return degrees * PI / 180.0;
}

float distanceKm(double lat, double lon) {
  double dLat = rad(lat - HOME_LAT);
  double dLon = rad(lon - HOME_LON);

  double a =
    sin(dLat / 2) * sin(dLat / 2) +
    cos(rad(HOME_LAT)) *
    cos(rad(lat)) *
    sin(dLon / 2) * sin(dLon / 2);

  a = constrain(a, 0.0, 1.0);

  return 6371.0 * 2 *
    atan2(sqrt(a), sqrt(1.0 - a));
}

float bearingTo(double lat, double lon) {
  double dl = rad(lon - HOME_LON);

  double y = sin(dl) * cos(rad(lat));

  double x =
    cos(rad(HOME_LAT)) * sin(rad(lat)) -
    sin(rad(HOME_LAT)) * cos(rad(lat)) *
    cos(dl);

  return atan2(y, x);
}

String statusText(bool ok, int code) {
  if (ok) return "OK";
  if (code == 0) return "WAIT";
  if (code == 200) return "DATA ERR";
  if (code < 0) return "NET ERR";

  return "E" + String(code);
}

String compactStatus(bool ok, int code) {
  if (ok) return "OK";
  if (code == 0) return "WAIT";
  if (code == 200) return "DATA";
  if (code < 0) return "NET";

  return "E" + String(code);
}

// ==========================================
// HTTP JSON CLIENT
// ==========================================

// Bounded HTTP body sink. HTTPClient handles transfer framing.
class EonetBody : public Stream {
public:
  String body;
  bool overflow = false;
  static constexpr size_t LIMIT = 65536;
  using Print::write;
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* data, size_t size) override {
    if (size > LIMIT - body.length() ||
        !body.concat(reinterpret_cast<const char*>(data), size)) {
      overflow = true;
      setWriteError();
      return 0;
    }
    return size;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

bool getJSON(
  const char* source,
  const String& url,
  JsonDocument& doc,
  JsonDocument& filter,
  int& httpCode
) {
  httpCode = 0;

  if (WiFi.status() != WL_CONNECTED) {
    httpCode = -1;
    return false;
  }

  WiFiClientSecure client;

  // Prototype configuration.
  client.setInsecure();

  HTTPClient http;

  const bool isEonet = strcmp(source, "NASA EONET") == 0;
  const bool buffered = isEonet || strcmp(source, "SAFECAST") == 0 || strcmp(source, "GRACEDB") == 0;
  http.setConnectTimeout(buffered ? 10000 : 5000);
  http.setTimeout(buffered ? 30000 : 10000);
  http.useHTTP10(!buffered);
  if (buffered) {
    http.setReuse(false);
    const char* headers[] = {"Transfer-Encoding", "Content-Encoding"};
    http.collectHeaders(headers, 2);
  }

  http.setFollowRedirects(
    HTTPC_STRICT_FOLLOW_REDIRECTS
  );

  Serial.printf("[%s] REQUEST\n", source);

  if (!http.begin(client, url)) {
    httpCode = -1;
    return false;
  }

  if (buffered) {
    http.addHeader("Accept", "application/json");
    http.addHeader("Accept-Encoding", "identity");
  }

  unsigned long requestStarted = millis();
  httpCode = http.GET();
  if (buffered) {
    Serial.printf("[%s] HTTP elapsed: %lu ms\n", source, millis() - requestStarted);
    if (httpCode < 0)
      Serial.printf("[BUFFER] %s\n", HTTPClient::errorToString(httpCode).c_str());
  }

  Serial.printf(
    "[%s] HTTP %d\n",
    source, httpCode
  );

  if (httpCode != 200) {
    http.end();
    return false;
  }

  if (buffered) {
    EonetBody sink;
    int expected = http.getSize();
    Serial.printf("[BUFFER] Expected bytes: %d | Transfer: %s | Encoding: %s\n",
      expected, http.header("Transfer-Encoding").c_str(),
      http.header("Content-Encoding").c_str());
    if (expected > (int)EonetBody::LIMIT ||
        (expected > 0 && !sink.body.reserve(expected))) {
      Serial.println("[BUFFER] BODY TOO LARGE OR ALLOCATION FAILED");
      http.end();
      return false;
    }
    int received = http.writeToStream(&sink);
    http.end();
    client.stop();
    Serial.printf("[BUFFER] Received: %d | Buffered: %u | Elapsed: %lu ms\n",
      received, (unsigned)sink.body.length(), millis() - requestStarted);
    if (sink.overflow) {
      Serial.println("[BUFFER] BODY LIMIT OR ALLOCATION FAILED");
      return false;
    }
    if (received < 0) {
      Serial.printf("[BUFFER] BODY ERROR: %s\n",
        HTTPClient::errorToString(received).c_str());
      httpCode = received;
      return false;
    }
    if ((expected >= 0 && received != expected) ||
        received != (int)sink.body.length()) {
      Serial.println("[BUFFER] BODY LENGTH MISMATCH");
      return false;
    }
    DeserializationError error = deserializeJson(
      doc, sink.body, DeserializationOption::Filter(filter));
    if (error) {
      Serial.printf("[%s] JSON ERROR: %s\n", source, error.c_str());
      return false;
    }
    return true;
  }

  DeserializationError error = deserializeJson(
    doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();

  if (error) {
    Serial.printf(
      "[%s] JSON ERROR: %s\n",
      source, error.c_str()
    );

    return false;
  }

  return true;
}

// ==========================================
// EVENT LOG
// ==========================================

bool eventExists(const String& id) {
  for (int i = 0; i < eventCount; i++) {
    if (events[i].id == id)
      return true;
  }

  return false;
}

void addEvent(Event e, bool notify) {
  if (e.id.length() == 0 ||
      e.timestamp <= 0)
    return;

  if (eventExists(e.id))
    return;

  int position = 0;

  while (
    position < eventCount &&
    events[position].timestamp >= e.timestamp
  ) {
    position++;
  }

  if (position >= MAX_EVENTS)
    return;

  int end = min(eventCount, MAX_EVENTS - 1);

  for (int i = end; i > position; i--) {
    events[i] = events[i - 1];
  }

  events[position] = e;

  if (eventCount < MAX_EVENTS)
    eventCount++;

  Serial.printf(
    "EVENT: %s %s | %s\n",
    e.type.c_str(),
    e.value.c_str(),
    e.detail.c_str()
  );

  if (notify && clockReady()) {
    time_t age = time(nullptr) - e.timestamp;

    if (age >= 0 && age <= 3600) {
      activeAlert = e;
      alertActive = true;
      alertStarted = millis();
    }
  }
}

void registerQuake(const Quake& q, bool notify) {
  if (!q.valid) return;

  Event e;

  e.id = "USGS:" + q.id;
  e.type = "SEISMIC";
  e.value = "M" + String(q.mag, 1);
  e.detail = q.place;
  e.source = "USGS";
  e.timestamp = q.timestamp / 1000;

  addEvent(e, notify);
}

// ==========================================
// USGS EARTHQUAKES
// ==========================================

String quakeURL(bool local) {
  String url = String(USGS_API) +
    "?format=geojson"
    "&eventtype=earthquake"
    "&orderby=time"
    "&limit=1"
    "&starttime=" + dateUTC(7);

  if (local) {
    url += "&latitude=" + String(HOME_LAT, 4);
    url += "&longitude=" + String(HOME_LON, 4);
    url += "&maxradiuskm=300";
    url += "&minmagnitude=4";
  } else {
    url += "&minmagnitude=6";
  }

  return url;
}

bool fetchQuake(bool local, Quake& target) {
  JsonDocument filter;
  JsonDocument doc;

  int& httpCode =
    local ? regionalHTTP : globalHTTP;

  filter["features"][0]["id"] = true;

  filter["features"][0]
        ["properties"]["mag"] = true;

  filter["features"][0]
        ["properties"]["place"] = true;

  filter["features"][0]
        ["properties"]["time"] = true;

  filter["features"][0]
        ["geometry"]["coordinates"] = true;

  if (!getJSON(
    local ? "USGS LOCAL" : "USGS GLOBAL",
    quakeURL(local),
    doc, filter, httpCode
  )) {
    return false;
  }

  if (!doc["features"].is<JsonArray>())
    return false;

  JsonArray features =
    doc["features"].as<JsonArray>();

  if (features.size() == 0) {
    target = Quake();

    Serial.printf(
      "[USGS %s] NO MATCHING EVENTS\n",
      local ? "LOCAL" : "GLOBAL"
    );

    return true;
  }

  JsonObject item = features[0];
  JsonObject p = item["properties"];

  JsonArray c =
    item["geometry"]["coordinates"];

  if (
    c.size() < 3 ||
    p["mag"].isNull() ||
    p["time"].isNull()
  ) {
    return false;
  }

  Quake q;

  q.id = item["id"] | "";
  q.place = p["place"] | "UNKNOWN";

  q.mag = p["mag"].as<float>();
  q.timestamp = p["time"].as<int64_t>();

  q.lon = c[0].as<double>();
  q.lat = c[1].as<double>();
  q.depth = c[2].as<float>();

  q.distance = distanceKm(q.lat, q.lon);

  q.valid = q.id.length() > 0;

  if (!q.valid) return false;

  target = q;

  Serial.printf(
    "[USGS %s] M%.1f | %.0f KM | %s\n",
    local ? "LOCAL" : "GLOBAL",
    q.mag,
    q.distance,
    q.place.c_str()
  );

  return true;
}

void updateUSGS() {
  regionalOK = fetchQuake(true, regional);

  if (regionalOK) {
    registerQuake(regional, regionalInitialized);
    regionalInitialized = true;
  }

  globalOK = fetchQuake(false, globalQuake);

  if (globalOK) {
    registerQuake(globalQuake, globalInitialized);
    globalInitialized = true;
  }
}

// ==========================================
// NOAA SOLAR WIND
// ==========================================

bool fetchWind() {
  JsonDocument filter;
  JsonDocument doc;

  filter[0]["proton_speed"] = true;
  filter[0]["time_tag"] = true;

  if (!getJSON(
    "NOAA WIND",
    NOAA_WIND_API,
    doc, filter, windHTTP
  )) {
    return false;
  }

  JsonArray rows = doc.as<JsonArray>();

  for (int i = (int)rows.size() - 1; i >= 0; i--) {
    JsonVariant value = rows[i]["proton_speed"];

    if (value.isNull()) continue;

    float speed = value.as<float>();

    if (
      isfinite(speed) &&
      speed > 0 &&
      speed < 3000
    ) {
      windSpeed = speed;

      Serial.printf(
        "[NOAA WIND] %.1f KM/S\n",
        windSpeed
      );

      return true;
    }
  }

  return false;
}

// ==========================================
// NOAA KP INDEX
// ==========================================

bool fetchKP() {
  JsonDocument filter;
  JsonDocument doc;

  filter[0] = true;

  if (!getJSON(
    "NOAA KP",
    NOAA_KP_API,
    doc, filter, kpHTTP
  )) {
    return false;
  }

  JsonArray rows = doc.as<JsonArray>();

  for (int i = (int)rows.size() - 1; i >= 0; i--) {
    JsonVariant row = rows[i];
    JsonVariant value;

    if (row.is<JsonObject>()) {
      value = row["Kp"];

      if (value.isNull())
        value = row["kp_index"];
    } else {
      if (i == 0) continue;

      value = row[1];
    }

    if (value.isNull()) continue;

    float result = value.as<float>();

    if (
      isfinite(result) &&
      result >= 0 &&
      result <= 9
    ) {
      kp = result;

      Serial.printf("[NOAA KP] %.2f\n", kp);

      return true;
    }
  }

  return false;
}

String stormLevel() {
  if (!kpOK || isnan(kp)) return "--";

  if (kp >= 9) return "G5 EXTREME";
  if (kp >= 8) return "G4 SEVERE";
  if (kp >= 7) return "G3 STRONG";
  if (kp >= 6) return "G2 MODERATE";
  if (kp >= 5) return "G1 MINOR";
  if (kp >= 4) return "ACTIVE";

  return "QUIET";
}

void updateNOAA() {
  windOK = fetchWind();
  kpOK = fetchKP();

  Serial.printf(
    "[NOAA] WIND=%s KP=%s\n",
    statusText(windOK, windHTTP).c_str(),
    statusText(kpOK, kpHTTP).c_str()
  );
}

// ==========================================
// NASA DONKI
// ==========================================

bool fetchFlare() {
  JsonDocument filter;
  JsonDocument doc;

  filter[0]["flrID"] = true;
  filter[0]["classType"] = true;
  filter[0]["peakTime"] = true;

  String url = String(NASA_FLR_API) +
    "?startDate=" + dateUTC(3) +
    "&endDate=" + dateUTC(0);

  if (!getJSON(
    "NASA DONKI",
    url, doc, filter, nasaHTTP
  )) {
    return false;
  }

  if (!doc.is<JsonArray>())
    return false;

  String newestTime = "";
  String newestClass = "";

  int validCount = 0;

  for (JsonObject item : doc.as<JsonArray>()) {
    String peak = item["peakTime"] | "";
    String cls = item["classType"] | "";
    String id = item["flrID"] | "";

    if (
      peak.length() == 0 ||
      cls.length() == 0
    ) {
      continue;
    }

    validCount++;

    if (peak > newestTime) {
      newestTime = peak;
      newestClass = cls;
    }

    if (
      cls.startsWith("M") ||
      cls.startsWith("X")
    ) {
      Event e;

      e.id = "NASA:" +
        (id.length() ? id : peak + cls);

      e.type = "SOLAR FLARE";
      e.value = cls;
      e.detail = "SOLAR ACTIVITY";
      e.source = "NASA";
      e.timestamp = parseUTC(peak);

      if (e.timestamp > 0)
        addEvent(e, nasaInitialized);
    }
  }

  if (
    doc.as<JsonArray>().size() > 0 &&
    validCount == 0
  ) {
    return false;
  }

  flareClass =
    newestTime.length() ?
    newestClass : "NONE";

  nasaInitialized = true;

  Serial.printf(
    "[NASA DONKI] RECORDS: %d\n",
    validCount
  );

  return true;
}

void updateNASA() {
  nasaOK = fetchFlare();

  Serial.printf(
    "[NASA DONKI] FLARE: %s\n",
    nasaOK ? flareClass.c_str() : "UNAVAILABLE"
  );
}

// ==========================================
// NASA JPL ASTEROIDS
// ==========================================

int fieldIndex(JsonArray fields, const char* name) {
  for (int i = 0; i < fields.size(); i++) {
    if (fields[i].as<String>() == name)
      return i;
  }

  return -1;
}

void selectNextAsteroid() {
  nextAsteroid = Asteroid();

  time_t now = time(nullptr);

  for (int i = 0; i < asteroidCount; i++) {
    Asteroid& a = asteroids[i];

    if (!a.valid || a.approachTime <= now)
      continue;

    if (
      !nextAsteroid.valid ||
      a.approachTime < nextAsteroid.approachTime
    ) {
      nextAsteroid = a;
    }
  }
}

bool fetchAsteroids() {
  JsonDocument filter;
  JsonDocument doc;

  filter["signature"]["version"] = true;
  filter["count"] = true;
  filter["fields"] = true;
  filter["data"] = true;

  if (!getJSON(
    "NASA JPL",
    JPL_NEO_API,
    doc, filter, neoHTTP
  )) {
    return false;
  }

  if (doc["count"].isNull())
    return false;

  int count = doc["count"].as<int>();

  if (count == 0) {
    asteroidCount = 0;
    nextAsteroid = Asteroid();

    Serial.println(
      "[NASA JPL] NO MATCHING APPROACHES"
    );

    return true;
  }

  if (
    !doc["fields"].is<JsonArray>() ||
    !doc["data"].is<JsonArray>()
  ) {
    return false;
  }

  JsonArray fields = doc["fields"].as<JsonArray>();
  JsonArray rows = doc["data"].as<JsonArray>();

  int nameCol = fieldIndex(fields, "des");
  int jdCol = fieldIndex(fields, "jd");
  int distCol = fieldIndex(fields, "dist");
  int speedCol = fieldIndex(fields, "v_rel");
  int diamCol = fieldIndex(fields, "diameter");

  if (
    nameCol < 0 ||
    jdCol < 0 ||
    distCol < 0 ||
    speedCol < 0
  ) {
    return false;
  }

  int validCount = 0;

  for (JsonArray row : rows) {
    if (
      row[nameCol].isNull() ||
      row[jdCol].isNull() ||
      row[distCol].isNull() ||
      row[speedCol].isNull()
    ) {
      continue;
    }

    if (
      row[jdCol].as<double>() > 2400000 &&
      row[distCol].as<double>() > 0 &&
      row[speedCol].as<double>() > 0
    ) {
      validCount++;
    }
  }

  if (validCount == 0) return false;

  asteroidCount = 0;
  int closeCount = 0;

  for (JsonArray row : rows) {
    if (asteroidCount >= MAX_NEO)
      break;

    if (
      row[nameCol].isNull() ||
      row[jdCol].isNull() ||
      row[distCol].isNull() ||
      row[speedCol].isNull()
    ) {
      continue;
    }

    double jd = row[jdCol].as<double>();
    double distanceAU = row[distCol].as<double>();
    float speed = row[speedCol].as<float>();

    if (
      jd <= 2400000 ||
      distanceAU <= 0 ||
      speed <= 0
    ) {
      continue;
    }

    Asteroid a;

    a.name = row[nameCol].as<String>();
    a.distanceLD = distanceAU * AU_KM / LD_KM;
    a.speed = speed;
    a.approachTime = julianToUnix(jd);

    if (
      diamCol >= 0 &&
      !row[diamCol].isNull()
    ) {
      float d = row[diamCol].as<float>();

      if (d > 0)
        a.diameterM = d * 1000.0;
    }

    a.id =
      a.name + ":" +
      String((long long)a.approachTime);

    a.valid = true;

    asteroids[asteroidCount++] = a;

    if (a.distanceLD <= 5.0)
      closeCount++;
  }

  selectNextAsteroid();

  Serial.printf(
    "[NASA JPL] TRACKING: %d\n",
    asteroidCount
  );

  Serial.printf(
    "[NASA JPL] WITHIN 5LD: %d\n",
    closeCount
  );

  if (validCount > MAX_NEO) {
    Serial.println(
      "[NASA JPL] CACHE LIMIT REACHED"
    );
  }

  if (nextAsteroid.valid) {
    Serial.printf(
      "[NASA JPL] NEXT: %s | %.2f LD | %s\n",
      nextAsteroid.name.c_str(),
      nextAsteroid.distanceLD,
      countdown(
        nextAsteroid.approachTime
      ).c_str()
    );
  }

  return true;
}

void updateNEO() {
  neoOK = fetchAsteroids();

  if (neoOK)
    neoInitialized = true;

  Serial.printf(
    "[NASA JPL] STATUS: %s\n",
    statusText(neoOK, neoHTTP).c_str()
  );
}

void checkAsteroidEvents() {
  if (!clockReady() || !neoInitialized)
    return;

  time_t now = time(nullptr);

  for (int i = 0; i < asteroidCount; i++) {
    Asteroid& a = asteroids[i];

    if (!a.valid) continue;
    if (a.distanceLD > 5.0) continue;
    if (a.approachTime > now) continue;
    if (now - a.approachTime > 3600) continue;

    String id = "JPL:" + a.id;

    if (eventExists(id)) continue;

    Event e;

    e.id = id;
    e.type = "NEO PASS";
    e.value = String(a.distanceLD, 1) + "LD";
    e.detail = a.name;
    e.source = "JPL";
    e.timestamp = a.approachTime;

    addEvent(e, true);
  }

  if (
    nextAsteroid.valid &&
    nextAsteroid.approachTime <= now
  ) {
    selectNextAsteroid();
  }
}

// ==========================================
// NASA EONET
// ==========================================

int earthCategoryIndex(const String& id) {
  for (int i = 0; i < EARTH_CATEGORY_COUNT; i++) {
    if (id == earthCategoryIDs[i])
      return i;
  }

  return -1;
}

void registerEarthEvent(
  const EarthEvent& item,
  bool notify
) {
  if (!item.valid || item.category < 0)
    return;

  Event e;

  e.id = "EONET:" + item.id;
  e.type = "EARTH EVENT";
  e.value = earthCategoryNames[item.category];
  e.detail = item.title;
  e.source = "EONET";
  e.timestamp = item.firstObserved;

  addEvent(e, notify);
}

bool fetchEarthEvents() {
  JsonDocument filter;
  JsonDocument doc;

  // Keep only fields needed by the OLED.
  // Coordinates, descriptions and sources
  // are discarded to conserve memory.

  filter["events"][0]["id"] = true;
  filter["events"][0]["title"] = true;

  filter["events"][0]
        ["categories"][0]["id"] = true;

  filter["events"][0]
        ["geometry"][0]["date"] = true;

  Serial.printf(
    "[EONET] HEAP BEFORE: %u\n",
    ESP.getFreeHeap()
  );

  if (!getJSON(
    "NASA EONET",
    EONET_API,
    doc, filter, eonetHTTP
  )) {
    return false;
  }

  if (!doc["events"].is<JsonArray>()) {
    Serial.println("[EONET] INVALID FORMAT");
    return false;
  }

  JsonArray rows = doc["events"].as<JsonArray>();

  int counts[EARTH_CATEGORY_COUNT] = {};
  int total = 0;
  int validRows = 0;

  EarthEvent latest;
  EarthEvent newestStarted;

  time_t now = time(nullptr);

  for (JsonObject row : rows) {
    String id = row["id"] | "";
    String title = row["title"] | "";

    if (id.length() == 0)
      continue;

    bool categoriesFound[
      EARTH_CATEGORY_COUNT
    ] = {};

    int primaryCategory = -1;

    for (JsonObject cat :
         row["categories"].as<JsonArray>()) {

      String catID = cat["id"] | "";

      int index = earthCategoryIndex(catID);

      if (index >= 0) {
        categoriesFound[index] = true;

        if (primaryCategory < 0)
          primaryCategory = index;
      }
    }

    if (primaryCategory < 0)
      continue;

    validRows++;

    for (int i = 0; i < EARTH_CATEGORY_COUNT; i++) {
      if (categoriesFound[i])
        counts[i]++;
    }

    // Count each event only once in TOTAL.
    total++;

    time_t firstSeen = 0;
    time_t latestSeen = 0;

    for (JsonObject geo :
         row["geometry"].as<JsonArray>()) {

      String date = geo["date"] | "";

      time_t observed = parseUTC(date);

      if (observed <= 0 || observed > now)
        continue;

      if (firstSeen == 0 || observed < firstSeen)
        firstSeen = observed;

      if (observed > latestSeen)
        latestSeen = observed;
    }

    if (latestSeen <= 0)
      continue;

    EarthEvent item;

    item.id = id;
    item.title =
      title.length() ? title : "UNKNOWN";
    item.category = primaryCategory;
    item.observed = latestSeen;
    item.firstObserved = firstSeen;
    item.valid = true;

    // Latest dated observation.
    if (
      !latest.valid ||
      item.observed > latest.observed
    ) {
      latest = item;
    }

    // Most recently started event.
    if (
      !newestStarted.valid ||
      item.firstObserved >
      newestStarted.firstObserved
    ) {
      newestStarted = item;
    }

    // Log newly observed events from the
    // last 24 hours. Do not flood the log
    // with years-old open EONET records.

    time_t age = now - item.firstObserved;

    if (age >= 0 && age <= 86400) {
      registerEarthEvent(
        item,
        eonetInitialized
      );
    }
  }

  if (rows.size() > 0 && validRows == 0) {
    Serial.println(
      "[EONET] NO VALID CATEGORIES"
    );

    return false;
  }

  for (int i = 0; i < EARTH_CATEGORY_COUNT; i++) {
    earthCounts[i] = counts[i];
  }

  earthTotal = total;
  latestEarth = latest;

  // Seed the first event log with the
  // most recent started event if available.

  if (!eonetInitialized && newestStarted.valid) {
    registerEarthEvent(newestStarted, false);
  }

  eonetInitialized = true;
  earthLastSuccess = millis();

  Serial.printf(
    "[EONET] SAMPLE OPEN: %d\n",
    earthTotal
  );

  for (int i = 0; i < EARTH_CATEGORY_COUNT; i++) {
    Serial.printf(
      "[EONET] %s: %d\n",
      earthCategoryNames[i],
      earthCounts[i]
    );
  }

  if (latestEarth.valid) {
    Serial.printf(
      "[EONET] LATEST: %s | %s\n",
      earthCategoryNames[
        latestEarth.category
      ],
      latestEarth.title.c_str()
    );
  }

  return true;
}

void updateEONET() {
  eonetOK = fetchEarthEvents();

  Serial.printf(
    "[EONET] STATUS: %s\n",
    statusText(eonetOK, eonetHTTP).c_str()
  );

  Serial.printf(
    "[EONET] FREE HEAP: %u\n",
    ESP.getFreeHeap()
  );
}

// ==========================================
// DISPLAY UTILITIES
// ==========================================

// SAFECAST: regional reported measurements, not an onboard sensor.
void updateRadiation() {
  JsonDocument filter, doc;
  filter[0]["value"] = true;
  filter[0]["unit"] = true;
  filter[0]["latitude"] = true;
  filter[0]["longitude"] = true;
  filter[0]["captured_at"] = true;
  String url = "https://api.safecast.org/measurements.json?latitude=";
  url += String(HOME_LAT, 4);
  url += "&longitude=" + String(HOME_LON, 4);
  url += "&distance=300000&unit=usv&per_page=20&captured_after=" + dateUTC(30);
  radOK = false;
  if (!getJSON("SAFECAST", url, doc, filter, radHTTP)) return;
  if (!doc.is<JsonArray>()) return;
  time_t newest = 0;
  float value = NAN, dist = NAN;
  for (JsonObject row : doc.as<JsonArray>()) {
    String unit = row["unit"] | "";
    unit.toLowerCase();
    if (unit != "usv" || row["value"].isNull() ||
        row["latitude"].isNull() || row["longitude"].isNull()) continue;
    double lat = row["latitude"].as<double>();
    double lon = row["longitude"].as<double>();
    if (!isfinite(lat) || !isfinite(lon) || fabs(lat)>90 || fabs(lon)>180) continue;
    float d = distanceKm(lat, lon);
    float v = row["value"].as<float>();
    String stamp = row["captured_at"] | "";
    time_t t = parseUTC(stamp);
    if (!isfinite(v) || v < 0 || d > 300 || t <= 0 || t > time(nullptr)) continue;
    if (t < time(nullptr)-30L*86400L) continue;
    if (t > newest || (t == newest && d < dist)) {
      newest = t; value = v; dist = d;
    }
  }
  if (doc.as<JsonArray>().size() && newest == 0) {
    Serial.println("[SAFECAST] NO VALID REGIONAL READINGS");
  }
  radValue = value; radDistance = dist; radStamp = newest;
  radOK = true;
  if (newest) Serial.printf("[SAFECAST] %.3f uSv/h | %.1f KM | AGE %ld S\n", radValue, radDistance, (long)(time(nullptr)-radStamp));
  else Serial.println("[SAFECAST] NO RECENT DATA");
}

String radiationAge() {
  if (!radStamp) return "NO DATA";
  long age = (long)(time(nullptr)-radStamp);
  if (age < 0) return "TIME ERR";
  if (age < 3600) return String(age/60) + "M AGO";
  if (age < 86400) return String(age/3600) + "H AGO";
  return String(age/86400) + "D AGO";
}

void centeredText(
  const String& text,
  int y,
  int size = 1
) {
  display.setTextSize(size);

  int x =
    (128 - (int)text.length() * 6 * size) / 2;

  display.setCursor(max(0, x), y);
  display.print(text);
}

void textAt(
  int x,
  int y,
  const String& value,
  int size = 1
) {
  display.setTextSize(size);
  display.setCursor(x, y);
  display.print(value);
}

void drawHeader(const char* title) {
  display.setTextColor(WHITE);

  textAt(0, 0, title);

  display.drawFastHLine(
    0, 10, 128, WHITE
  );
}

void drawFooter(const String& source) {
  display.setTextColor(WHITE);
  display.setTextSize(1);

  display.drawFastHLine(
    0, 55, 128, WHITE
  );

  textAt(0, 57, localClock());

  String number =
    String(currentPage + 1) +
    "/" + String(PAGE_COUNT);

  int pageX =
    128 - number.length() * 6;

  int available =
    max(0, (pageX - 36) / 6);

  textAt(
    36, 57,
    shorten(source, available)
  );

  textAt(pageX, 57, number);
}

// ==========================================
// RADAR GRAPHIC
// ==========================================

void drawRadar(
  int cx,
  int cy,
  int r,
  const Quake& q
) {
  display.drawCircle(cx, cy, r, WHITE);

  display.drawCircle(
    cx, cy, r * 2 / 3, WHITE
  );

  display.drawCircle(
    cx, cy, r / 3, WHITE
  );

  display.drawFastHLine(
    cx-r, cy, r*2, WHITE
  );

  display.drawFastVLine(
    cx, cy-r, r*2, WHITE
  );

  float a = millis() / 650.0;

  display.drawLine(
    cx, cy,
    cx + cos(a)*r,
    cy + sin(a)*r,
    WHITE
  );

  display.drawPixel(cx, cy, WHITE);

  if (q.valid && q.distance <= 300) {
    float bearing = bearingTo(q.lat, q.lon);

    float radius = q.distance / 300.0 * r;

    int x = cx + sin(bearing)*radius;
    int y = cy - cos(bearing)*radius;

    display.fillCircle(x, y, 2, WHITE);
  }
}

// ==========================================
// SUN GRAPHIC
// ==========================================

void drawSun(int cx, int cy, int radius) {
  display.drawCircle(
    cx, cy, radius, WHITE
  );

  for (int i = 0; i < 16; i++) {
    float a = i * PI / 8;

    int length =
      radius + 5 +
      (int)(2*sin(millis()/400.0+i));

    display.drawLine(
      cx + cos(a)*(radius+2),
      cy + sin(a)*(radius+2),
      cx + cos(a)*length,
      cy + sin(a)*length,
      WHITE
    );
  }

  display.drawLine(
    cx-8, cy-3, cx, cy-7, WHITE
  );

  display.drawLine(
    cx, cy-7, cx+8, cy-3, WHITE
  );

  display.drawLine(
    cx-6, cy+6, cx+2, cy+8, WHITE
  );
}

// ==========================================
// SEISMIC GRAPHIC
// ==========================================

void drawWaveform() {
  const int wave[] = {
    0, 0, 2, -3, 5, -12,
    15, -8, 4, -2, 0, 0
  };

  for (int i = 0; i < 11; i++) {
    display.drawLine(
      74+i*4,
      33+wave[i],
      74+(i+1)*4,
      33+wave[i+1],
      WHITE
    );
  }
}

// ==========================================
// ASTEROID GRAPHIC
// ==========================================

void drawAsteroidGraphic(int cx, int cy) {
  display.drawCircle(cx, cy, 12, WHITE);

  display.drawLine(
    cx-7, cy-8, cx-1, cy-5, WHITE
  );

  display.drawLine(
    cx-1, cy-5, cx+2, cy+1, WHITE
  );

  display.drawLine(
    cx+2, cy+1, cx-4, cy+6, WHITE
  );

  display.drawLine(
    cx-4, cy+6, cx-2, cy+10, WHITE
  );

  display.drawLine(
    cx+7, cy-7, cx+4, cy-2, WHITE
  );

  display.drawLine(
    cx+4, cy-2, cx+9, cy+3, WHITE
  );

  float phase =
    (millis() % 6000UL) / 6000.0;

  for (int i = 0; i < 24; i += 2) {
    float t = i / 24.0;

    int x = cx - 21 + t * 42;

    int y =
      cy - 17 + 16 * pow(2*t-1, 2);

    display.drawPixel(x, y, WHITE);
  }

  int ax = cx - 21 + phase * 42;

  int ay =
    cy - 17 + 16 * pow(2*phase-1, 2);

  display.fillTriangle(
    ax-3, ay-2,
    ax+2, ay-3,
    ax+4, ay+1,
    WHITE
  );

  display.fillTriangle(
    ax-3, ay-2,
    ax-2, ay+3,
    ax+4, ay+1,
    WHITE
  );
}

// ==========================================
// EARTH EVENT GRAPHICS
// ==========================================

void drawVolcano(int cx, int cy) {
  display.drawLine(
    cx-19, cy+15,
    cx-5, cy-7, WHITE
  );

  display.drawLine(
    cx-5, cy-7,
    cx+5, cy-7, WHITE
  );

  display.drawLine(
    cx+5, cy-7,
    cx+19, cy+15, WHITE
  );

  display.drawFastHLine(
    cx-19, cy+15, 39, WHITE
  );

  display.drawLine(
    cx-5, cy-7,
    cx, cy+1, WHITE
  );

  display.drawLine(
    cx, cy+1,
    cx+5, cy-7, WHITE
  );

  for (int i = 0; i < 5; i++) {
    int offset =
      (millis()/180 + i*4) % 18;

    int x =
      cx + (int)(sin(i*2.1)*6);

    int y =
      cy-9-offset/2;

    display.drawCircle(
      x, y, 1+i%2, WHITE
    );
  }
}

void drawFire(int cx, int cy) {
  int wobble =
    (int)(3*sin(millis()/180.0));

  display.drawLine(
    cx, cy-18,
    cx-12, cy+2, WHITE
  );

  display.drawLine(
    cx-12, cy+2,
    cx-8, cy+12, WHITE
  );

  display.drawLine(
    cx-8, cy+12,
    cx, cy+16, WHITE
  );

  display.drawLine(
    cx, cy+16,
    cx+9, cy+11, WHITE
  );

  display.drawLine(
    cx+9, cy+11,
    cx+12, cy, WHITE
  );

  display.drawLine(
    cx+12, cy,
    cx+5+wobble, cy-9, WHITE
  );

  display.drawLine(
    cx+5+wobble, cy-9,
    cx, cy-18, WHITE
  );

  display.fillTriangle(
    cx, cy-2,
    cx-5, cy+12,
    cx+5, cy+12,
    WHITE
  );
}

void drawStorm(int cx, int cy) {
  float phase = millis()/650.0;

  for (int i = 0; i < 60; i++) {
    float t = i/10.0;
    float r = 2+t*2.5;

    float a = t+phase;

    int x = cx+cos(a)*r;
    int y = cy+sin(a)*r;

    display.drawPixel(x, y, WHITE);

    int x2 = cx+cos(a+PI)*r;
    int y2 = cy+sin(a+PI)*r;

    display.drawPixel(x2, y2, WHITE);
  }

  display.drawCircle(
    cx, cy, 3, WHITE
  );
}

void drawFlood(int cx, int cy) {
  display.drawTriangle(
    cx-12, cy-5,
    cx, cy-16,
    cx+12, cy-5,
    WHITE
  );

  display.drawRect(
    cx-9, cy-5,
    19, 17, WHITE
  );

  for (int row = 0; row < 3; row++) {
    for (int x = -20; x < 20; x++) {
      float a =
        x/3.0+millis()/220.0;

      int y =
        cy+4+row*6+
        (int)(2*sin(a));

      display.drawPixel(
        cx+x, y, WHITE
      );
    }
  }
}

void drawDust(int cx, int cy) {
  for (int i = 0; i < 28; i++) {
    int x =
      ((millis()/80+i*13)%39)-19;

    int y =
      ((i*7)%29)-14;

    display.drawPixel(
      cx+x, cy+y, WHITE
    );
  }

  display.drawFastHLine(
    cx-16, cy+16, 32, WHITE
  );
}

void drawLandslide(int cx, int cy) {
  display.drawLine(
    cx-18, cy-15,
    cx+17, cy+17, WHITE
  );

  display.drawLine(
    cx-18, cy-15,
    cx-18, cy+17, WHITE
  );

  display.drawFastHLine(
    cx-18, cy+17,
    36, WHITE
  );

  for (int i = 0; i < 5; i++) {
    int offset =
      (millis()/120+i*7)%25;

    int x = cx-12+offset;
    int y = cy-17+offset;

    display.drawRect(
      x, y, 3+i%2, 3+i%2, WHITE
    );
  }
}

void drawIce(int cx, int cy) {
  display.drawLine(
    cx-18, cy,
    cx+18, cy, WHITE
  );

  display.drawTriangle(
    cx-14, cy,
    cx-4, cy-17,
    cx+12, cy, WHITE
  );

  display.drawTriangle(
    cx-15, cy+2,
    cx+15, cy+2,
    cx+3, cy+18,
    WHITE
  );
}

void drawEarthGraphic(
  int category,
  int cx,
  int cy
) {
  switch (category) {
    case 0:
      drawVolcano(cx, cy);
      break;

    case 1:
      drawFire(cx, cy);
      break;

    case 2:
      drawStorm(cx, cy);
      break;

    case 3:
      drawFlood(cx, cy);
      break;

    case 4:
      drawDust(cx, cy);
      break;

    case 5:
      drawLandslide(cx, cy);
      break;

    case 6:
      drawIce(cx, cy);
      break;

    default:
      display.drawCircle(
        cx, cy, 13, WHITE
      );

      display.drawFastHLine(
        cx-13, cy, 26, WHITE
      );

      display.drawFastVLine(
        cx, cy-13, 26, WHITE
      );

      break;
  }
}

// ==========================================
// BOOT AND WIFI
// ==========================================

void bootScreen() {
  for (int frame = 0; frame < 36; frame++) {
    display.clearDisplay();
    display.setTextColor(WHITE);

    centeredText("ANOMALY", 2, 2);
    centeredText("STATION 0.1", 21);

    drawRadar(
      64, 44, 12, Quake()
    );

    centeredText(
      "INITIALIZING", 57
    );

    display.display();

    delay(45);
  }
}

void setupScreen() {
  display.clearDisplay();
  display.setTextColor(WHITE);

  drawHeader("NETWORK SETUP");

  centeredText("CONNECT TO WIFI", 17);
  centeredText("ANOMALY-SETUP", 29);
  centeredText("192.168.4.1", 42);
  centeredText("AWAITING CONFIG", 56);

  display.display();
}

// ==========================================
// SCREEN 01 - LATEST TRANSMISSION
// ==========================================

void drawTransmission() {
  display.fillRect(
    0, 0, 128, 11, WHITE
  );

  display.setTextColor(BLACK);

  textAt(
    3, 2, "LATEST TRANSMISSION"
  );

  display.setTextColor(WHITE);

  if (eventCount == 0) {
    centeredText("AWAITING SIGNAL", 23);
    centeredText("MONITORING", 39);

    drawFooter("SCAN");
    return;
  }

  Event& e = events[0];

  textAt(
    2, 14,
    shorten(e.type, 18)
  );

  if (e.type == "EARTH EVENT") {
    textAt(
      2, 27,
      shorten(e.value, 13)
    );

    int category = -1;

    for (int i = 0; i < EARTH_CATEGORY_COUNT; i++) {
      if (e.value == earthCategoryNames[i]) {
        category = i;
        break;
      }
    }

    drawEarthGraphic(
      category, 105, 34
    );

    textAt(
      2, 46,
      scrollingText(e.detail, 13)
    );
  } else {
    textAt(
      2, 25,
      shorten(e.value, 6),
      2
    );

    if (e.type == "SEISMIC")
      drawWaveform();

    else if (e.type == "SOLAR FLARE")
      drawSun(106, 33, 12);

    else if (e.type == "NEO PASS")
      drawAsteroidGraphic(105, 31);

    textAt(
      2, 46,
      scrollingText(
        e.detail,
        e.type == "NEO PASS" ? 13 : 21
      )
    );
  }

  drawFooter(e.source);
}

// ==========================================
// SCREEN 02 - ANOMALY LOG
// ==========================================

void drawLog() {
  drawHeader("ANOMALY // LOG");

  textAt(109, 0, "UTC");

  if (eventCount == 0) {
    centeredText("NO EVENTS", 28);
    drawFooter("SCAN");
    return;
  }

  int count = min(eventCount, 3);

  display.drawFastVLine(
    4, 17,
    (count-1)*14,
    WHITE
  );

  for (int i = 0; i < count; i++) {
    int y = 14+i*14;

    if (i == 0)
      display.fillCircle(
        4, y+3, 2, WHITE
      );

    else
      display.drawCircle(
        4, y+3, 2, WHITE
      );

    String label = events[i].type;

    if (label == "EARTH EVENT")
      label = "EARTH";

    String line =
      formatEventTime(events[i].timestamp) +
      " " +
      events[i].value +
      " " +
      label;

    textAt(
      10, y,
      shorten(line, 19)
    );
  }

  drawFooter(
    String(eventCount) + " EVENTS"
  );
}

// ==========================================
// SCREEN 03 - SEISMIC
// ==========================================

void drawSeismic() {
  drawHeader("SEISMIC ACTIVITY");

  const Quake& q =
    regional.valid ?
    regional :
    globalQuake;

  if (!q.valid) {
    textAt(0, 18, "M --", 2);

    textAt(
      0, 39,
      regionalOK && globalOK ?
      "NO MATCH" : "NO DATA"
    );

    drawRadar(104, 33, 20, q);
  } else {
    textAt(
      0, 14,
      "M" + String(q.mag, 1), 2
    );

    textAt(
      0, 31,
      scrollingText(q.place, 13)
    );

    textAt(
      0, 40,
      "D:" + String(q.depth, 0) + "KM"
    );

    textAt(
      0, 47,
      String(q.distance, 0) + "KM"
    );

    drawRadar(104, 33, 20, q);
  }

  bool selectedOK =
    regional.valid ?
    regionalOK : globalOK;

  drawFooter(
    selectedOK ? "USGS" : "STALE"
  );
}

// ==========================================
// SCREEN 04 - RADIATION
// ==========================================

void drawRadiation() {
  drawHeader("RADIATION MONITOR");

  bool hasReading = radStamp > 0 && isfinite(radValue) && time(nullptr)-radStamp <= 30L*86400L;
  textAt(2, 15, hasReading ? shorten(String(radValue, 3), 7) : String("--.---"), 2);
  textAt(3, 32, "uSv/h");
  textAt(3, 41, hasReading ? String(radDistance, 0) + "KM AWAY" : (radOK ? String("NO DATA") : statusText(false, radHTTP)));
  textAt(3, 48, hasReading ? radiationAge() : String("REGIONAL"));

  int cx = 108;
  int cy = 33;

  display.drawCircle(
    cx, cy, 14, WHITE
  );

  for (int i = 0; i < 3; i++) {
    float a = i*2*PI/3;

    display.fillTriangle(
      cx+cos(a)*4,
      cy+sin(a)*4,

      cx+cos(a-0.45)*12,
      cy+sin(a-0.45)*12,

      cx+cos(a+0.45)*12,
      cy+sin(a+0.45)*12,

      WHITE
    );
  }

  display.fillCircle(
    cx, cy, 2, WHITE
  );

  drawFooter(radOK ? "SAFECAST" : (radStamp ? "STALE" : "SAFE ERR"));
}

// ==========================================
// SCREEN 05 - COSMIC RAYS
// ==========================================


// NMDB Oulu neutron monitor, hourly efficiency-corrected counts/s.
const unsigned long COSMIC_INTERVAL = 900000UL;
unsigned long lastCOSMIC = 0;
int cosmicHTTP = 0;
bool cosmicOK = false;
float cosmicRates[24] = {};
time_t cosmicTimes[24] = {};
int cosmicCount = 0;
float cosmicBaseline = NAN;
float cosmicChange = NAN;

void updateCosmic() {
  cosmicOK = false;
  cosmicHTTP = -1;
  const char* url = "https://www.nmdb.eu/nest/draw_graph.php?wget=1&stations%5B%5D=OULU&output=ascii&tabchoice=ori&dtype=corr_for_efficiency&date_choice=last&last_days=24&last_label=hours_label&tresolution=60&yunits=0";
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setConnectTimeout(10000);
  http.setTimeout(30000);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  Serial.println("[NMDB OULU] REQUEST");
  if (!http.begin(client, url)) return;
  http.addHeader("Accept-Encoding", "identity");
  cosmicHTTP = http.GET();
  Serial.printf("[NMDB OULU] HTTP %d\n", cosmicHTTP);
  if (cosmicHTTP != 200) { http.end(); return; }
  EonetBody sink;
  int expected = http.getSize();
  int received = http.writeToStream(&sink);
  http.end();
  client.stop();
  Serial.printf("[NMDB OULU] Received: %d\n", received);
  if (received < 0) { cosmicHTTP = received; return; }
  if (sink.overflow || received != (int)sink.body.length() || (expected >= 0 && received != expected)) return;
  float rates[24] = {};
  time_t stamps[24] = {};
  int n = 0;
  // Accept only dated semicolon-delimited measurement rows; skip headers/nulls.
  const char* p = sink.body.c_str();
  while (*p) {
    int y, m, d, h, minute, sec, used = 0;
    if (sscanf(p, "%d-%d-%d %d:%d:%d%n", &y,&m,&d,&h,&minute,&sec,&used) == 6 && used > 0) {
      const char* q = p + used;
      while (*q == ' ' || *q == '\t') ++q;
      if (*q == ';') {
        char* end = nullptr;
        float rate = strtof(q+1, &end);
        char stamp[32];
        snprintf(stamp,sizeof(stamp),"%04d-%02d-%02dT%02d:%02d:%02d",y,m,d,h,minute,sec);
        time_t t = parseUTC(String(stamp));
        if (end != q+1 && isfinite(rate) && rate > 0 && t > 0 && t <= time(nullptr) && (n == 0 || t > stamps[n-1])) {
          if (n == 24) { for(int i=1;i<24;i++){rates[i-1]=rates[i]; stamps[i-1]=stamps[i];} n=23; }
          rates[n]=rate; stamps[n]=t; n++;
        }
      }
    }
    const char* next = strchr(p, '\n');
    if (!next) break;
    p = next+1;
  }
  if (n < 2) { Serial.println("[NMDB OULU] NO VALID ROWS"); return; }
  for(int i=0;i<n;i++){ cosmicRates[i]=rates[i]; cosmicTimes[i]=stamps[i]; }
  cosmicCount=n;
  double sum=0;
  for(int i=0;i<n-1;i++) sum+=rates[i];
  cosmicBaseline=sum/(n-1);
  cosmicChange=100.0f*(rates[n-1]/cosmicBaseline-1.0f);
  cosmicOK=true;
  Serial.printf("[NMDB OULU] SAMPLES: %d | RATE: %.3f CPS | DELTA: %+.2f%% | AGE: %ld S\n",n,rates[n-1],cosmicChange,(long)(time(nullptr)-stamps[n-1]));
}

void drawCosmic() {
  drawHeader("COSMIC RAYS / OULU");
  if (cosmicCount < 2) {
    centeredText("AWAITING DATA",19);
    centeredText(statusText(cosmicOK,cosmicHTTP),34);
    drawFooter("NMDB");
    return;
  }
  bool stale = !cosmicOK || time(nullptr)-cosmicTimes[cosmicCount-1] > 10800;
  String delta=(cosmicChange>=0 ? String("+") : String(""))+String(cosmicChange,1)+"%";
  textAt(0,15,delta,1);
  textAt(0,27,String(cosmicRates[cosmicCount-1],1)+" CPS");
  textAt(0,39,"VS AVG");
  textAt(0,47,formatEventTime(cosmicTimes[cosmicCount-1])+"Z");
  float lo=cosmicRates[0],hi=lo;
  for(int i=1;i<cosmicCount;i++){lo=min(lo,cosmicRates[i]);hi=max(hi,cosmicRates[i]);}
  float span=max(hi-lo,0.001f);
  display.drawFastVLine(75,15,37,WHITE);
  display.drawFastHLine(75,52,52,WHITE);
  for(int i=1;i<cosmicCount;i++){
    if(cosmicTimes[i]-cosmicTimes[i-1]>5400) continue;
    int x1=76+(i-1)*50/(cosmicCount-1),x2=76+i*50/(cosmicCount-1);
    int y1=50-(int)((cosmicRates[i-1]-lo)/span*33),y2=50-(int)((cosmicRates[i]-lo)/span*33);
    display.drawLine(x1,y1,x2,y2,WHITE);
  }
  drawFooter(stale ? "NM STALE" : "NMDB");
}

// ==========================================
// SCREEN 06 - SOLAR ACTIVITY
// ==========================================

void drawSolarActivity() {
  drawHeader("SOLAR ACTIVITY");

  drawSun(23, 33, 13);

  textAt(
    46, 14,
    "FLR:" +
    (nasaOK ? flareClass : "--")
  );

  textAt(
    46, 24,
    "WND:" +
    (windOK ?
      String(windSpeed, 0) + "KM/S" :
      String("--"))
  );

  textAt(
    46, 34,
    "KP:" +
    (kpOK ?
      String(kp, 1) :
      String("--"))
  );

  textAt(46, 44, stormLevel());

  if (windOK && kpOK && nasaOK) {
    drawFooter("NOAA/NASA");
  } else if (windOK || kpOK || nasaOK) {
    drawFooter("PARTIAL");
  } else {
    drawFooter("NO DATA");
  }
}

// ==========================================
// SCREEN 07 - NEAR EARTH OBJECTS
// ==========================================

void drawNEO() {
  drawHeader("NEAR EARTH OBJECTS");

  drawAsteroidGraphic(24, 34);

  if (!nextAsteroid.valid) {
    if (neoOK) {
      textAt(51, 15, "NO APPROACH");
      textAt(51, 27, "WITHIN 10LD");
      textAt(51, 39, "NEXT 7 DAYS");
    } else {
      textAt(51, 17, "AWAITING");
      textAt(51, 28, "JPL DATA");

      textAt(
        51, 40,
        shorten(
          statusText(false, neoHTTP), 12
        )
      );
    }

    drawFooter(
      neoOK ? "JPL" : "NO DATA"
    );

    return;
  }

  Asteroid& a = nextAsteroid;

  textAt(
    51, 13,
    scrollingText(a.name, 12)
  );

  String diameter = "D:N/A";

  if (isfinite(a.diameterM)) {
    if (a.diameterM >= 1000) {
      diameter =
        "D:" +
        String(a.diameterM/1000.0, 2) +
        "KM";
    } else {
      diameter =
        "D:" +
        String(a.diameterM, 0) +
        "M";
    }
  }

  textAt(51, 23, diameter);

  textAt(
    51, 33,
    "DIST:" +
    String(a.distanceLD, 2) +
    "LD"
  );

  textAt(
    51, 43,
    "V:" +
    String(a.speed, 1) +
    "KM/S"
  );

  display.drawFastHLine(
    0, 55, 128, WHITE
  );

  textAt(
    0, 57,
    "ETA:" + countdown(a.approachTime)
  );

  textAt(
    79, 57,
    neoOK ? "JPL" : "OLD"
  );

  textAt(104, 57, "7/10");
}

// ==========================================
// SCREEN 08 - EARTH EVENTS
// GLOBAL OVERVIEW
// ==========================================

void earthCounter(
  int x,
  int y,
  const String& label,
  int value
) {
  textAt(x, y, label);

  String number = String(value);

  int right =
    x < 64 ? 61 : 127;

  int numberX =
    right - number.length()*6;

  textAt(
    numberX, y, number
  );
}

void drawEarthOverview() {
  drawHeader("EARTH / LAST 20");

  display.drawFastVLine(
    64, 13, 40, WHITE
  );

  earthCounter(
    0, 14, "VOLC", earthCounts[0]
  );

  earthCounter(
    0, 24, "FIRE", earthCounts[1]
  );

  earthCounter(
    0, 34, "STORM", earthCounts[2]
  );

  earthCounter(
    0, 44, "FLOOD", earthCounts[3]
  );

  earthCounter(
    69, 14, "DUST", earthCounts[4]
  );

  earthCounter(
    69, 24, "SLIDE", earthCounts[5]
  );

  earthCounter(
    69, 34, "ICE", earthCounts[6]
  );

  earthCounter(
    69, 44, "SAMP", earthTotal
  );

  drawFooter(
    eonetOK ? "EONET" : "STALE"
  );
}

// ==========================================
// SCREEN 08 - LATEST EARTH OBSERVATION
// ==========================================

void drawLatestEarth() {
  drawHeader("EARTH OBSERVATION");

  if (!latestEarth.valid) {
    centeredText("NO OBSERVATION", 24);
    centeredText("AVAILABLE", 39);

    drawFooter(
      eonetOK ? "EONET" : "STALE"
    );

    return;
  }

  int category = latestEarth.category;

  textAt(
    1, 15,
    earthCategoryNames[category]
  );

  textAt(
    1, 28,
    scrollingText(
      latestEarth.title, 13
    )
  );

  textAt(
    1, 41,
    formatEventTime(
      latestEarth.observed
    ) + " UTC"
  );

  drawEarthGraphic(
    category, 105, 33
  );

  drawFooter(
    eonetOK ? "EONET" : "STALE"
  );
}

void drawEarthEvents() {
  if (!eonetInitialized) {
    drawHeader("EARTH EVENTS");

    centeredText("AWAITING DATA", 19);

    centeredText(
      statusText(eonetOK, eonetHTTP),
      32
    );

    centeredText(
      "NASA EONET", 44
    );

    drawFooter(eonetHTTP == 0 ? "WAIT" : "RETRY");
    return;
  }

  // Alternate views every six seconds.
  // Always start with overview when entering.

  bool latestView =
    ((millis()-pageEntered)/6000UL)%2;

  if (latestView)
    drawLatestEarth();

  else
    drawEarthOverview();
}

// ==========================================
// SCREEN 09 - DEEP UNIVERSE
// ==========================================

const unsigned long GW_INTERVAL = 900000UL;
unsigned long lastGW = 0;
bool gwOK = false;
bool gwInitialized = false;
int gwHTTP = 0;
String gwId;
time_t gwTime = 0;
bool gwConfirmed = false;
bool gwRetracted = false;

void updateGW() {
  JsonDocument filter, doc;
  filter["superevents"][0]["superevent_id"] = true;
  filter["superevents"][0]["t_0"] = true;
  filter["superevents"][0]["gw_id"] = true;
  filter["superevents"][0]["is_gw"] = true;
  filter["superevents"][0]["labels"] = true;
  const String url = "https://gracedb.ligo.org/api/superevents/?query=public&count=10&orderby=-t_0&format=json";
  gwOK = false;
  if (!getJSON("GRACEDB", url, doc, filter, gwHTTP)) return;
  if (!doc["superevents"].is<JsonArray>()) {
    Serial.println("[GRACEDB] INVALID FORMAT"); return;
  }
  JsonArray rows = doc["superevents"].as<JsonArray>();
  String bestId;
  time_t bestTime = 0;
  bool confirmed = false, retracted = false;
  for (JsonObject row : rows) {
    String id = row["superevent_id"] | "";
    if (!id.startsWith("S")) continue;
    double gps = row["t_0"].as<double>();
    if (!isfinite(gps) || gps < 1000000000) continue;
    // GPS epoch to Unix UTC, using 18 leap seconds (post-2017).
    time_t stamp = (time_t)(gps + 315964800.0 - 18.0);
    if (stamp > time(nullptr)) continue;
    bool withdrawn = false;
    for (JsonVariant label : row["labels"].as<JsonArray>()) {
      if (label.as<String>() == "RETRACTED") withdrawn = true;
    }
    if (stamp > bestTime) {
      bestTime = stamp; bestId = id;
      String confirmedId = row["gw_id"] | "";
      confirmed = (row["is_gw"] | false) || confirmedId.startsWith("GW");
      retracted = withdrawn;
    }
  }
  if (rows.size() && bestId.length() == 0) {
    Serial.println("[GRACEDB] NO VALID ROWS"); return;
  }
  gwId = bestId; gwTime = bestTime;
  gwConfirmed = confirmed; gwRetracted = retracted;
  gwOK = true;
  // Do not issue discovery alarms for provisional candidates.
  if (gwTime && gwConfirmed && !gwRetracted) {
    Event e;
    e.id = "GW:" + gwId; e.type = "GW REPORT";
    e.value = "GW"; e.detail = gwId; e.source = "LVK";
    e.timestamp = gwTime;
    addEvent(e, false);
  }
  gwInitialized = true;
  Serial.printf("[GRACEDB] ROWS: %u | ID: %s | STATUS: %s\n", (unsigned)rows.size(), gwId.c_str(), gwRetracted ? "RETRACTED" : gwConfirmed ? "CONFIRMED" : "CANDIDATE");
}

void drawDeepUniverse() {
  drawHeader("DEEP UNIVERSE");
  if (!gwInitialized) {
    centeredText("AWAITING LVK DATA", 20);
    centeredText(statusText(gwOK, gwHTTP), 36);
    drawFooter("GRACEDB"); return;
  }
  if (!gwId.length()) {
    centeredText("NO PUBLIC RECORD", 25);
    drawFooter(gwOK ? "LVK" : "STALE"); return;
  }
  textAt(0, 13, "GRAVITY WAVES");
  textAt(0, 24, shorten(gwId, 13));
  textAt(0, 35, gwRetracted ? "RETRACTED" : gwConfirmed ? "CONFIRMED" : "CANDIDATE");
  long age = (long)(time(nullptr)-gwTime);
  textAt(0, 46, age >= 86400 ? String(age/86400)+"D AGO" : String(age/3600)+"H AGO");
  // Schematic chirp, not measured strain.
  for (int i=0;i<39;i++) {
    float x=i/39.0f, z=(i+1)/39.0f;
    int y=34+(int)(x*15*sin(30*x*x));
    int y2=34+(int)(z*15*sin(30*z*z));
    display.drawLine(86+i,y,87+i,y2,WHITE);
  }
  drawFooter(gwOK ? "LVK" : "STALE");
}

// ==========================================
// SCREEN 10 - STATION STATUS
// ==========================================

void drawStatus() {
  drawHeader("STATION STATUS");

  textAt(
    0, 13,
    String("WIFI:") +
    (WiFi.status() == WL_CONNECTED ?
      "OK" : "OFF")
  );

  textAt(
    69, 13,
    String("NTP:") +
    (clockReady() ? "OK" : "WAIT")
  );

  String usgsStatus;

  if (regionalOK && globalOK)
    usgsStatus = "OK";

  else if (regionalOK || globalOK)
    usgsStatus = "PART";

  else
    usgsStatus =
      compactStatus(false, globalHTTP);

  textAt(
    0, 23,
    "USGS:" + usgsStatus
  );

  textAt(
    69, 23,
    "JPL:" +
    compactStatus(neoOK, neoHTTP)
  );

  textAt(
    0, 33,
    "WND:" +
    compactStatus(windOK, windHTTP)
  );

  textAt(
    69, 33,
    "KP:" +
    compactStatus(kpOK, kpHTTP)
  );

  textAt(
    0, 43,
    "NASA:" +
    compactStatus(nasaOK, nasaHTTP)
  );

  textAt(
    69, 43,
    "EON:" +
    compactStatus(eonetOK, eonetHTTP)
  );

  unsigned int statusView = ((millis()-pageEntered)/3000UL)%4;
  drawFooter(statusView == 0 ? String(VERSION) : statusView == 1 ? String("RAD:") + compactStatus(radOK, radHTTP) : statusView == 2 ? String("NM:") + compactStatus(cosmicOK, cosmicHTTP) : String("GW:") + compactStatus(gwOK, gwHTTP));
}

// ==========================================
// ALERT SCREEN
// ==========================================

void drawAlert() {
  display.fillScreen(WHITE);
  display.setTextColor(BLACK);

  centeredText(
    "! NEW ANOMALY !", 2
  );

  centeredText(
    activeAlert.type, 14
  );

  if (activeAlert.value.length() > 10) {
    centeredText(
      activeAlert.value, 29
    );
  } else {
    centeredText(
      activeAlert.value, 25, 2
    );
  }

  centeredText(
    shorten(activeAlert.detail, 21),
    45
  );

  centeredText(
    "SOURCE: " + activeAlert.source,
    56
  );

  display.display();

  display.setTextColor(WHITE);
}

// ==========================================
// SCREEN MANAGER
// ==========================================

void drawPage() {
  display.clearDisplay();

  display.setTextColor(WHITE);
  display.setTextSize(1);

  switch (currentPage) {
    case 0:
      drawTransmission();
      break;

    case 1:
      drawLog();
      break;

    case 2:
      drawSeismic();
      break;

    case 3:
      drawRadiation();
      break;

    case 4:
      drawCosmic();
      break;

    case 5:
      drawSolarActivity();
      break;

    case 6:
      drawNEO();
      break;

    case 7:
      drawEarthEvents();
      break;

    case 8:
      drawDeepUniverse();
      break;

    case 9:
      drawStatus();
      break;
  }

  display.display();
}

// ==========================================
// SETUP
// ==========================================

void setup() {
  Serial.begin(115200);

  pinMode(TOUCH_PIN, INPUT);

  Wire.begin(OLED_SDA, OLED_SCL);

  if (!display.begin(
    SSD1306_SWITCHCAPVCC,
    OLED_ADDRESS
  )) {
    Serial.println("OLED ERROR");

    while (true)
      delay(1000);
  }

  display.setTextWrap(false);

  bootScreen();

  WiFi.mode(WIFI_STA);

  WiFi.setTxPower(
    WIFI_POWER_8_5dBm
  );

  WiFi.setAutoReconnect(true);

  wm.setConnectTimeout(30);

  wm.setConfigPortalBlocking(true);

  wm.setConfigPortalTimeout(180);

  wm.setDebugOutput(true);

  wm.setAPCallback(
    [](WiFiManager* manager) {

      WiFi.setTxPower(
        WIFI_POWER_8_5dBm
      );

      setupScreen();

      Serial.println(
        "AP started - TX Power: 8.5 dBm"
      );
    }
  );

  if (!wm.autoConnect(
    "ANOMALY-SETUP"
  )) {
    Serial.println(
      "WiFi connection failed"
    );

    delay(2000);
    ESP.restart();
  }

  WiFi.setTxPower(
    WIFI_POWER_8_5dBm
  );

  Serial.println("WIFI CONNECTED");

  Serial.print("IP: ");
  Serial.println(WiFi.localIP());

  Serial.print("RSSI: ");
  Serial.println(WiFi.RSSI());

  configTime(
    10800,
    0,
    "pool.ntp.org",
    "time.nist.gov"
  );

  lastTouch = digitalRead(TOUCH_PIN);

  pageEntered = millis();

  Serial.println(
    "ANOMALY STATION " VERSION
  );

  Serial.printf(
    "FREE HEAP: %u\n",
    ESP.getFreeHeap()
  );

  drawPage();
}

// ==========================================
// MAIN LOOP
// ==========================================

void loop() {
  bool touch = digitalRead(TOUCH_PIN);

  if (
    touch == HIGH &&
    lastTouch == LOW &&
    millis() - lastTouchTime > 250
  ) {
    if (alertActive) {
      alertActive = false;
    } else {
      currentPage =
        (currentPage+1)%PAGE_COUNT;

      pageEntered = millis();
    }

    lastTouchTime = millis();

    Serial.print("Page: ");
    Serial.println(pages[currentPage]);

    drawPage();
  }

  lastTouch = touch;

  checkAsteroidEvents();

  if (
    WiFi.status() == WL_CONNECTED &&
    clockReady()
  ) {
    unsigned long now = millis();

    if (
      lastUSGS == 0 ||
      now-lastUSGS >= USGS_INTERVAL
    ) {
      lastUSGS = now;
      updateUSGS();
    }

    else if (
      lastNOAA == 0 ||
      now-lastNOAA >= NOAA_INTERVAL
    ) {
      lastNOAA = now;
      updateNOAA();
    }

    else if (
      lastNASA == 0 ||
      now-lastNASA >= NASA_INTERVAL
    ) {
      lastNASA = now;
      updateNASA();
    }

    else if (
      lastNEO == 0 ||
      now-lastNEO >= NEO_INTERVAL
    ) {
      lastNEO = now;
      updateNEO();
    }

    else if (
      lastEONET == 0 ||
      now-lastEONET >= (eonetOK ? EONET_INTERVAL : EONET_RETRY)
    ) {
      updateEONET();
      lastEONET = millis();
    }
    else if (lastRAD == 0 || now-lastRAD >= (radOK ? RAD_INTERVAL : 60000UL)) {
      updateRadiation();
      lastRAD = millis();
    }
    else if (lastCOSMIC == 0 || now-lastCOSMIC >= (cosmicOK ? COSMIC_INTERVAL : 60000UL)) {
      updateCosmic();
      lastCOSMIC = millis();
    }
    else if (lastGW == 0 || now-lastGW >= (gwOK ? GW_INTERVAL : 60000UL)) {
      updateGW();
      lastGW = millis();
    }
  }

  if (
    alertActive &&
    millis()-alertStarted >= 8000
  ) {
    alertActive = false;
  }

  if (millis()-lastFrame >= 100) {
    lastFrame = millis();

    if (alertActive)
      drawAlert();

    else
      drawPage();
  }

  delay(5);
}