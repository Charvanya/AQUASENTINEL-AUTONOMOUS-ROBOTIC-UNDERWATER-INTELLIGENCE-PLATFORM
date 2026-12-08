#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>

// ============================================================
// ESP32 DEV MODULE - SMART WATER QUALITY MONITOR
// Sends pH, turbidity and temperature to Flask over Wi-Fi.
// ============================================================

// ---------- Wi-Fi ----------
const char* WIFI_SSID = "S24 Ultra";
const char* WIFI_PASSWORD = "66666666";

// Replace 192.168.1.100 with the IPv4 address of the laptop
// running Flask. Do NOT use 127.0.0.1 here.
const char* FLASK_URL = "http://10.256.189.239:5000/api/sensor-data";

// ---------- Sensor pins ----------
#define PH_SENSOR_PIN        34
#define TURBIDITY_SENSOR_PIN 36
#define ONE_WIRE_BUS          5

// ---------- pH calibration ----------
float calibration_value = 21.34 + 1.5;

unsigned long int avgval;
int buffer_arr[10];
int temp_sort;
float ph_act;

// ---------- Turbidity ----------
int turbidity_raw;

// ---------- Temperature ----------
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature temperatureSensor(&oneWire);

unsigned long lastSend = 0;
const unsigned long SEND_INTERVAL = 1000;

void connectWiFi()
{
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  Serial.print("Connecting to Wi-Fi");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();

  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Wi-Fi connected");
    Serial.print("ESP32 IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Wi-Fi connection failed");
  }
}

float readPH()
{
  for (int i = 0; i < 10; i++) {
    buffer_arr[i] = analogRead(PH_SENSOR_PIN);
    delay(20);
  }

  // Sort readings.
  for (int i = 0; i < 9; i++) {
    for (int j = i + 1; j < 10; j++) {
      if (buffer_arr[i] > buffer_arr[j]) {
        temp_sort = buffer_arr[i];
        buffer_arr[i] = buffer_arr[j];
        buffer_arr[j] = temp_sort;
      }
    }
  }

  // Average middle 6 readings.
  avgval = 0;
  for (int i = 2; i < 8; i++) {
    avgval += buffer_arr[i];
  }

  float volt = (float)avgval * 3.3 / 4095.0 / 6.0;

  // Same formula as the supplied ESP32 program.
  ph_act = -5.70 * volt + calibration_value;

  return ph_act;
}

float readTemperature()
{
  temperatureSensor.requestTemperatures();

  float temperature = temperatureSensor.getTempCByIndex(0);

  if (temperature == DEVICE_DISCONNECTED_C) {
    return NAN;
  }

  return temperature;
}

void sendToFlask(float ph, int turbidity, float temperature)
{
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi not connected. Data not sent.");
    return;
  }

  HTTPClient http;
  http.begin(FLASK_URL);
  http.addHeader("Content-Type", "application/json");

  String json = "{";
  json += "\"ph\":" + String(ph, 2) + ",";
  json += "\"turbidity\":" + String(turbidity) + ",";
  json += "\"temperature\":" + String(temperature, 2);
  json += "}";

  Serial.println("Sending:");
  Serial.println(json);

  int httpCode = http.POST(json);

  Serial.print("HTTP response: ");
  Serial.println(httpCode);

  if (httpCode > 0) {
    String response = http.getString();
    Serial.println("Flask response:");
    Serial.println(response);
  } else {
    Serial.print("HTTP error: ");
    Serial.println(http.errorToString(httpCode));
  }

  http.end();
}

void setup()
{
  Wire.begin();
  Serial.begin(115200);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  pinMode(PH_SENSOR_PIN, INPUT);
  pinMode(TURBIDITY_SENSOR_PIN, INPUT);

  temperatureSensor.begin();

  Serial.println();
  Serial.println("========================================");
  Serial.println("ESP32 Smart Water Quality Monitor");
  Serial.println("pH + Turbidity + DS18B20");
  Serial.println("========================================");

  connectWiFi();
}

void loop()
{
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
  }

  float ph = readPH();
  turbidity_raw = analogRead(TURBIDITY_SENSOR_PIN);
  float temperature = readTemperature();

  Serial.print("pH: ");
  Serial.print(ph, 2);
  Serial.print(" | Turbidity ADC: ");
  Serial.print(turbidity_raw);
  Serial.print(" | Temperature: ");
  Serial.println(temperature, 2);

  if (millis() - lastSend >= SEND_INTERVAL) {
    lastSend = millis();

    if (!isnan(temperature)) {
      sendToFlask(ph, turbidity_raw, temperature);
    } else {
      Serial.println("Temperature sensor disconnected. Data not sent.");
    }
  }

  delay(100);
}
