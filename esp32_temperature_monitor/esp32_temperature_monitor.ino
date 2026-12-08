#include <DHTesp.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <esp_random.h>
#include <math.h>

// In Wokwi, leave the receiver URL empty to simulate Wi-Fi with the slide switch.
// On a physical ESP32, set these three values for your own Wi-Fi and dashboard.
constexpr char WIFI_SSID[] = "Wokwi-GUEST";
constexpr char WIFI_PASSWORD[] = "";
constexpr char RECEIVER_URL[] = "";
constexpr bool SERIAL_DEMO = RECEIVER_URL[0] == '\0';

constexpr int SENSOR_PIN = 15;
constexpr int ALERT_LED_PIN = 26;
constexpr int WIFI_LED_PIN = 27;
constexpr int OFFLINE_SWITCH_PIN = 32;
constexpr float ALERT_CELSIUS = 30.0;
constexpr uint32_t SAMPLE_INTERVAL_MS = 2500;
constexpr uint32_t WIFI_RETRY_MS = 8000;
constexpr uint32_t DELIVERY_INTERVAL_MS = 350;
constexpr uint32_t DELIVERY_RETRY_MS = 2000;
constexpr size_t QUEUE_CAPACITY = 24;

struct Reading {
  uint32_t sequence;
  uint32_t uptimeMs;
  float temperature;
  float humidity;
  bool alert;
};

struct Recovery {
  bool active;
  uint32_t startedMs;
  uint32_t delivered;
  uint32_t dropped;
};

bool deliverReading(const Reading& reading);

DHTesp sensor;
Reading pending[QUEUE_CAPACITY];
size_t firstReading = 0;
size_t pendingCount = 0;
uint32_t lastSequence = 0;
uint32_t lastSampleMs = 0;
uint32_t lastWifiAttemptMs = 0;
uint32_t lastDeliveryMs = 0;
uint32_t deliveryIntervalMs = DELIVERY_INTERVAL_MS;
bool wifiAllowed = false;
bool wifiWasConnected = false;
Recovery recovery{};
char deviceId[13];
char bootId[17];

void startWifi(uint32_t now) {
  lastWifiAttemptMs = now;
  WiFi.mode(WIFI_STA);
  if (strcmp(WIFI_SSID, "Wokwi-GUEST") == 0) {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD, 6);
  } else {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
  Serial.println("Wi-Fi connecting...");
}

bool updateWifi(uint32_t now) {
  const bool switchAllowsWifi = digitalRead(OFFLINE_SWITCH_PIN) == HIGH;
  if (switchAllowsWifi != wifiAllowed) {
    wifiAllowed = switchAllowsWifi;
    if (!wifiAllowed) {
      if (!SERIAL_DEMO) {
        WiFi.disconnect(true);
      }
      Serial.println("Wi-Fi switched OFF. Readings will be queued.");
    } else if (!SERIAL_DEMO) {
      startWifi(now);
    }
  }

  const bool connected = wifiAllowed && (SERIAL_DEMO || WiFi.status() == WL_CONNECTED);
  if (connected != wifiWasConnected) {
    digitalWrite(WIFI_LED_PIN, connected ? HIGH : LOW);
    wifiWasConnected = connected;
    if (connected) {
      Serial.printf("Wi-Fi connected. Pending: %u\n", static_cast<unsigned>(pendingCount));
    } else {
      if (!recovery.active) {
        recovery = {true, now, 0, 0};
      }
      Serial.println("Wi-Fi disconnected.");
    }
  }

  if (!SERIAL_DEMO && wifiAllowed && !connected && now - lastWifiAttemptMs >= WIFI_RETRY_MS) {
    startWifi(now);
  }
  return connected;
}

void takeReading(uint32_t now) {
  lastSampleMs = now;
  const TempAndHumidity data = sensor.getTempAndHumidity();
  if (!isfinite(data.temperature) || !isfinite(data.humidity) ||
      data.temperature < -40.0 || data.temperature > 80.0 ||
      data.humidity < 0.0 || data.humidity > 100.0) {
    Serial.println("SENSOR ERROR. Keeping the previous alert state.");
    return;
  }

  const bool alert = data.temperature >= ALERT_CELSIUS;
  digitalWrite(ALERT_LED_PIN, alert ? HIGH : LOW);

  // When the queue is full, make room by removing its oldest sample.
  if (pendingCount == QUEUE_CAPACITY) {
    Serial.printf("QUEUE FULL. Dropped reading #%lu.\n",
                  static_cast<unsigned long>(pending[firstReading].sequence));
    firstReading = (firstReading + 1) % QUEUE_CAPACITY;
    --pendingCount;
    if (recovery.active) {
      ++recovery.dropped;
    }
  }

  const size_t next = (firstReading + pendingCount) % QUEUE_CAPACITY;
  pending[next] = {++lastSequence, now, data.temperature, data.humidity, alert};
  ++pendingCount;
  Serial.printf("READ #%lu | %.1f C | %.1f%% RH | %s | Pending: %u\n",
                static_cast<unsigned long>(lastSequence), data.temperature, data.humidity,
                alert ? "HIGH TEMPERATURE" : "NORMAL", static_cast<unsigned>(pendingCount));
}

