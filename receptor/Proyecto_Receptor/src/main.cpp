#include <esp_now.h>
#include <WiFi.h>
#include "ESPAsyncWebServer.h"
#include <Arduino_JSON.h>
#include <SD.h>
#include <SPI.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "FS.h"
#include "SPIFFS.h"

#define SD_CS 5  
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// Variables para maximos y minimos
float maxTemp = -100.0;
float minTemp = 100.0;
float maxHum = -100.0;
float minHum = 100.0;
int maxTempId = 0;
int minTempId = 0;
int maxHumId = 0;
int minHumId = 0;

// Nombre y contraseña de la red
const char* ssid = "Emilio";
const char* password = "millored";

// CORRECCIÓN APLICADA: Estructura idéntica a la del emisor (int readingId)
typedef struct struct_message {
  int id;
  float temp;
  float hum;
  int readingId; 
} struct_message;

struct_message incomingReadings;
struct_message lastReadings; // Variable segura para almacenar el último estado

// Bandera para procesar datos de forma segura fuera de la interrupción ESP-NOW
volatile bool newDataReceived = false;

JSONVar board;
AsyncWebServer server(80);
AsyncEventSource events("/events");

// ---------------------------------------------------------
// CALLBACK: Debe ser lo más rápido posible (Sin OLED ni SD aquí)
// ---------------------------------------------------------
void OnDataRecv(const uint8_t * mac_addr, const uint8_t *incomingData, int len) { 
  memcpy(&incomingReadings, incomingData, sizeof(incomingReadings));
  newDataReceived = true; // Levantamos la bandera para procesar en el loop()
}

// ---------------------------------------------------------
// FUNCIONES AUXILIARES
// ---------------------------------------------------------
void initSD() {
  if (!SD.begin(SD_CS)) {
    Serial.println("Error al inicializar la tarjeta SD");
    return;
  }
  Serial.println("Tarjeta SD inicializada.");
}

void initSPIFFS(){
  if(!SPIFFS.begin(true)){
    Serial.println("Error al montar SPIFFS");
    return;
  }
  Serial.println("SPIFFS montado correctamente");
}

void updateOLED() {
  display.clearDisplay();
  display.setCursor(0, 0);
  
  // Mostrar datos del último sensor recibido
  display.setTextSize(2);
  display.print("T");
  display.print(lastReadings.id);
  display.print(":");
  display.print(lastReadings.temp, 1);
  display.println("C");

  display.print("H");
  display.print(lastReadings.id);
  display.print(":");
  display.print(lastReadings.hum, 1);
  display.println("%");

  // Mostrar la IP en la parte inferior para referencia constante
  display.setTextSize(1);
  display.setCursor(0, 50);
  display.print("IP: ");
  display.print(WiFi.localIP());
  display.display();
}

void saveToSD() {
  String filename = "/placa" + String(lastReadings.id) + ".csv";
  if (!SD.exists(filename)) {
    File file = SD.open(filename, FILE_WRITE);
    if (file) {
      file.println("Temperatura,Humedad");
      file.close();
    }
  }
  File file = SD.open(filename, FILE_APPEND);
  if (file) {
    file.printf("%.2f,%.2f\n", lastReadings.temp, lastReadings.hum);
    file.close();
    Serial.println("Datos guardados en " + filename);
  } else {
    Serial.println("Error al abrir archivo SD " + filename);
  }
}

void processIncomingData() {
  // Transferir los datos recibidos a la memoria segura
  lastReadings = incomingReadings;
  
  Serial.printf("Datos Placa %d: Temp %.1f, Hum %.1f\n", lastReadings.id, lastReadings.temp, lastReadings.hum);

  // 1. Actualizar OLED con los datos (Se quedarán en pantalla permanentemente)
  updateOLED();

  // 2. Guardar en la tarjeta SD
  saveToSD();

  // 3. Actualizar máximos y mínimos
  if(lastReadings.temp > maxTemp) { maxTemp = lastReadings.temp; maxTempId = lastReadings.id; }
  if(lastReadings.temp < minTemp) { minTemp = lastReadings.temp; minTempId = lastReadings.id; }
  if(lastReadings.hum > maxHum) { maxHum = lastReadings.hum; maxHumId = lastReadings.id; }
  if(lastReadings.hum < minHum) { minHum = lastReadings.hum; minHumId = lastReadings.id; }

  // 4. Preparar JSON y enviar a la web vía eventos (SSE)
  board["id"] = lastReadings.id;
  board["temperature"] = lastReadings.temp;
  board["humidity"] = lastReadings.hum;
  board["readingId"] = String(lastReadings.readingId);
  board["maxTempId"] = maxTempId;
  board["minTempId"] = minTempId;
  board["maxHumId"] = maxHumId;
  board["minHumId"] = minHumId;
  
  String jsonString = JSON.stringify(board);
  events.send(jsonString.c_str(), "new_readings", millis());
}

// ---------------------------------------------------------
// SETUP
// ---------------------------------------------------------
void setup() {
  Serial.begin(115200);

  // 1. Inicializar I2C y Pantalla primero para dar feedback visual
  Wire.begin(21, 22);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("Fallo al iniciar SSD1306"));
    for (;;);
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Conectando WiFi...");
  display.display();

  // 2. Configurar WiFi (Esto define el canal para ESP-NOW)
  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(1000);
    Serial.print(".");
  }
  Serial.println("\nConectado al WiFi.");
  
  // Actualizar pantalla al conectar a WiFi
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("WiFi Conectado");
  display.print("IP: ");
  display.println(WiFi.localIP());
  display.println("\nEsperando datos...");
  display.display();

  // 3. Inicializar ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("Error iniciando ESP-NOW");
    return;
  }
  esp_now_register_recv_cb(esp_now_recv_cb_t(OnDataRecv));

  // 4. Inicializar memoria e index.html
  initSPIFFS();
  initSD();

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    request->send(SPIFFS, "/index.html", "text/html");
  });
   
  events.onConnect([](AsyncEventSourceClient *client){
    if(client->lastId()){
      Serial.printf("Client reconnected! Last ID: %u\n", client->lastId());
    }
    client->send("hello!", NULL, millis(), 10000);
  });
  
  server.addHandler(&events);
  server.begin();
}
 
// ---------------------------------------------------------
// LOOP
// ---------------------------------------------------------
void loop() {
  // Si llegó un dato nuevo desde ESP-NOW, lo procesamos
  if (newDataReceived) {
    newDataReceived = false; // Bajamos la bandera
    processIncomingData();
  }

  // Mantener vivos a los clientes web conectados
  static unsigned long lastEventTime = millis();
  static const unsigned long EVENT_INTERVAL_MS = 5000;
  if ((millis() - lastEventTime) > EVENT_INTERVAL_MS) {
    events.send("ping", NULL, millis());
    lastEventTime = millis();
  }
}