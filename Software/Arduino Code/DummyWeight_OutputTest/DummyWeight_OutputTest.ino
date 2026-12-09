// Force sensor -> weight, using measured calibration points
// Circuit: MCP6004 non-inverting stage, sensor from (-) to GND, output -> A0
//   Vout = V+ * (1 + RF / RS)  -> Vout rises roughly linearly with force,
//   so linear interpolation between calibration points works well.

// ---------- ADC settings (ESP32) ----------
// ESP32 has no AREF/analogReference(). analogReadMilliVolts() uses the
// chip's factory ADC calibration and returns millivolts directly.
// With 11 dB attenuation the usable input range is roughly 0.15-3.1 V.
const float ADC_CLIP_V = 3.05;  // readings above this are treated as clipped

// ---------- Calibration table ----------
// Fill in your measured voltages and the weights that produced them.
// Must be in increasing voltage order. First row = no weight on the sensor.

// Circuit Description:
// Voltage Divider used to set OP_Plus to ~3.3(0.2)
// Sensor = Variable Resistor Between Ground and OP_Neg
// Fixed Resistor or Potentiometer between OP_Neg and 
const int NUM_CAL = 5;
const float CAL_VOLTS[NUM_CAL]  = { 0.50, 1.00, 1.80, 2.60, 3.40 };  // <-- your volts
const float CAL_WEIGHT[NUM_CAL] = { 0.0,  100,  250,  500,  1000 };  // <-- your weights
const char* UNITS = "g";

const int NUM_SAMPLES = 32;
const unsigned long PRINT_INTERVAL_MS = 100;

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

void setup() {
  analogReadResolution(12);
  analogSetPinAttenuation(A0, ADC_11db);   // full ~0-3.1 V input range
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) { delay(10); }  // don't hang forever
  delay(500);
  Serial.println(F("Force sensor started"));
}

void loop() {
  float v = readVoltage(A0);
  float w = voltsToWeight(v);

  Serial.print(F("Voltage: "));
  Serial.print(v, 3);
  Serial.print(F(" V   Weight: "));
  Serial.print(w, 1);
  Serial.print(' ');
  Serial.print(UNITS);
  if (v >= ADC_CLIP_V) Serial.print(F("  (CLIPPED)"));
  Serial.println();

  delay(PRINT_INTERVAL_MS);
}

