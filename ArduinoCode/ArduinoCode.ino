/*  HOW TO SET UP - REPLACE THESE VALUES WITH YOUR OWN:
 *
 *  1. WIFI_SSID / WIFI_PASS  -> your 2.4 GHz WiFi name and password.
 *     (ESP32 does not support 5 GHz networks.)
 *
 *  2. SUPABASE_URL -> your Supabase project endpoint, e.g.
 *     "https://<your-project-ref>.supabase.co/rest/v1/measurements"
 *     (Project Settings -> API -> URL, then append the table path).
 *
 *  3. SUPABASE_KEY -> your Supabase ANON (public) key.
 *     NOT the service_role key. Make sure Row Level Security is
 *     enabled on the table.
 *
 *  4. BIN_ID -> the ID of the bin row you created in your
 *     Supabase table.
 *
 *  5. Sensor config below (calibration_factor, max_distance,
 *     min_distance, max_weight) -> adjust to your own bin
 *     dimensions and load cell. calibration_factor is obtained
 *     by calibrating the scale with a known weight.
 * ============================================================
 */


#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "HX711.h"

// WiFi credentials
const char* WIFI_SSID    = "Insert  YOUR SSID";
const char* WIFI_PASS    = "Insert YOUR PASSWORD";
const char* SUPABASE_URL = "Paste YOUR Supabase URL";
const char* SUPABASE_KEY = "Paste YOUR Supabase KEY";
const char* BIN_ID       = "YOUR BIN ID YOU'VE set in supabase";

// Pin definitions
#define LOADCELL_DOUT_PIN 4
#define LOADCELL_SCK_PIN  5
#define TRIGGER_PIN       6
#define ECHO_PIN          7
#define OLED_SDA          8
#define OLED_SCL          9
#define GPS_RX_PIN        20
#define GPS_TX_PIN        21

// Sensor config
// this should/can be adjusted according to your bin dimensions
float calibration_factor = -100;
float max_distance = 15.0;
float min_distance = 1.5;
float max_weight   = 500.0;

// OLED
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// HX711
HX711 scale(LOADCELL_DOUT_PIN, LOADCELL_SCK_PIN);

// GPS
HardwareSerial gpsSerial(1);
float gps_lat   = 0.0;
float gps_lng   = 0.0;
bool  gps_valid = false;

// Sensor readings
float current_weight    = 0.0;
float current_distance  = 0.0;
float average_fillness  = 0.0;

// Timing
unsigned long lastSendTime = 0;
const unsigned long SEND_INTERVAL = 5000;

// GPS conversion
float convertToDecimal(String raw, String dir) {
  float raw_f   = raw.toFloat();
  int degrees   = (int)(raw_f / 100);
  float minutes = raw_f - (degrees * 100);
  float decimal = degrees + (minutes / 60.0);
  if (dir == "S" || dir == "W") decimal = -decimal;
  return decimal;
}

void readGPS() {
  while (gpsSerial.available()) {
    String line = gpsSerial.readStringUntil('\n');
    if (line.startsWith("$GNGGA")) {
      int commas[15];
      int count = 0;
      for (int i = 0; i < line.length() && count < 15; i++) {
        if (line.charAt(i) == ',') commas[count++] = i;
      }
      if (count >= 5) {
        String lat  = line.substring(commas[1] + 1, commas[2]);
        String latD = line.substring(commas[2] + 1, commas[3]);
        String lng  = line.substring(commas[3] + 1, commas[4]);
        String lngD = line.substring(commas[4] + 1, commas[5]);
        String fix  = line.substring(commas[5] + 1, commas[6]);
        if (fix.toInt() == 1) {
          gps_lat   = convertToDecimal(lat, latD);
          gps_lng   = convertToDecimal(lng, lngD);
          gps_valid = true;
        }
      }
    }
  }
}

float measureDistance() {
  digitalWrite(TRIGGER_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIGGER_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIGGER_PIN, LOW);
  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  float distance = duration * 0.034 / 2;
  if (distance == 0 || distance > 400) return max_distance;
  return distance;
}

