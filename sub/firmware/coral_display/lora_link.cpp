#include "lora_link.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

namespace {
// The module keeps its own configuration (factory default: 433 MHz, UART 9600 8N1,
// 2.4 kbps on air, maximum power).
constexpr int PIN_E32_TXD = 35;  // ESP32 RX, input-only pin
constexpr int PIN_E32_RXD = 2;   // ESP32 TX
constexpr int PIN_E32_AUX = 34;  // HIGH = module idle
constexpr int PIN_E32_MODE = 5;  // M0 and M1 bridged: LOW = normal (transparent) mode
constexpr uint32_t MIN_GAP_MS = 1000;  // at most one screen per second
constexpr uint32_t REPEAT_MS = 5000;   // silence between repeats of an unchanged screen
constexpr size_t SCREEN_MAX = 1280;
constexpr size_t CHUNK = 45;      // "#<seq> " (up to 12) + 45 + "\n" fit one 58-byte packet
constexpr int MAX_CHUNKS = 12;    // about 3 s on air at 2.4 kbps per screen

HardwareSerial radio(2);
SemaphoreHandle_t lock = nullptr;
char screen[SCREEN_MAX] = "(iniciando)";
uint32_t version = 1, sequence = 0;

uint32_t currentVersion() {
  xSemaphoreTake(lock, portMAX_DELAY);
  uint32_t current = version;
  xSemaphoreGive(lock);
  return current;
}

bool sendLine(const char *text, size_t length) {
  char packet[64];
  int head = snprintf(packet, sizeof(packet), "#%lu ", (unsigned long)(sequence + 1));
  memcpy(packet + head, text, length);
  packet[head + length] = '\n';
  size_t bytes = head + length + 1;
  if (radio.write(reinterpret_cast<const uint8_t *>(packet), bytes) != bytes) return false;
  ++sequence;
  radio.flush();
  vTaskDelay(pdMS_TO_TICKS(20));  // a pause on the UART closes the packet
  return true;
}

bool sendScreen(uint32_t &lastStart, uint32_t &sentVersion) {
  static char copy[SCREEN_MAX];
  xSemaphoreTake(lock, portMAX_DELAY);
  memcpy(copy, screen, SCREEN_MAX);
  uint32_t sending = version;
  xSemaphoreGive(lock);

  int chunks = 0;
  for (const char *line = copy; *line && chunks < MAX_CHUNKS;) {
    const char *end = strchr(line, '\n');
    size_t length = end ? size_t(end - line) : strlen(line);
    for (size_t offset = 0; offset < length && chunks < MAX_CHUNKS; offset += CHUNK, ++chunks) {
      // Keep this fragment pending while the E32 is busy, including its startup self-test.
      while (digitalRead(PIN_E32_AUX) == LOW) vTaskDelay(pdMS_TO_TICKS(10));
      if (currentVersion() != sending) return false;
      if (chunks == 0) lastStart = millis();
      if (!sendLine(line + offset, min(CHUNK, length - offset))) return false;
    }
    line += length + (end ? 1 : 0);
  }
  sentVersion = sending;
  return true;
}

void run(void *) {
  uint32_t sentVersion = 0;
  uint32_t lastStart = millis() - MIN_GAP_MS;
  uint32_t lastComplete = millis();
  for (;;) {
    while (radio.available()) radio.read();  // this link only transmits
    uint32_t now = millis();
    bool changed = currentVersion() != sentVersion;
    uint32_t elapsed = changed ? now - lastStart : now - lastComplete;
    uint32_t interval = changed ? MIN_GAP_MS : REPEAT_MS;
    if (elapsed >= interval) {
      if (sendScreen(lastStart, sentVersion)) lastComplete = millis();
      else vTaskDelay(1);
    } else {
      // Wake for the start deadline even when it falls between two polls.
      uint32_t waitMs = min(uint32_t(10), interval - elapsed);
      vTaskDelay(max(TickType_t(1), pdMS_TO_TICKS(waitMs)));
    }
  }
}
}  // namespace

namespace LoraLink {
bool begin() {
  if (lock) return true;
  pinMode(PIN_E32_AUX, INPUT);
  pinMode(PIN_E32_MODE, OUTPUT);
  digitalWrite(PIN_E32_MODE, LOW);
  radio.begin(9600, SERIAL_8N1, PIN_E32_TXD, PIN_E32_RXD);
  lock = xSemaphoreCreateMutex();
  return lock && xTaskCreate(run, "lora-link", 4096, nullptr, 1, nullptr) == pdPASS;
}

void setScreen(const char *lines) {
  if (!lock || !lines) return;
  const char *value = *lines ? lines : "(tela vazia)";
  xSemaphoreTake(lock, portMAX_DELAY);
  if (strncmp(screen, value, SCREEN_MAX - 1) != 0) {
    strlcpy(screen, value, SCREEN_MAX);
    ++version;
  }
  xSemaphoreGive(lock);
}
}  // namespace LoraLink
