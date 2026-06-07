//  CAMPO — Heltec Wireless Tracker V1  (BIDIRECCIONAL)
//  - Lee texto del Monitor Serie (o teclado externo) y lo
//    transmite por LoRa a la base suki (V2)
//  - Recibe mensajes de la base y los muestra en pantalla TFT

#include <RadioLib.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>

// ── Pines SX1262 
#define LORA_NSS   8
#define LORA_DIO1  14
#define LORA_RST   12
#define LORA_BUSY  13
#define LORA_SCK   9
#define LORA_MISO  11
#define LORA_MOSI  10

// ── Parámetros LoRa (IDÉNTICOS al V2) 
#define LORA_FREQ   915.0
#define LORA_BW     125.0
#define LORA_SF     9
#define LORA_CR     7
#define LORA_SYNC   0x12
#define LORA_POWER  14
#define LORA_PRE    8

// ── Pines display TFT ST7735 160x80 
#define TFT_MOSI  42
#define TFT_SCLK  41
#define TFT_CS    38
#define TFT_DC    40
#define TFT_RST   39
#define TFT_BL    21

// ── VEXT: V1.0 → GPIO 36  |  V1.1 → GPIO 3 
#define VEXT_PIN  3    // Cambia a 36 si tienes la V1.0

// ── Color azul marino 
#define ST77XX_NAVY  0x000F

// ── Buses SPI separados 
//   Bus 0 (FSPI) → LoRa SX1262
//   Bus 1 (SPI2) → Display ST7735
SPIClass loraSPI(0);
SPIClass tftSPI(1);

SX1262 radio = new Module(LORA_NSS, LORA_DIO1, LORA_RST, LORA_BUSY, loraSPI);
Adafruit_ST7735 tft = Adafruit_ST7735(&tftSPI, TFT_CS, TFT_DC, TFT_RST);

// ── Estado 
volatile bool packetReceived = false;   // ISR flag
String        serialBuffer   = "";      // buffer teclado/serie
int16_t       cursorY        = 32;      // posición Y display

// ── ISR RadioLib 
void IRAM_ATTR onReceive() {
  packetReceived = true;
}




//  Funciones de display

void drawHeader() {
  tft.fillRect(0, 0, 160, 18, ST77XX_NAVY);
  tft.setTextColor(ST77XX_WHITE);
  tft.setTextSize(1);
  tft.setCursor(4, 5);
  tft.print("CAMPO V1  LoRa RX/TX");
}

// Agrega una línea al display con scroll automático
void displayLine(const String& label, const String& texto,
                 uint16_t labelColor) {
  // Scroll: limpiar área de mensajes si llegamos al borde
  if (cursorY > 68) {
    tft.fillRect(0, 18, 160, 62, ST77XX_BLACK);
    cursorY = 24;
  }

  // Label (ej. "BASE:" o "YO:")
  tft.setTextColor(labelColor);
  tft.setTextSize(1);
  tft.setCursor(2, cursorY);
  tft.print(label);
  cursorY += 10;

  // Texto del mensaje
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(2, cursorY);
  String t = texto;
  if (t.length() > 22) t = t.substring(0, 19) + "...";
  tft.print(t);
  cursorY += 13;
}




//  Transmitir un mensaje a la base (V2) por LoRa

void transmitToBase(String message) {
  // Desactivar ISR mientras transmitimos
  radio.clearPacketReceivedAction();

  Serial.print("[TX] Enviando a base: \"");
  Serial.print(message);
  Serial.println("\"");

  int state = radio.transmit(message);

  if (state == RADIOLIB_ERR_NONE) {
    Serial.println("[TX] Transmision exitosa");
    // Mostrar mensaje propio en display (color cian = mensajes enviados)
    displayLine("YO:", message, ST77XX_CYAN);
  } else {
    Serial.print("[TX] Error: ");
    Serial.println(state);
    displayLine("! TX ERR", "cod:" + String(state), ST77XX_RED);
  }

  // Volver a modo escucha
  radio.setPacketReceivedAction(onReceive);
  radio.startReceive();
}






void setup() {
  Serial.begin(115200);
  delay(500);

  // VEXT y backlight
  pinMode(VEXT_PIN, OUTPUT);
  digitalWrite(VEXT_PIN, HIGH);
  delay(150);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);

  // Display
  tftSPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_MINI160x80);
  tft.setRotation(1);
  tft.fillScreen(ST77XX_BLACK);
  drawHeader();

  tft.setTextColor(ST77XX_YELLOW);
  tft.setTextSize(1);
  tft.setCursor(2, 24);
  tft.print("Iniciando radio...");

  Serial.println("=== CAMPO — Heltec Wireless Tracker V1 ===");

  // Radio
  loraSPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);

  Serial.print("[RADIO] Inicializando... ");
  int state = radio.begin(LORA_FREQ, LORA_BW, LORA_SF,
                           LORA_CR, LORA_SYNC, LORA_POWER, LORA_PRE);
  if (state == RADIOLIB_ERR_NONE) {
    Serial.println("OK");
  } else {
    Serial.print("FALLO codigo: ");
    Serial.println(state);
    tft.fillRect(0, 18, 160, 62, ST77XX_BLACK);
    tft.setTextColor(ST77XX_RED);
    tft.setCursor(2, 24);
    tft.print("ERROR RADIO");
    tft.setCursor(2, 36);
    tft.print("cod: " + String(state));
    while (true) delay(1000);
  }

  radio.setDio2AsRfSwitch(true);
  radio.setPacketReceivedAction(onReceive);
  radio.startReceive();

  // Display listo
  tft.fillRect(0, 18, 160, 62, ST77XX_BLACK);
  tft.setTextColor(ST77XX_GREEN);
  tft.setCursor(2, 24);
  tft.print("Listo. Escuchando...");
  cursorY = 38;

  Serial.println("[RX] Escuchando mensajes de la base...");
  Serial.println("[INFO] Escribe un mensaje + ENTER para enviar a la base");
  Serial.println("────────────────────────────────────────────────────");
}





void loop() {

  // ── 1. Paquete LoRa recibido de la base (V2) 
  if (packetReceived) {
    packetReceived = false;

    String mensaje = "";
    int state = radio.readData(mensaje);

    if (state == RADIOLIB_ERR_NONE) {
      int rssi = (int)radio.getRSSI();

      Serial.print("[RX] Mensaje de base: \"");
      Serial.print(mensaje);
      Serial.print("\"  RSSI: ");
      Serial.print(rssi);
      Serial.println(" dBm");
      Serial.println("────────────────────────────────────────────────────");

      // Mostrar en display (color ámbar = mensajes recibidos de base)
      displayLine("BASE:", mensaje, ST77XX_YELLOW);

    } else if (state == RADIOLIB_ERR_CRC_MISMATCH) {
      Serial.println("[RX] Error CRC - paquete corrupto");
    } else {
      Serial.print("[RX] Error lectura: ");
      Serial.println(state);
    }

    radio.startReceive();
  }

  // ── 2. Serial/teclado → transmitir a la base 
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (serialBuffer.length() > 0) {
        transmitToBase(serialBuffer);
        serialBuffer = "";
      }
    } else {
      serialBuffer += c;
    }
  }
}
