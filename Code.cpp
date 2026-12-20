
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <TinyGPSPlus.h>

// =====================================================
// MULTI-SENSOR SAFETY STICK
// ESP32 + Arduino IDE
// =====================================================

// ---------------- WIFI & PUSHBULLET ------------------

const char* WIFI_SSID     = "YOUR_WIFI_NAME";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

const char* PUSHBULLET_API_KEY = "YOUR_P押USHBULLET_ACCESS_TOKEN";

const char* PUSHBULLET_URL = "https://api.pushbullet.com/v2/pushes";

// ---------------- GPIO CONFIGURATION -----------------

const int TRIG_PIN = 5;
const int ECHO_PIN = 18;

const int FLAME_PIN = 34;

const int GPS_RX_PIN = 16;
const int GPS_TX_PIN = 17;

const int SOS_BUTTON_PIN = 27;

const int BUZZER_PIN = 25;
const int VIBRATION_PIN = 26;

// ---------------- SENSOR SETTINGS -------------------

const float OBSTACLE_DISTANCE_CM = 50.0;

const unsigned long ULTRASONIC_TIMEOUT_US = 30000;
const unsigned long SENSOR_INTERVAL_MS = 100;

const unsigned long FIRE_NOTIFICATION_COOLDOWN_MS = 10000;
const unsigned long WIFI_RECONNECT_INTERVAL_MS = 10000;
const unsigned long SOS_DEBOUNCE_MS = 300;

// ---------------- GPS -------------------------------

TinyGPSPlus gps;
HardwareSerial GPS_Serial(2);

double currentLatitude = 0.0;
double currentLongitude = 0.0;
bool gpsLocationValid = false;

// ---------------- SOS INTERRUPT ----------------------

volatile bool sosInterruptFlag = false;

// ---------------- TIMERS -----------------------------

unsigned long lastSensorRead = 0;
unsigned long lastFireNotification = 0;
unsigned long lastWifiReconnect = 0;
unsigned long lastSosHandled = 0;
unsigned long lastObstacleAlert = 0;
unsigned long lastFireLocalAlert = 0;

// ---------------- STATE ------------------------------

bool fireDetected = false;

// =====================================================
// SOS INTERRUPT
// =====================================================

void IRAM_ATTR sosButtonISR() {
  sosInterruptFlag = true;
}

// =====================================================
// WIFI CONNECTION
// =====================================================

void connectWiFi() {
  Serial.println("Connecting to Wi-Fi...");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startTime = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - startTime < 15000) {
    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.println("Wi-Fi connected!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println();
    Serial.println("Wi-Fi connection failed. Offline mode enabled.");
  }
}

// =====================================================
// WIFI RECONNECTION
// =====================================================

void maintainWiFi() {
  if (WiFi.status() != WL_CONNECTED &&
      millis() - lastWifiReconnect >= WIFI_RECONNECT_INTERVAL_MS) {

    lastWifiReconnect = millis();

    Serial.println("Reconnecting Wi-Fi...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

// =====================================================
// GPS UPDATE
// =====================================================

void updateGPS() {
  while (GPS_Serial.available()) {
    gps.encode(GPS_Serial.read());
  }

  if (gps.location.isValid() && gps.location.age() < 5000) {
    currentLatitude = gps.location.lat();
    currentLongitude = gps.location.lng();
    gpsLocationValid = true;
  }
}

// =====================================================
// ULTRASONIC SENSOR
// =====================================================

float readDistanceCM() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  unsigned long duration =
      pulseIn(ECHO_PIN, HIGH, ULTRASONIC_TIMEOUT_US);

  if (duration == 0) {
    return -1.0;
  }

  float distance = (duration * 0.0343) / 2.0;

  return distance;
}

// =====================================================
// BUZZER AND VIBRATION CONTROL
// =====================================================

void buzzerOn() {
  digitalWrite(BUZZER_PIN, HIGH);
}

void buzzerOff() {
  digitalWrite(BUZZER_PIN, LOW);
}

void vibrationOn() {
  digitalWrite(VIBRATION_PIN, HIGH);
}

void vibrationOff() {
  digitalWrite(VIBRATION_PIN, LOW);
}

// =====================================================
// OBSTACLE ALERT
// Two short beeps and two vibration pulses
// =====================================================

void obstacleAlert() {
  Serial.println("OBSTACLE DETECTED!");

  for (int i = 0; i < 2; i++) {
    buzzerOn();
    vibrationOn();

    delay(200);

    buzzerOff();
    vibrationOff();

    delay(100);
  }
}

// =====================================================
// FIRE LOCAL ALERT
// Long buzzer tone and sustained vibration
// =====================================================

void fireLocalAlert() {
  Serial.println("FIRE ALERT!");

  buzzerOn();
  vibrationOn();

  delay(1000);

  buzzerOff();
  vibrationOff();
}

// =====================================================
// SOS LOCAL CONFIRMATION
// Three rapid beeps
// =====================================================

void sosConfirmation() {
  Serial.println("SOS alert sent confirmation");

  for (int i = 0; i < 3; i++) {
    buzzerOn();
    vibrationOn();

    delay(100);

    buzzerOff();
    vibrationOff();

    delay(50);
  }
}

// =====================================================
// PUSHBULLET NOTIFICATION
// =====================================================

bool sendPushbulletNotification(String title, String message) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Pushbullet failed: Wi-Fi unavailable");
    return false;
  }

  if (strlen(PUSHBULLET_API_KEY) == 0 ||
      String(PUSHBULLET_API_KEY) == "YOUR_PUSHBULLET_ACCESS_TOKEN") {
    Serial.println("Pushbullet API key not configured");
    return false;
  }

  WiFiClientSecure client;

  // Prototype convenience only.
  // For production, validate the server TLS certificate.
  client.setInsecure();

  HTTPClient https;

  if (!https.begin(client, PUSHBULLET_URL)) {
    Serial.println("HTTPS connection initialization failed");
    return false;
  }

  https.addHeader("Content-Type", "application/json");
  https.addHeader("Access-Token", PUSHBULLET_API_KEY);

  // Simple JSON escaping for text fields.
  message.replace("\\", "\\\\");
  message.replace("\"", "\\\"");
  message.replace("\n", "\\n");
  title.replace("\\", "\\\\");
  title.replace("\"", "\\\"");

  String jsonPayload =
      "{\"type\":\"note\","
      "\"title\":\"" + title + "\","
      "\"body\":\"" + message + "\"}";

  Serial.println("Sending Pushbullet notification...");

  int httpResponseCode = https.POST(jsonPayload);

  if (httpResponseCode > 0) {
    Serial.print("HTTP Response: ");
    Serial.println(httpResponseCode);

    String response = https.getString();
    Serial.println(response);

    https.end();

    return httpResponseCode >= 200 && httpResponseCode < 300;
  }

  Serial.print("Pushbullet error: ");
  Serial.println(httpResponseCode);

  https.end();

  return false;
}