void updateDisplay() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(30, 0);
  display.println("SMART BIN");
  display.setTextSize(2);
  display.setCursor(35, 10);
  display.print((int)average_fillness);
  display.println("%");
  drawProgressBar(8, 26, 112, 4, average_fillness);
  display.display();
}

void drawProgressBar(int x, int y, int width, int height, float percentage) {
  display.drawRect(x, y, width, height, SSD1306_WHITE);
  int filledWidth = (width - 2) * (percentage / 100.0);
  display.fillRect(x + 1, y + 1, filledWidth, height - 2, SSD1306_WHITE);
}

void sendToSupabase(float weight, float distance, float fullness, float lat, float lng) {
  if (WiFi.status() != WL_CONNECTED) return;

  delay(100);
  
  WiFiClientSecure client;
  client.setInsecure();
  
  HTTPClient http;
  http.begin(client, SUPABASE_URL);
  http.setTimeout(15000);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("apikey", SUPABASE_KEY);
  http.addHeader("Authorization", String("Bearer ") + SUPABASE_KEY);
  http.addHeader("Prefer", "return=minimal");

  StaticJsonDocument<512> doc;
  doc["bin_id"]      = BIN_ID;
  doc["latitude"]    = lat;
  doc["longitude"]   = lng;
  doc["weight_g"]    = weight;
  doc["distance_cm"] = distance;
  doc["fullness"]    = fullness;

  String body;
  serializeJson(doc, body);
  
  Serial.println("Sending: " + body);

  int httpCode = http.POST(body);
  Serial.printf("Supabase response: %d\n", httpCode);
  
  if (httpCode < 0) {
    Serial.println(http.errorToString(httpCode));
  }
  
  http.end();
  delay(100);
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  // GPS
  gpsSerial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);

  // I2C for OLED
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED failed");
    while (1);
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Smart Bin Init...");
  display.display();
  delay(2000);

  // HX711
  scale.set_scale(calibration_factor);
  if (scale.is_ready()) {
    scale.tare();
  } else {
    Serial.println("HX711 not found, skipping tare");
  }

  // Ultrasonic
  pinMode(TRIGGER_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  // WiFi
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(1000);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected!");

  // TEST - remove after debugging
  WiFiClientSecure testClient;
  testClient.setInsecure();
  HTTPClient testHttp;
  testHttp.begin(testClient, "https://www.google.com");
  int testCode = testHttp.GET();
  Serial.printf("Google test: %d\n", testCode);
  testHttp.end();

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("WiFi Connected!");
  display.display();
  delay(1000);
}

void loop() {
  // Reconnect WiFi if dropped
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi lost, reconnecting...");
    WiFi.disconnect();
    delay(1000);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    delay(5000);
  }

  // Read GPS
  readGPS();

  // Read sensors
  current_weight = scale.get_units(10);
  if (current_weight < 0) current_weight = 0;
  current_distance = measureDistance();

  // Calculate fillness
  float weight_fillness = (current_weight / max_weight) * 100.0;
  if (weight_fillness > 100) weight_fillness = 100;

  float distance_fillness = ((max_distance - current_distance) / (max_distance - min_distance)) * 100.0;
  if (distance_fillness < 0) distance_fillness = 0;
  if (distance_fillness > 100) distance_fillness = 100;

  average_fillness = (weight_fillness + distance_fillness) / 2.0;

  // Update display
  updateDisplay();

  // Send to Supabase every 5 seconds
  unsigned long now = millis();
  if (now - lastSendTime >= SEND_INTERVAL) {
    lastSendTime = now;

    float final_lat = gps_valid ? gps_lat : 38.7169; // this is an example of a fall back location, it can be changed to your liking
    float final_lng = gps_valid ? gps_lng : -9.1399;

    Serial.printf("Weight: %.2fg | Distance: %.2fcm | Fullness: %.2f%% | Lat: %.6f | Lng: %.6f | GPS: %s\n",
      current_weight, current_distance, average_fillness, final_lat, final_lng, gps_valid ? "OK" : "No fix");

    sendToSupabase(current_weight, current_distance, average_fillness, final_lat, final_lng);
  }

  delay(500);
}
