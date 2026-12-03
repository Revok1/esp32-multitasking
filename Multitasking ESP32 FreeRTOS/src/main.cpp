#include <Arduino.h>
#include <Adafruit_BMP280.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include <WiFi.h>

// Access Point
const char* ssid = "ESP32_AP";
const char* password = "12345678";

Adafruit_BMP280 bmp; // I²C interfejs

// Struktura za podatke koji idu kroz Queue
typedef struct {
  String type;   // "Pressure" ili "BMP_Temp" ili "Humidity"
  float value;
} SensorData;

// FreeRTOS elementi
QueueHandle_t dataQueue;
SemaphoreHandle_t printMutex;

// Zadnji očitani podaci
float lastTemp = 0.0;
float lastPres = 0.0;
float lastHum = 0.0;

void TaskBMP280(void *pvParameters) {
  SensorData presData;
  presData.type = "Pressure";

  SensorData tempData;
  tempData.type = "BMP_Temp";

  while (1) {
    float p = bmp.readPressure() / 100.0F; // hPa
    float t = bmp.readTemperature();       // °C

    if (!isnan(p)) {
      presData.value = p;
      xQueueSend(dataQueue, &presData, portMAX_DELAY);
      lastPres = p;  // ažuriraj za web server
    }
    if (!isnan(t)) {
      tempData.value = t;
      xQueueSend(dataQueue, &tempData, portMAX_DELAY);
      lastTemp = t;  
    }

    vTaskDelay(2000 / portTICK_PERIOD_MS);
  }
}

void TaskHum(void *pvParameters) {
  SensorData humData;
  humData.type = "Humidity";
  float hum = 50.0;

  while (1) {
    hum += random(-2, 3); // -2 do +2
    if (hum < 20) hum = 20;
    if (hum > 90) hum = 90;

    humData.value = hum;
    xQueueSend(dataQueue, &humData, portMAX_DELAY);
    lastHum = hum;  // ažuriraj za web server

    vTaskDelay(2000 / portTICK_PERIOD_MS);
  }
}

void TaskWiFi(void *pvParameters) {
  if (xSemaphoreTake(printMutex, portMAX_DELAY)) {
    Serial.println("Pokrećem ESP32 u Access Point režimu...");
    xSemaphoreGive(printMutex);
  }

  // Prebaci WiFi u AP režim
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssid, password);

  if (xSemaphoreTake(printMutex, portMAX_DELAY)) {
    Serial.print("ESP32 AP pokrenut. IP adresa: ");
    Serial.println(WiFi.softAPIP());   // obično 192.168.4.1
    xSemaphoreGive(printMutex);
  }

  WiFiServer server(80);
  server.begin();

  while (1) {
    WiFiClient client = server.available();
    if (client) {
      if (xSemaphoreTake(printMutex, portMAX_DELAY)) {
        Serial.println("Novi klijent povezan");
        xSemaphoreGive(printMutex);
      }

      String currentLine = "";
      while (client.connected()) {
        if (client.available()) {
          char c = client.read();
          if (c == '\n') {
            if (currentLine.length() == 0) {
              // Pošalji HTML sa podacima
              client.println("HTTP/1.1 200 OK");
              client.println("Content-type:text/html");
              client.println();
              client.println("<!DOCTYPE html><html>");
              client.println("<meta http-equiv='refresh' content='2'>"); // osvežava svake 2 sekunde
              client.println("<h1>ESP32 Podaci sa senzora</h1>");
              client.printf("<p>Temperatura: %.2f &deg;C</p>\n", lastTemp);
              client.printf("<p>Pritisak: %.2f hPa</p>\n", lastPres);
              client.printf("<p>Vlažnost: %.2f %%</p>\n", lastHum);
              client.println("</html>");
              client.println();
              break;
            } else {
              currentLine = "";
            }
          } else if (c != '\r') {
            currentLine += c;
          }
        }
      }
      client.stop();
      if (xSemaphoreTake(printMutex, portMAX_DELAY)) {
        Serial.println("Klijent diskonektovan");
        xSemaphoreGive(printMutex);
      }
    }
    vTaskDelay(10 / portTICK_PERIOD_MS); // mali delay da ne opterećuje CPU
  }
}

void TaskDisplay(void *pvParameters) {
  SensorData data;

  while (1) {
    if (xQueueReceive(dataQueue, &data, portMAX_DELAY)) {
      if (xSemaphoreTake(printMutex, portMAX_DELAY)) {
        Serial.printf("[%lu ms] %s: %.2f\n", millis(), data.type.c_str(), data.value);
        xSemaphoreGive(printMutex);
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  // Inicijalizacija BMP280
  if (!bmp.begin(0x76)) {   // Ako ne radi, da se proba na 0x77
    Serial.println("BMP280 nije pronađen!");
    while (1);
  }

  // Kreiranje reda i mutex-a
  dataQueue = xQueueCreate(10, sizeof(SensorData));
  printMutex = xSemaphoreCreateMutex();

  // Kreiranje taskova
  xTaskCreate(TaskBMP280, "BMP280Task", 4096, NULL, 1, NULL);
  xTaskCreate(TaskHum, "HumTask", 4096, NULL, 1, NULL);
  xTaskCreate(TaskWiFi, "WiFiTask", 8192, NULL, 1, NULL); // veći stack za web server
  xTaskCreate(TaskDisplay, "DisplayTask", 4096, NULL, 1, NULL);
}

void loop() {
  // FreeRTOS multitasking radi sav posao
}
