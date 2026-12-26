
#include <WiFi.h>
#include <PubSubClient.h>

#define LDR_PIN 34
#define LED_PIN 2
#define TEST_BUTTON 4

const char* ssid = "Wokwi-GUEST";
const char* password = "";

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

const char* mqtt_topic = "iot-level3/vishnu/light";

WiFiClient espClient;
PubSubClient mqtt(espClient);

// Timers
unsigned long lastSample = 0;
unsigned long lastWiFiAttempt = 0;
unsigned long lastMQTTAttempt = 0;

const unsigned long SAMPLE_INTERVAL = 2000;
const unsigned long WIFI_INTERVAL = 5000;
const unsigned long MQTT_INTERVAL = 3000;

// Offline buffer
struct Reading {
  int light;
  unsigned long sequence;
};

const int BUFFER_SIZE = 20;

Reading bufferData[BUFFER_SIZE];

int head = 0;
int tail = 0;
int count = 0;

unsigned long sequenceNumber = 0;

// Network testing
bool offlineTest = false;

void addToBuffer(int value) {

  if (count == BUFFER_SIZE) {
    head = (head + 1) % BUFFER_SIZE;
    count--;

    Serial.println("Buffer full: oldest reading dropped");
  }

  bufferData[tail].light = value;
  bufferData[tail].sequence = ++sequenceNumber;

  tail = (tail + 1) % BUFFER_SIZE;
  count++;

  Serial.printf("Stored reading. Buffer: %d\n", count);
}

void startWiFi() {

  if (offlineTest) return;

  Serial.println("Starting WiFi connection...");

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password, 6);
}

void reconnectWiFi() {

  if (offlineTest ||
      WiFi.status() == WL_CONNECTED) return;

  if (millis() - lastWiFiAttempt >= WIFI_INTERVAL) {

    lastWiFiAttempt = millis();

    Serial.println("WiFi disconnected. Retrying...");
    WiFi.reconnect();
  }
}

void reconnectMQTT() {

  if (offlineTest ||
      WiFi.status() != WL_CONNECTED ||
      mqtt.connected()) return;

  if (millis() - lastMQTTAttempt >= MQTT_INTERVAL) {

    lastMQTTAttempt = millis();

    String clientId = "ESP32-" +
      String((uint32_t)ESP.getEfuseMac(), HEX);

    Serial.print("MQTT reconnecting... ");

    if (mqtt.connect(clientId.c_str())) {
      Serial.println("Connected!");
    } else {
      Serial.printf("Failed: %d\n", mqtt.state());
    }
  }
}

void publishBuffered() {

  if (!mqtt.connected() || count == 0) return;

  Reading r = bufferData[head];

  char payload[100];

  snprintf(payload, sizeof(payload),
    "{\"sequence\":%lu,\"light\":%d}",
    r.sequence, r.light);

  if (mqtt.publish(mqtt_topic, payload)) {

    Serial.print("MQTT SENT: ");
    Serial.println(payload);

    head = (head + 1) % BUFFER_SIZE;
    count--;

  } else {

    Serial.println("Publish failed. Reading retained.");
  }
}

void checkButton() {

  static bool lastReading = HIGH;
  static bool stableState = HIGH;
  static unsigned long changeTime = 0;

  bool current = digitalRead(TEST_BUTTON);

  if (current != lastReading) {
    changeTime = millis();
    lastReading = current;
  }

  if (millis() - changeTime > 50 &&
      current != stableState) {

    stableState = current;

    if (stableState == LOW) {

      offlineTest = !offlineTest;

      if (offlineTest) {

        Serial.println("TEST: Network OFFLINE");

        mqtt.disconnect();
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);

      } else {

        Serial.println("TEST: Network RESTORING");

        startWiFi();
      }
    }
  }
}

void setup() {

  Serial.begin(115200);

  pinMode(LED_PIN, OUTPUT);
  pinMode(TEST_BUTTON, INPUT_PULLUP);

  mqtt.setServer(mqtt_server, mqtt_port);
  mqtt.setBufferSize(256);

  startWiFi();

  Serial.println("IoT Offline Buffer System Started");
}

void loop() {

  checkButton();

  // Sample sensor
  if (millis() - lastSample >= SAMPLE_INTERVAL) {

    lastSample = millis();

    int lightValue = analogRead(LDR_PIN);

    digitalWrite(LED_PIN,
      lightValue < 2000 ? HIGH : LOW);

    Serial.printf("Light: %d\n", lightValue);

    addToBuffer(lightValue);
  }

  // Reconnect network
  reconnectWiFi();
  reconnectMQTT();

  // Maintain MQTT and transmit buffered data
  if (mqtt.connected()) {

    mqtt.loop();

    publishBuffered();
  }
}
