// Force sensor -> weight, sent over Serial AND Bluetooth LE
// Board: Arduino Nano ESP32 (uses the BLE library built into the ESP32 core,
//        no extra library install needed)
// Circuit: MCP6004 non-inverting stage, sensor from (-) to GND, output -> A0
//
// BLE: device name "ForceSensor". Each reading is sent as an 8-byte
// notification: float32 weight, float32 voltage (little-endian).
// The web page (force_sensor_dashboard.html) connects to it.

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>

// ---------- BLE identifiers (must match the web page) ----------
#define DEVICE_NAME  "ForceSensor"
#define SERVICE_UUID "7e1a0001-5c2b-4f7e-9d3a-6b1f2c9e8a10"
#define DATA_UUID    "7e1a0002-5c2b-4f7e-9d3a-6b1f2c9e8a10"

// ---------- ADC settings (ESP32) ----------
const float ADC_CLIP_V = 3.05;  // readings above this are treated as clipped

// ---------- Calibration table ----------
// Fill in your measured voltages and the weights that produced them.
// Must be in increasing voltage order. First row = no weight on the sensor.
const int NUM_CAL = 5;
const float CAL_VOLTS[NUM_CAL]  = { 0.653, 0.655, 0.745, 0.935, 1.142 };  // <-- your volts
const float CAL_WEIGHT[NUM_CAL] = { 0.0,  0.3*62.36, 2.8*62.36,  7.8*62.36,  12.8*62.36};  // <-- your weights
const char* UNITS = "kPa";

const int NUM_SAMPLES = 32;
const unsigned long PRINT_INTERVAL_MS = 100;   // 10 readings per second

BLECharacteristic* dataChar = nullptr;
volatile bool bleConnected = false;

class ServerCallbac
NEW SKETCH
ks : public BLEServerCallbacks {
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
float voltsToWeight(float v) {
  int i = 0;
  if (v <= CAL_VOLTS[0]) {
    i = 0;
  } else if (v >= CAL_VOLTS[NUM_CAL - 1]) {
    i = NUM_CAL - 2;
  } else {
    while (i < NUM_CAL - 2 && v > CAL_VOLTS[i + 1]) i++;
  }
  float v0 = CAL_VOLTS[i],  v1 = CAL_VOLTS[i + 1];
  float w0 = CAL_WEIGHT[i], w1 = CAL_WEIGHT[i + 1];
  float w = w0 + (v - v0) * (w1 - w0) / (v1 - v0);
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

void setup() {
  analogReadResolution(12);
  analogSetPinAttenuation(A0, ADC_11db);   // full ~0-3.1 V input range

  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) { delay(10); }  // don't wait forever
  delay(500);

  setupBLE();
  Serial.println(F("Force sensor started, advertising as \"" DEVICE_NAME "\""));
}

void loop() {
  float v = readVoltage(A0);
  float w = voltsToWeight(v);

  // ---- Serial ----
  Serial.print(F("Voltage: "));
  Serial.print(v, 3);
  Serial.print(F(" V   Weight: "));
  Serial.print(w, 1);
  Serial.print(' ');
  Serial.print(UNITS);
  if (v >= ADC_CLIP_V) Serial.print(F("  (CLIPPED)"));
  Serial.print(bleConnected ? F("   [BLE connected]") : F(""));
  Serial.println();

  // ---- BLE ----
  float packet[2] = { w, v };
  dataChar->setValue((uint8_t*)packet, sizeof(packet));
  if (bleConnected) dataChar->notify();

  delay(PRINT_INTERVAL_MS);
}