bool deliverReading(const Reading& reading) {
  char payload[224];
  snprintf(payload, sizeof(payload),
           "{\"device\":\"%s\",\"boot\":\"%s\",\"sequence\":%lu,\"uptime_ms\":%lu,"
           "\"temperature_c\":%.1f,\"humidity_pct\":%.1f,\"alert\":%s}",
           deviceId, bootId, static_cast<unsigned long>(reading.sequence),
           static_cast<unsigned long>(reading.uptimeMs), reading.temperature, reading.humidity,
           reading.alert ? "true" : "false");

  if (SERIAL_DEMO) {
    Serial.printf("SERIAL DELIVERY %s\n", payload);
    return true;
  }

  WiFiClient client;
  HTTPClient http;
  if (!http.begin(client, RECEIVER_URL)) {
    Serial.println("Could not open receiver URL. Check the configuration.");
    return false;
  }

  http.setConnectTimeout(750);
  http.setTimeout(750);
  http.addHeader("Content-Type", "application/json");
  const int status = http.POST(String(payload));
  http.end();

  if (status >= 200 && status < 300) {
    Serial.printf("HTTP DELIVERY #%lu\n", static_cast<unsigned long>(reading.sequence));
    return true;
  }

  Serial.printf("Receiver status %d. Keeping reading #%lu for retry.\n",
                status, static_cast<unsigned long>(reading.sequence));
  return false;
}

void setup() {
  Serial.begin(115200);
  pinMode(ALERT_LED_PIN, OUTPUT);
  pinMode(WIFI_LED_PIN, OUTPUT);
  pinMode(OFFLINE_SWITCH_PIN, INPUT_PULLUP);
  digitalWrite(ALERT_LED_PIN, LOW);
  digitalWrite(WIFI_LED_PIN, LOW);

  if (!SERIAL_DEMO) {
    WiFi.persistent(false);
  }
  const unsigned long bootPartA = esp_random();
  const unsigned long bootPartB = esp_random();
  snprintf(bootId, sizeof(bootId), "%08lx%08lx", bootPartA, bootPartB);
  snprintf(deviceId, sizeof(deviceId), "%012llx", static_cast<unsigned long long>(ESP.getEfuseMac()));
  sensor.setup(SENSOR_PIN, DHTesp::DHT22);
  lastSampleMs = millis();

  Serial.println("ESP32 Smart Temperature Monitor");
  Serial.printf("Alert threshold: %.1f C | Queue: %u readings\n",
                ALERT_CELSIUS, static_cast<unsigned>(QUEUE_CAPACITY));
  Serial.println(SERIAL_DEMO ? "Destination: serial demo (simulated Wi-Fi)" : "Destination: HTTP dashboard");
  if (digitalRead(OFFLINE_SWITCH_PIN) == LOW) {
    Serial.println("Wi-Fi switch starts OFF.");
  }
}

void loop() {
  const uint32_t now = millis();
  const bool connected = updateWifi(now);

  if (now - lastSampleMs >= SAMPLE_INTERVAL_MS) {
    takeReading(now);
  }

  if (connected && pendingCount > 0 && now - lastDeliveryMs >= deliveryIntervalMs) {
    lastDeliveryMs = now;
    if (deliverReading(pending[firstReading])) {
      firstReading = (firstReading + 1) % QUEUE_CAPACITY;
      --pendingCount;
      if (recovery.active) {
        ++recovery.delivered;
      }
      deliveryIntervalMs = DELIVERY_INTERVAL_MS;
    } else {
      deliveryIntervalMs = DELIVERY_RETRY_MS;
    }
  }

  if (recovery.active && connected && pendingCount == 0) {
    Serial.printf("RECOVERY {\"delivered\":%lu,\"dropped\":%lu,\"elapsed_ms\":%lu}\n",
                  static_cast<unsigned long>(recovery.delivered),
                  static_cast<unsigned long>(recovery.dropped),
                  static_cast<unsigned long>(millis() - recovery.startedMs));
    recovery.active = false;
  }

  delay(10);
}
