// DummyWeight_OutputBLETest.ino
// Two force sensors -> weight, sent over Serial AND Bluetooth LE
// Board: Arduino Nano ESP32 (uses the BLE library built into the ESP32 core,
//        no extra library install needed)
// Circuit: two MCP6004 non-inverting stages, each sensor from (-) to GND
//   Sensor 1 output -> A0, Sensor 2 output -> A1
//
// BLE: device name "ForceSensor". Each reading is sent as a 16-byte
// notification: float32 w1, v1, w2, v2 (little-endian).
// The web page (index.html) connects to it.

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>

// ---------- BLE identifiers (must match the web page) ----------
#define DEVICE_NAME  "ForceSensor"
#define SERVICE_UUID "7e1a0001-5c2b-4f7e-9d3a-6b1f2c9e8a10"
#define DATA_UUID    "7e1a0002-5c2b-4f7e-9d3a-6b1f2c9e8a10"

// ---------- ADC settings (ESP32) ----------
const float ADC_CLIP_V = 3.05;  // readings above this are treated as clipped

const char* UNITS = "g";        // <-- same units as the CAL_WEIGHT tables

// ---------- Calibration tables (one per sensor) ----------
// Each sensor needs its own table: no two FSRs respond identically.
// Must be in increasing voltage order. First row = no weight on the sensor.
const int NUM_CAL = 5;

// Sensor 1 (A0)  <-- paste your existing calibration here
const float CAL1_VOLTS[NUM_CAL]  = { 0.643, 0.657, 0.770, 0.932, 1.077 };  // <-- your volts
const float CAL1_WEIGHT[NUM_CAL] = { 0.0,  0.3*62.36, 2.8*62.36,  7.8*62.36,  12.8*62.36};  // <-- your weights

// Sensor 2 (A1)  <-- calibrate this sensor with the same known weights
const float CAL2_VOLTS[NUM_CAL]  = { 0.643, 0.646, 0.783, 0.908, 0.992 };
const float CAL2_WEIGHT[NUM_CAL] = { 0.0,  0.3*62.36, 2.8*62.36,  7.8*62.36,  12.8*62.36};

const uint8_t PIN1 = A0;
const uint8_t PIN2 = A1;

const int NUM_SAMPLES = 32;
const unsigned long PRINT_INTERVAL_MS = 100;   // 10 readings per second

BLECharacteristic* dataChar = nullptr;
volatile bool bleConnected = false;

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* s) override {
    bleConnected = true;
  }
  void onDisconnect(BLEServer* s) override {
    bleConnected = false;
    BLEDevice::startAdvertising();   // let the gateway reconnect
  }
};

float readVoltage(uint8_t pin) {
  long sum = 0;
  for (int i = 0; i < NUM_SAMPLES; i++) sum += analogReadMilliVolts(pin);
  return (sum / (float)NUM_SAMPLES) / 1000.0;
}

// Piecewise-linear interpolation; extrapolates past the ends using the
// nearest segment's slope.
float voltsToWeight(float v, const float* cv, const float* cw) {
  int i = 0;
  if (v <= cv[0]) {
    i = 0;
  } else if (v >= cv[NUM_CAL - 1]) {
    i = NUM_CAL - 2;
  } else {
    while (i < NUM_CAL - 2 && v > cv[i + 1]) i++;
  }
  float w = cw[i] + (v - cv[i]) * (cw[i + 1] - cw[i]) / (cv[i + 1] - cv[i]);
  return (w < 0) ? 0 : w;   // no negative weights
}

void setupBLE() {
  BLEDevice::init(DEVICE_NAME);
  BLEServer* server = BLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());

  BLEService* service = server->createService(SERVICE_UUID);
  dataChar = service->createCharacteristic(
      DATA_UUID,
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  dataChar->addDescriptor(new BLE2902());
  service->start();

  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
}

void printSensor(const char* name, float v, float w) {
  Serial.print(name);
  Serial.print(F(": "));
  Serial.print(v, 3);
  Serial.print(F(" V  "));
  Serial.print(w, 1);
  Serial.print(' ');
  Serial.print(UNITS);
  if (v >= ADC_CLIP_V) Serial.print(F(" (CLIPPED)"));
}

void setup() {
  analogReadResolution(12);
  analogSetPinAttenuation(PIN1, ADC_11db);   // full ~0-3.1 V input range
  analogSetPinAttenuation(PIN2, ADC_11db);

  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) { delay(10); }  // don't wait forever
  delay(500);

  setupBLE();
  Serial.println(F("Force sensors started, advertising as \"" DEVICE_NAME "\""));
}

void loop() {
  float v1 = readVoltage(PIN1);
  float v2 = readVoltage(PIN2);
  float w1 = voltsToWeight(v1, CAL1_VOLTS, CAL1_WEIGHT);
  float w2 = voltsToWeight(v2, CAL2_VOLTS, CAL2_WEIGHT);

  // ---- Serial ----
  printSensor("S1", v1, w1);
  Serial.print(F("   |   "));
  printSensor("S2", v2, w2);
  if (bleConnected) Serial.print(F("   [BLE]"));
  Serial.println();

  // ---- BLE ----
  float packet[4] = { w1, v1, w2, v2 };
  dataChar->setValue((uint8_t*)packet, sizeof(packet));
  if (bleConnected) dataChar->notify();

  delay(PRINT_INTERVAL_MS);
}
