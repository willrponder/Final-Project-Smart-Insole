// insole_gateway.ino
// Smart insole gateway: polls the insole boards over RS-485 and forwards the
// raw samples over Bluetooth LE to the web page (index.html).
//
// Board: Arduino Nano ESP32 (BLE library built into the ESP32 core).
//
// ---------------- Wiring (MAX485 module) ----------------
//   MAX485 VCC  <- Nano 3V3        (MAX485 is rated for 5 V; 3.3 V is fine for
//   MAX485 GND  <- Nano GND         bench tests. If timeouts/CRC errors appear,
//                                   use a MAX3485/SP3485 module instead.)
//   MAX485 DI   <- Nano TX  (D1)
//   MAX485 RO   -> Nano RX  (D0)
//   MAX485 DE + RE (jumpered together) <- Nano D2
//   MAX485 A/B  -> insole bus A/B (J5 pin 4 / pin 5)
//   Nano GND    -> insole bus GND (J5 pin 3)      <-- required
//
// ---------------- RS-485 protocol (matches rs485_link.h) ----------------
//   Poll:     AA 55 | addr | 01 | ack_seq u32 LE | crc16 LE
//             ack_seq = next sample the gateway still needs (FFFFFFFF = none
//             yet). The node keeps unacknowledged samples and resends them,
//             so a reply lost on the bus costs a delay, not data.
//   Response: AA 55 | addr | 81 | N | first_seq u32 LE |
//             N x { ppg u24 LE, pressure u16 LE } | crc16 LE
//   CRC-16/CCITT-FALSE over everything after the sync bytes.
//
// ---------------- BLE messages (little-endian) ----------------
//   Samples (type 0x01): 01 | node | N | first_seq u32 | N x { ppg u24, pressure u16 }
//     pressure 0xFFFF = that ADC conversion failed.
//     Split into several notifications if the BLE packet size (MTU) is small.
//   Status  (type 0x02), once per second per node:
//     02 | node | online | timeouts u16 | crc_errors u16 | lost u16 | bad u16
//
// USB serial monitor (115200): one summary line per node per second.

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>

// ---------- BLE identifiers (must match index.html) ----------
#define DEVICE_NAME  "InsoleGateway"
#define SERVICE_UUID "7e1a0001-5c2b-4f7e-9d3a-6b1f2c9e8a10"
#define DATA_UUID    "7e1a0002-5c2b-4f7e-9d3a-6b1f2c9e8a10"

// ---------- RS-485 configuration ----------
#define RS485_PORT Serial0              // Nano ESP32 hardware UART on D0/D1
const uint32_t RS485_BAUD = 115200;     // must match the MSPM0 UART (SysConfig)
const uint8_t  DIR_PIN    = D2;         // MAX485 DE + RE

const uint8_t  NODES[]   = {1, 2, 3};         // e.g. {1, 2, 3} once more boards are on
const uint8_t  NUM_NODES = sizeof(NODES) / sizeof(NODES[0]);

const uint32_t POLL_PERIOD_MS      = 100;  // nodes buffer 640 ms; keep well under
const uint32_t RESPONSE_TIMEOUT_MS = 80;   // max packet is ~15 ms on the wire, plus node latency

const bool PRINT_SAMPLES = false;  // true = also print every sample as CSV on USB

// ---------- protocol constants ----------
const uint8_t SYNC0 = 0xAA, SYNC1 = 0x55;
const uint8_t CMD_READ_SAMPLES = 0x01, RSP_SAMPLES = 0x81;
const uint8_t MAX_SAMPLES = 32;
const uint32_t ACK_NONE = 0xFFFFFFFFUL;
const uint8_t BLE_MSG_SAMPLES = 0x01, BLE_MSG_STATUS = 0x02;

struct NodeStats {
  uint32_t packets, samples, timeouts, crcErrors, badFrames, lostSamples;
  uint32_t resyncs;   // node restarted (its sequence numbers went backwards)
  uint32_t nextSeq;
  uint32_t lastOkMs;
  bool     haveSeq;
};
NodeStats stats[NUM_NODES];

uint8_t payload[MAX_SAMPLES * 5];

// =====================================================================
// BLE
// =====================================================================
BLEServer*         bleServer = nullptr;
BLECharacteristic* dataChar  = nullptr;
volatile bool      bleConnected = false;

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* s) override {
    bleConnected = true;
  }
  void onDisconnect(BLEServer* s) override {
    bleConnected = false;
    BLEDevice::startAdvertising();   // let the page reconnect
  }
};

