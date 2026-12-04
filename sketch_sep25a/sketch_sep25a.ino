
#include <SPI.h>
#include <MFRC522.h>
#include <WiFi.h>
#include <PubSubClient.h>

#define SS_PIN 5
#define RST_PIN 22

MFRC522 mfrc522(SS_PIN, RST_PIN);

// Configuración de red (¡Pon aquí tu Wi-Fi o el hotspot de tu celu!)
const char* ssid = "Traitraico31";
const char* password = "200531161!";

// Dirección IP de tu servidor EMQX en AWS Lightsail
const char* mqtt_server = "52.206.176.102";
const int mqtt_port = 1883; // Puerto estándar de MQTT

WiFiClient espClient;
PubSubClient client(espClient);

void setup_wifi() {
  delay(10);
  Serial.println();
  Serial.print("Conectando a la red: ");
  Serial.println(ssid);

  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("");
  Serial.println("¡WiFi conectado con éxito!");
  Serial.print("Dirección IP asignada: ");
  Serial.println(WiFi.localIP());
}

void reconnect() {
  // Bucle hasta que logremos la conexión MQTT
  while (!client.connected()) {
    Serial.print("Intentando conexión al broker MQTT en AWS...");
    // Intentar conectar con un ID de cliente único
    if (client.connect("ESP32_AccessESP_Client")) {
      Serial.println(" ¡Conectado al servidor EMQX!");
    } else {
      Serial.print(" falló, rc=");
      Serial.print(client.state());
      Serial.println(" reintentando en 5 segundos...");
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  SPI.begin();
  mfrc522.PCD_Init();
  
  setup_wifi();
  client.setServer(mqtt_server, mqtt_port);
  
  Serial.println("Sistema listo. Acerque su tarjeta RFID...");
}

void loop() {
  // Asegurar que la conexión MQTT siga activa
  if (!client.connected()) {
    reconnect();
  }
  client.loop();

  // Buscar nuevas tarjetas
  if (!mfrc522.PICC_IsNewCardPresent()) {
    return;
  }

  // Leer la tarjeta
  if (!mfrc522.PICC_ReadCardSerial()) {
    return;
  }

  // Formatear el UID a texto hexadecimal
  String uidStr = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    String hexByte = String(mfrc522.uid.uidByte[i], HEX);
    if (hexByte.length() == 1) hexByte = "0" + hexByte;
    uidStr += hexByte;
    if (i < mfrc522.uid.size - 1) uidStr += " ";
  }
  uidStr.toUpperCase();

  Serial.print("Tarjeta detectada. UID: ");
  Serial.println(uidStr);

  // Convertir el UID a un arreglo de caracteres para enviarlo por MQTT
  char msg[50];
  uidStr.toCharArray(msg, 50);

  // Publicar el código en el tema (topic) MQTT "access/lectura"
  client.publish("access/lectura", msg);
  Serial.println("-> ¡UID enviado exitosamente a la nube de AWS!");

  delay(2000); // Pequeña pausa para evitar lecturas dobles muy rápidas
}