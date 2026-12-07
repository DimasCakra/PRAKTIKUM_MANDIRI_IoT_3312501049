#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <LedControl.h>
#include "secrets.h"

#define SOUND_PIN 21 // Sesuai kabel ungu (D0 sensor suara -> GPIO22); ubah ke 21 jika pakai pin 21

LedControl lc = LedControl(23, 18, 5, 1); // DIN, CLK, CS, jumlah modul
const char* SSID = "Polibatam TA L10";
const char* PASS = "";
const int PORT = 1883;

const char* TOPIC_SUARA = "polibatam/if316/3312501049/suara"; // ESP32 -> web
const char* TOPIC_LED   = "polibatam/if316/3312501049/led";   // web -> ESP32

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

byte bintang[8] = {
  0b10011001, 0b01011010, 0b00111100, 0b11111111,
  0b11111111, 0b00111100, 0b01011010, 0b10011001
};

volatile int nPulsa = 0;
volatile bool adaSuaraBaru = false;
bool nyalaAktif = false;
bool manual = false; // true = bintang dinyalakan dari web, tidak padam otomatis
int jumlah = 0;
unsigned long tNyala = 0;
unsigned long tCooldown = 0;
const unsigned long LAMA_NYALA = 500;
const unsigned long COOLDOWN_MS = 10000;

void IRAM_ATTR isrSuara() {
  unsigned long sekarang = millis();
  if (sekarang - tCooldown >= COOLDOWN_MS) {
    nPulsa++;
    adaSuaraBaru = true;
    tCooldown = sekarang;
  }
}

void tampilBintang() {
  lc.shutdown(0, false);
  for (int b = 0; b < 8; b++) lc.setRow(0, b, bintang[b]);
  nyalaAktif = true;
}

void padam() {
  lc.clearDisplay(0);
  lc.shutdown(0, true);
  nyalaAktif = false;
}

// Dipanggil OTOMATIS saat ada pesan masuk pada topic yang di-subscribe
void onPesan(char* topic, byte* payload, unsigned int len) {
  String pesan;
  pesan.reserve(len);
  for (unsigned int i = 0; i < len; i++) pesan += (char)payload[i];
  pesan.trim();

  Serial.printf("Perintah masuk [%s]: %s\n", topic, pesan.c_str());
  if (pesan == "STAR") {
    manual = true;
    tampilBintang();
  } else if (pesan == "OFF") {
    manual = false;
    padam();
  }
}

void konekWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;

  WiFi.mode(WIFI_STA);
  WiFi.begin(SSID, PASS);
  Serial.print("Konek WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }

  WiFi.config(WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask(),
              IPAddress(8, 8, 8, 8), IPAddress(1, 1, 1, 1));

  Serial.print("\nIP: ");
  Serial.println(WiFi.localIP());
}

void konekMQTT() {
  while (!mqtt.connected()) {
    konekWiFi();
    String id = "esp32-" + String(random(0xffff), HEX);
    if (mqtt.connect(id.c_str(), MQTT_USER, MQTT_PASS)) {
      mqtt.subscribe(TOPIC_LED);
      Serial.println("MQTT tersambung");
    } else {
      Serial.printf("Gagal MQTT (rc=%d), coba lagi...\n", mqtt.state());
      delay(1000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(SOUND_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(SOUND_PIN), isrSuara, RISING);

  lc.setIntensity(0, 8);
  padam();

  konekWiFi();
  mqtt.setServer(BROKER_IP, PORT);
  mqtt.setBufferSize(512);
  mqtt.setCallback(onPesan);
}

void loop() {
  if (!mqtt.connected()) konekMQTT();
  mqtt.loop();

  int pulsaTerbaru;
  bool pemicuBaru;
  noInterrupts();
  pulsaTerbaru = nPulsa;
  pemicuBaru = adaSuaraBaru;
  adaSuaraBaru = false;
  interrupts();

  if (pemicuBaru && pulsaTerbaru != jumlah) {
    jumlah = pulsaTerbaru;
    tNyala = millis();
    tampilBintang();

    String body = "{\"suara\":true,\"jumlah\":" + String(jumlah) + "}";
    mqtt.publish(TOPIC_SUARA, body.c_str());
    Serial.printf("Publish -> %s\n", body.c_str());
  }

  if (nyalaAktif && !manual && (millis() - tNyala >= LAMA_NYALA)) {
    padam();
  }
}