void setupBLE() {
  BLEDevice::init(DEVICE_NAME);
  BLEDevice::setMTU(247);            // ask for big packets: one batch per notify
  bleServer = BLEDevice::createServer();
  bleServer->setCallbacks(new ServerCallbacks());

  BLEService* service = bleServer->createService(SERVICE_UUID);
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

// Largest notification the connected browser accepts (MTU minus 3).
uint16_t bleMaxPayload() {
  uint16_t mtu = bleServer->getPeerMTU(bleServer->getConnId());
  if (mtu < 23) mtu = 23;            // BLE minimum
  return mtu - 3;
}

void bleSendSamples(uint8_t addr, uint32_t firstSeq,
                    const uint8_t* samples, uint8_t count) {
  if (!bleConnected || count == 0) return;

  uint8_t perMsg = (uint8_t)((bleMaxPayload() - 7) / 5);
  if (perMsg < 1) perMsg = 1;
  if (perMsg > MAX_SAMPLES) perMsg = MAX_SAMPLES;

  uint8_t buf[7 + MAX_SAMPLES * 5];
  for (uint8_t off = 0; off < count; off += perMsg) {
    uint8_t n = (uint8_t)min<int>(perMsg, count - off);
    uint32_t seq = firstSeq + off;
    buf[0] = BLE_MSG_SAMPLES;
    buf[1] = addr;
    buf[2] = n;
    buf[3] = (uint8_t)seq;         buf[4] = (uint8_t)(seq >> 8);
    buf[5] = (uint8_t)(seq >> 16); buf[6] = (uint8_t)(seq >> 24);
    memcpy(&buf[7], &samples[off * 5], n * 5);
    dataChar->setValue(buf, 7 + n * 5);
    dataChar->notify();
  }
}

static void put16(uint8_t* p, uint32_t v) {
  if (v > 0xFFFF) v = 0xFFFF;        // saturate counters
  p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}

void bleSendStatus(uint8_t idx) {
  if (!bleConnected) return;
  const NodeStats& s = stats[idx];
  uint8_t buf[11];
  buf[0] = BLE_MSG_STATUS;
  buf[1] = NODES[idx];
  buf[2] = (s.packets > 0 && millis() - s.lastOkMs < 1000) ? 1 : 0;
  put16(&buf[3], s.timeouts);
  put16(&buf[5], s.crcErrors);
  put16(&buf[7], s.lostSamples);
  put16(&buf[9], s.badFrames);
  dataChar->setValue(buf, sizeof(buf));
  dataChar->notify();
}

// =====================================================================
// RS-485 bus master
// =====================================================================
uint16_t crc16Update(uint16_t crc, uint8_t b) {
  crc ^= (uint16_t)b << 8;
  for (uint8_t i = 0; i < 8; i++) {
    crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

// Wait for one byte until the deadline. Returns false on timeout.
bool readByte(uint8_t& b, uint32_t deadline) {
  while (!RS485_PORT.available()) {
    if ((int32_t)(millis() - deadline) >= 0) return false;
  }
  b = (uint8_t)RS485_PORT.read();
  return true;
}

void sendPoll(uint8_t addr, uint32_t ack) {
  uint8_t frame[10] = {SYNC0, SYNC1, addr, CMD_READ_SAMPLES,
                       (uint8_t)ack, (uint8_t)(ack >> 8),
                       (uint8_t)(ack >> 16), (uint8_t)(ack >> 24), 0, 0};
  uint16_t crc = 0xFFFF;
  for (uint8_t i = 2; i < 8; i++) crc = crc16Update(crc, frame[i]);
  frame[8] = (uint8_t)crc;
  frame[9] = (uint8_t)(crc >> 8);

  while (RS485_PORT.available()) RS485_PORT.read();  // drop stale bytes

  digitalWrite(DIR_PIN, HIGH);        // transmit
  RS485_PORT.write(frame, sizeof(frame));
  RS485_PORT.flush();                 // wait for the UART to finish
  delayMicroseconds(100);             // margin: about one byte time
  digitalWrite(DIR_PIN, LOW);         // back to receive for the reply
}

// Polls one node. Returns true if a valid response was received.
bool pollNode(uint8_t idx) {
  uint8_t addr = NODES[idx];
  NodeStats& s = stats[idx];
  sendPoll(addr, s.haveSeq ? s.nextSeq : ACK_NONE);

  uint32_t deadline = millis() + RESPONSE_TIMEOUT_MS;
  uint8_t b;

  // Hunt for AA 55 (skips any line noise from the bus turnaround).
  bool synced = false;
  uint8_t prev = 0;
  while (!synced) {
    if (!readByte(b, deadline)) { s.timeouts++; return false; }
    synced = (prev == SYNC0 && b == SYNC1);
    prev = b;
  }

  uint16_t crc = 0xFFFF;
  uint8_t hdr[7];  // addr, type, count, seq[4]
  for (uint8_t i = 0; i < 7; i++) {
    if (!readByte(hdr[i], deadline)) { s.timeouts++; return false; }
    crc = crc16Update(crc, hdr[i]);
  }
  uint8_t count = hdr[2];
  if (hdr[0] != addr || hdr[1] != RSP_SAMPLES || count > MAX_SAMPLES) {
    s.badFrames++;
    return false;
  }
  uint32_t firstSeq = (uint32_t)hdr[3] | ((uint32_t)hdr[4] << 8) |
                      ((uint32_t)hdr[5] << 16) | ((uint32_t)hdr[6] << 24);

  uint16_t len = (uint16_t)count * 5;
  for (uint16_t i = 0; i < len; i++) {
    if (!readByte(payload[i], deadline)) { s.timeouts++; return false; }
    crc = crc16Update(crc, payload[i]);
  }

  uint8_t c0, c1;
  if (!readByte(c0, deadline) || !readByte(c1, deadline)) { s.timeouts++; return false; }
  if ((uint16_t)(c0 | (c1 << 8)) != crc) { s.crcErrors++; return false; }

  // Valid packet. Work out which of its samples are new to us.
  uint8_t skip = 0;
  if (s.haveSeq && firstSeq != s.nextSeq) {
    uint32_t behind = s.nextSeq - firstSeq;   // > 0: node sent older samples
    if (behind < 0x80000000UL) {
      if (behind <= count) {
        skip = (uint8_t)behind;               // overlap: already have these
      } else {
        s.resyncs++;                          // node restarted; start over
      }
    } else {
      s.lostSamples += firstSeq - s.nextSeq;  // node's buffer overflowed
    }
  }
  // Everything before firstSeq + count is now delivered (or gone for good).
  s.nextSeq = firstSeq + count;
  s.haveSeq = true;
  s.packets++;
  s.samples += count - skip;
  s.lastOkMs = millis();

  uint8_t newCount = count - skip;
  uint32_t newFirst = firstSeq + skip;
  const uint8_t* newData = &payload[skip * 5];

  bleSendSamples(addr, newFirst, newData, newCount);

  if (PRINT_SAMPLES) {
    for (uint8_t i = 0; i < newCount; i++) {
      const uint8_t* p = &newData[i * 5];
      uint32_t ppg = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
      uint16_t pressure = (uint16_t)(p[3] | (p[4] << 8));
      Serial.print(addr);          Serial.print(',');
      Serial.print(newFirst + i);  Serial.print(',');
      Serial.print(ppg);           Serial.print(',');
      if (pressure == 0xFFFF) Serial.println(-1); else Serial.println(pressure);
    }
  }
  return true;
}

void printSummary() {
  for (uint8_t i = 0; i < NUM_NODES; i++) {
    const NodeStats& s = stats[i];
    Serial.print(F("# node "));     Serial.print(NODES[i]);
    Serial.print(F(" packets="));   Serial.print(s.packets);
    Serial.print(F(" samples="));   Serial.print(s.samples);
    Serial.print(F(" timeouts="));  Serial.print(s.timeouts);
    Serial.print(F(" crc_err="));   Serial.print(s.crcErrors);
    Serial.print(F(" bad="));       Serial.print(s.badFrames);
    Serial.print(F(" lost="));      Serial.print(s.lostSamples);
    Serial.print(F(" resyncs="));   Serial.print(s.resyncs);
    if (bleConnected) Serial.print(F("  [BLE]"));
    Serial.println();
  }
}

// =====================================================================
void setup() {
  pinMode(DIR_PIN, OUTPUT);
  digitalWrite(DIR_PIN, LOW);         // receive by default

  Serial.begin(115200);               // USB serial monitor
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) { delay(10); }  // don't wait forever

  RS485_PORT.begin(RS485_BAUD);
  setupBLE();
  Serial.println(F("Insole gateway started, advertising as \"" DEVICE_NAME "\""));
}

void loop() {
  static uint32_t lastPoll = 0, lastSummary = 0;

  if (millis() - lastPoll >= POLL_PERIOD_MS) {
    lastPoll += POLL_PERIOD_MS;
    if (millis() - lastPoll >= POLL_PERIOD_MS) lastPoll = millis();  // fell behind
    for (uint8_t i = 0; i < NUM_NODES; i++) {
      pollNode(i);
    }
  }

  if (millis() - lastSummary >= 1000) {
    lastSummary = millis();
    printSummary();
    for (uint8_t i = 0; i < NUM_NODES; i++) bleSendStatus(i);
  }
}
