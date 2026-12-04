#include <SPI.h>
#include <MFRC522.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

#define SS_PIN 5
#define RST_PIN 4          // Cambiado de 22 a 4 para liberar el pin SCL de la LCD
#define RELAY_PIN 2        // Pin D2 (LED integrado y/o relé)
#define LED_ROJO 25        // Pin D25 para LED rojo en caso de rechazo
#define BUZZER_PIN 26      // Pin D26 para la señal del buzzer
#define RELAY_ACTIVO HIGH  // Si tu módulo relé se activa con LOW, cámbialo a LOW

const char* ssid = "Alim";
const char* password = "alime1984";

// IP estática de tu servidor AWS Lightsail
const char* mqtt_server = "44.216.163.148";
const int mqtt_port = 1883;

// Si más adelante activas usuario y clave en EMQX, ponlos aquí
const char* mqtt_user = "";
const char* mqtt_pass = "";

// Canales (Topics) sincronizados con el script de Python
const char* TOPIC_SOLICITUD = "laboratorio/puerta1/solicitud";
const char* TOPIC_RESPUESTA = "laboratorio/puerta1/respuesta";
const char* DISPOSITIVO = "esp32_puerta1";

MFRC522 mfrc522(SS_PIN, RST_PIN);
WiFiClient espClient;
PubSubClient client(espClient);

// Dirección I2C estándar 0x27 (si no muestra texto, prueba cambiarla a 0x3F)
LiquidCrystal_I2C lcd(0x27, 16, 2);

bool esperando = false;
String ultimoUid = "";
unsigned long tEnvio = 0;

void mostrarMensajeLCD(String linea1, String linea2 = "") {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(linea1);
  if (linea2.length() > 0) {
    lcd.setCursor(0, 1);
    lcd.print(linea2);
  }
}

void sonidoAutorizado() {
  // Dos pitidos agudos
  tone(BUZZER_PIN, 2200, 120);
  delay(150);
  tone(BUZZER_PIN, 2800, 180);
  delay(200);
  noTone(BUZZER_PIN);
}

void sonidoDenegado() {
  // Un pitido grave y largo
  tone(BUZZER_PIN, 250, 600);
  delay(600);
  noTone(BUZZER_PIN);
}

void accesoDenegado() {
  mostrarMensajeLCD("Acceso denegado", "Intente de nuevo");
  sonidoDenegado();
  for (int i = 0; i < 3; i++) {
    digitalWrite(LED_ROJO, HIGH);
    delay(200);
    digitalWrite(LED_ROJO, LOW);
    delay(200);
  }
  mostrarMensajeLCD("Acerque tarjeta", "RFID...");
}

void abrirPuerta() {
  mostrarMensajeLCD("Acceso concedido", "Bienvenido");
  sonidoAutorizado();
  digitalWrite(RELAY_PIN, RELAY_ACTIVO);
  delay(3000);
  digitalWrite(RELAY_PIN, !RELAY_ACTIVO);
  mostrarMensajeLCD("Acerque tarjeta", "RFID...");
}

void onMessage(char* topic, byte* payload, unsigned int length) {
  JsonDocument doc;
  if (deserializeJson(doc, payload, length)) return;
  
  String uid = doc["uid"] | "";
  if (!esperando || uid != ultimoUid) return; // Ignora respuestas que no sean de esta lectura
  
  esperando = false;
  bool acceso = doc["acceso"] | false;
  Serial.println(acceso ? "-> ACCESO CONCEDIDO (Abriendo puerta)" : "-> ACCESO DENEGADO");
  
  if (acceso) {
    abrirPuerta();
  } else {
    accesoDenegado();
  }
}

void setup_wifi() {
  delay(100);
  Serial.println();
  Serial.print("Conectando a la red: ");
  Serial.println(ssid);
  mostrarMensajeLCD("Conectando WiFi", ssid);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n¡WiFi conectado con éxito!");
  Serial.print("Dirección IP asignada: ");
  Serial.println(WiFi.localIP());
  mostrarMensajeLCD("WiFi conectado", "Conectando MQTT");
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("Intentando conexión al broker MQTT en AWS...");
    bool ok = (strlen(mqtt_user) > 0)
      ? client.connect("ESP32_AccessESP_Client", mqtt_user, mqtt_pass)
      : client.connect("ESP32_AccessESP_Client");
      
    if (ok) {
      Serial.println(" ¡Conectado al servidor EMQX!");
      client.subscribe(TOPIC_RESPUESTA);
      Serial.print("Escuchando respuestas en: ");
      Serial.println(TOPIC_RESPUESTA);
      mostrarMensajeLCD("Acerque tarjeta");
    } else {
      Serial.print(" falló, rc=");
      Serial.println(client.state());
      mostrarMensajeLCD("Error MQTT", "Reintentando...");
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(LED_ROJO, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, !RELAY_ACTIVO);

  // Inicializar LCD I2C (SDA = 21, SCL = 22)
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  mostrarMensajeLCD("Iniciando...", "Sistema RFID");
  
  SPI.begin();
  mfrc522.PCD_Init();
  
  setup_wifi();
  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(onMessage);
  client.setBufferSize(512);
  
  Serial.println("Sistema listo. Acerque su tarjeta RFID...");
  mostrarMensajeLCD("Acerque tarjeta", "RFID...");
}

void loop() {
  if (!client.connected()) reconnect();
  client.loop();

  // Si el servidor Python no responde en 3 segundos, deniega por defecto
  if (esperando && (millis() - tEnvio > 3000)) {
    esperando = false;
    Serial.println("-> Sin respuesta del servidor Python: DENEGADO por timeout");
    accesoDenegado();
  }
  
  if (esperando) return;

  if (!mfrc522.PICC_IsNewCardPresent()) return;
  if (!mfrc522.PICC_ReadCardSerial()) return;

  String uidStr = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    if (mfrc522.uid.uidByte[i] < 0x10) uidStr += "0";
    uidStr += String(mfrc522.uid.uidByte[i], HEX);
    if (i < mfrc522.uid.size - 1) uidStr += " ";
  }
  uidStr.toUpperCase();
  
  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();

  Serial.println("Tarjeta detectada. UID: " + uidStr);
  mostrarMensajeLCD("Verificando...", uidStr);

  JsonDocument doc;
  doc["uid"] = uidStr;
  doc["dispositivo"] = DISPOSITIVO;
  
  char buf[128];
  serializeJson(doc, buf);
  client.publish(TOPIC_SOLICITUD, buf);
  Serial.println("-> Solicitud enviada a AWS: " + String(buf));

  ultimoUid = uidStr;
  esperando = true;
  tEnvio = millis();
}