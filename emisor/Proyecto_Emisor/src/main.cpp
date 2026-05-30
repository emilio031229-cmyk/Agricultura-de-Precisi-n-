// EMISOR con Deep Sleep
#include <esp_now.h>
#include <esp_wifi.h>
#include <WiFi.h>
#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <esp_sleep.h>

#define BOARD_ID 3
#define DHTPIN 13  
#define DHTTYPE DHT22    
#define uS_TO_S_FACTOR 1000000  // Conversión de microsegundos a segundos
#define SLEEP_DURATION 30       // 30 segundos

DHT dht(DHTPIN, DHTTYPE);

uint8_t broadcastAddress[] = {0xe8, 0x6b, 0xea, 0xd4, 0x4f, 0x58};

typedef struct struct_message {
    int id;
    float temp;
    float hum;
    int readingId;
} struct_message;

esp_now_peer_info_t peerInfo;
struct_message myData;
unsigned int readingId = 0;
constexpr char WIFI_SSID[] = "proyecto";

int32_t getWiFiChannel(const char *ssid) {
  if (int32_t n = WiFi.scanNetworks()) {
      for (uint8_t i=0; i<n; i++) {
          if (!strcmp(ssid, WiFi.SSID(i).c_str())) {
              return WiFi.channel(i);
          }
      }
  }
  return 0;
}

float readDHTTemperature() {
  float t = dht.readTemperature();
  if (isnan(t)) {    
    Serial.println("Fallo en lectura DHT sensor!");
    return 0;
  }
  return t;
}

float readDHTHumidity() {
  float h = dht.readHumidity();
  if (isnan(h)) {
    Serial.println("Fallo en lectura DHT sensor!");
    return 0;
  }
  return h;
}

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  Serial.print("\r\nEstado del envio:\t");
  Serial.println(status == ESP_NOW_SEND_SUCCESS ? "Envio exitoso" : "Fallo en el envio");
  
  // Después de enviar los datos, entrar en deep sleep
  Serial.println("Entrando en modo Deep Sleep por " + String(SLEEP_DURATION) + " segundos");
  esp_deep_sleep(SLEEP_DURATION * uS_TO_S_FACTOR);
}
 
void setup() {
  Serial.begin(115200);
  Serial.println("Despertando emisor...");

  dht.begin();
  WiFi.mode(WIFI_STA);

  int32_t channel = getWiFiChannel(WIFI_SSID);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);

  if (esp_now_init() != ESP_OK) {
    Serial.println("Error iniciando ESP-NOW");
    return;
  }

  esp_now_register_send_cb(OnDataSent);
  
  memcpy(peerInfo.peer_addr, broadcastAddress, 6);
  peerInfo.encrypt = false;
  
  if (esp_now_add_peer(&peerInfo) != ESP_OK){
    Serial.println("Failed to add peer");
    return;
  }

  // Configurar y enviar datos
  myData.id = BOARD_ID;
  myData.temp = readDHTTemperature();
  myData.hum = readDHTHumidity();
  myData.readingId = readingId++;
  
  esp_err_t result = esp_now_send(broadcastAddress, (uint8_t *) &myData, sizeof(myData));
  if (result != ESP_OK) {
    Serial.println("Error al enviar los datos");
  }
}
 
void loop() {
  // No se necesita loop ya que el dispositivo entra en deep sleep después de enviar
}