// =====================================================
// GPS MAP LINK
// =====================================================

String getGoogleMapsLink() {
  if (gpsLocationValid) {
    String mapsLink = "https://maps.google.com/?q=";
    mapsLink += String(currentLatitude, 6);
    mapsLink += ",";
    mapsLink += String(currentLongitude, 6);

    return mapsLink;
  }

  return "GPS location is currently unavailable.";
}

// =====================================================
// FIRE ALERT HANDLER
// =====================================================

void handleFireAlert() {
  unsigned long currentTime = millis();

  if (currentTime - lastFireLocalAlert >= 2000) {
    lastFireLocalAlert = currentTime;

    fireLocalAlert();
  }

  if (currentTime - lastFireNotification >=
      FIRE_NOTIFICATION_COOLDOWN_MS) {

    lastFireNotification = currentTime;

    String message =
        "Fire/flame sensor triggered on the Safety Stick.\n";

    message += getGoogleMapsLink();

    sendPushbulletNotification("FIRE DETECTED", message);
  }
}

// =====================================================
// SOS HANDLER
// =====================================================

void handleSOS() {
  unsigned long currentTime = millis();

  if (currentTime - lastSosHandled < SOS_DEBOUNCE_MS) {
    return;
  }

  lastSosHandled = currentTime;

  Serial.println("SOS BUTTON PRESSED!");

  String message =
      "Emergency SOS alert from the Multi-Sensor Safety Stick.\n";

  message += "Please check on the user immediately.\n\n";
  message += getGoogleMapsLink();

  bool notificationSent =
      sendPushbulletNotification("SOS EMERGENCY", message);

  if (notificationSent) {
    sosConfirmation();
  } else {
    Serial.println("SOS notification could not be sent.");
    
    // Local feedback even if internet/API is unavailable.
    for (int i = 0; i < 3; i++) {
      buzzerOn();
      vibrationOn();
      delay(200);
      buzzerOff();
      vibrationOff();
      delay(100);
    }
  }
}

// =====================================================
// SETUP
// =====================================================

void setup() {
  Serial.begin(115200);

  // Ultrasonic sensor
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  digitalWrite(TRIG_PIN, LOW);

  // Flame sensor
  pinMode(FLAME_PIN, INPUT);

  // SOS button
  pinMode(SOS_BUTTON_PIN, INPUT_PULLUP);

  // Alert devices
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(VIBRATION_PIN, OUTPUT);

  buzzerOff();
  vibrationOff();

  // GPS UART2
  GPS_Serial.begin(
      9600,
      SERIAL_8N1,
      GPS_RX_PIN,
      GPS_TX_PIN
  );

  // SOS interrupt
  attachInterrupt(
      digitalPinToInterrupt(SOS_BUTTON_PIN),
      sosButtonISR,
      FALLING
  );

  // Wi-Fi
  connectWiFi();

  Serial.println();
  Serial.println("=================================");
  Serial.println("Multi-Sensor Safety Stick Started");
  Serial.println("ESP32 Firmware Initialized");
  Serial.println("=================================");
}

// =====================================================
// MAIN LOOP
// =====================================================

void loop() {
  maintainWiFi();

  // Keep GPS data updated.
  updateGPS();

  // Check SOS interrupt flag.
  if (sosInterruptFlag) {
    sosInterruptFlag = false;
    handleSOS();
  }

  // Read sensors periodically.
  if (millis() - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = millis();

    // ---------------- OBSTACLE -----------------------

    float distanceCM = readDistanceCM();

    if (distanceCM > 0 &&
        distanceCM < OBSTACLE_DISTANCE_CM) {

      if (millis() - lastObstacleAlert >= 700) {
        lastObstacleAlert = millis();

        Serial.print("Obstacle distance: ");
        Serial.print(distanceCM);
        Serial.println(" cm");

        obstacleAlert();
      }
    }

    // ---------------- FLAME SENSOR -------------------

    // Project design: LOW means flame detected.
    fireDetected = (digitalRead(FLAME_PIN) == LOW);

    if (fireDetected) {
      handleFireAlert();
    }
  }

  delay(5);
}
