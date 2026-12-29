// BatterWatch: offline-tolerant fermentation monitor (ESP32)
#include <WiFi.h>
#include <PubSubClient.h>
#include <DHTesp.h>

#include "secrets.h"                      // Wi-Fi, broker and topic (not in Git)

const int DHT_PIN = 15, TRIG = 5, ECHO = 18, LED = 2, BUZZ = 4, BTN = 19;
const float EMPTY_CM = 20.0;                // sensor to bottom of empty vessel
const float READY_RISE = 60.0;              // % rise that counts as ready
const unsigned long SAMPLE_MS = 5000;       // use 60000 for a real batch

struct Reading { uint32_t seq, ms; float temp, hum, rise; };
const int CAP = 720;                        // 12 h at one reading a minute
Reading buf[CAP];
int head = 0, count = 0;
uint32_t nextSeq = 1, bootId;

WiFiClient net;
PubSubClient mqtt(net);
DHTesp dht;

float startHeight = -1;
bool outage = false, ready = false;
unsigned long lastSample = 0, lastTry = 0, backoff = 1000, sentAt = 0;
uint32_t inFlight = 0;                      // seq waiting for an ack
bool lastBtn = HIGH;
unsigned long lastBtnMs = 0;

float distanceCm() {
  digitalWrite(TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  unsigned long us = pulseIn(ECHO, HIGH, 30000);
  return us ? us / 58.0 : -1;
}

void takeReading() {
  TempAndHumidity th = dht.getTempAndHumidity();
  float d = distanceCm();
  if (isnan(th.temperature) || d <= 0 || d >= EMPTY_CM) {
    Serial.println("Bad reading, skipped");
    return;
  }
  float height = EMPTY_CM - d;
  if (startHeight < 0) startHeight = height;
  float rise = (height - startHeight) / startHeight * 100.0;

  if (count == CAP) { head = (head + 1) % CAP; count--; }  // drop oldest
  buf[(head + count) % CAP] = { nextSeq++, millis(), th.temperature, th.humidity, rise };
  count++;
  Serial.printf("Sampled: %.1f C, rise %.0f%%, queued %d\n", th.temperature, rise, count);

  if (!ready && rise >= READY_RISE) {       // local alert works offline too
    ready = true;
    digitalWrite(LED, HIGH);
    tone(BUZZ, 2000, 1000);
    Serial.println("BATTER READY");
  }
}

// A record leaves the queue only after the receiver confirms it saved it
void onAck(char* topic, byte* payload, unsigned int len) {
  char msg[32] = {0};
  memcpy(msg, payload, min(len, 31u));
  unsigned long boot, seq;
  if (sscanf(msg, "%lu:%lu", &boot, &seq) == 2 && boot == bootId &&
      count > 0 && seq == buf[head].seq) {
    head = (head + 1) % CAP;
    count--;
    inFlight = 0;
    Serial.printf("Ack %lu, queued %d\n", seq, count);
  }
}

void keepConnected() {
  if (outage || mqtt.connected()) return;
  if (millis() - lastTry < backoff) return;
  lastTry = millis();
  inFlight = 0;
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Connecting Wi-Fi...");
    WiFi.disconnect();
    WiFi.begin(SSID, PASS);
    backoff = min(max(backoff * 2, 5000UL), 30000UL);
    return;
  }
  String id = "bw-" + String(bootId);
  if (mqtt.connect(id.c_str())) {
    mqtt.subscribe(BASE "/ack");
    backoff = 1000;
    Serial.println("MQTT connected");
  } else {
    backoff = min(backoff * 2, 30000UL);
    Serial.printf("MQTT failed, retry in %lu s\n", backoff / 1000);
  }
}

void sendOldest() {
  if (!mqtt.connected() || count == 0) return;
  if (inFlight && millis() - sentAt < 3000) return;
  Reading &r = buf[head];
  char json[200];
  snprintf(json, sizeof(json),
    "{\"boot\":%lu,\"seq\":%lu,\"age\":%lu,\"temp\":%.1f,\"hum\":%.1f,\"rise\":%.1f}",
    (unsigned long)bootId, (unsigned long)r.seq, (millis() - r.ms) / 1000,
    r.temp, r.hum, r.rise);
  if (mqtt.publish(BASE "/data", json)) { inFlight = r.seq; sentAt = millis(); }
}

void checkButton() {                        // simulates a network outage
  bool b = digitalRead(BTN);
  if (b != lastBtn && millis() - lastBtnMs > 50) {
    lastBtnMs = millis();
    lastBtn = b;
    if (b == LOW) {
      outage = !outage;
      if (outage) { mqtt.disconnect(); WiFi.disconnect(); }
      else { backoff = 1000; }
      Serial.println(outage ? "--- OUTAGE ON ---" : "--- OUTAGE OFF ---");
    }
  }
}

void setup() {
  Serial.begin(115200);
  setCpuFrequencyMhz(80);                   // lower power, still enough for Wi-Fi
  enableLoopWDT();                          // reboot if loop() hangs
  pinMode(TRIG, OUTPUT); pinMode(ECHO, INPUT);
  pinMode(LED, OUTPUT);  pinMode(BTN, INPUT_PULLUP);
  dht.setup(DHT_PIN, DHTesp::DHT22);
  bootId = esp_random();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);                      // radio naps between beacons
  WiFi.begin(SSID, PASS);
  lastTry = millis();
  backoff = 5000;
  mqtt.setServer(BROKER, 1883);
  mqtt.setCallback(onAck);
  mqtt.setSocketTimeout(3);
}

void loop() {
  checkButton();
  keepConnected();
  mqtt.loop();
  if (millis() - lastSample >= SAMPLE_MS) { lastSample = millis(); takeReading(); }
  sendOldest();
}
