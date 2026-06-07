//  BASE LoRa — Heltec Wireless Tracker V2  (BIDIRECCIONAL)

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

// ── Parámetros LoRa 
#define LORA_FREQ   915.0
#define LORA_BW     125.0
#define LORA_SF     9
#define LORA_CR     7
#define LORA_SYNC   0x12
#define LORA_POWER  14
#define LORA_PRE    8

// ── Display TFT 
#define TFT_MOSI  42
#define TFT_SCLK  41
#define TFT_CS    38
#define TFT_DC    40
#define TFT_RST   39
#define TFT_BL    21
#define VEXT_PIN  3
#define ST77XX_NAVY 0x000F

// ── SPI separados 
SPIClass loraSPI(0);   // LoRa
SPIClass tftSPI(1);    // Display

SX1262 radio = new Module(LORA_NSS, LORA_DIO1, LORA_RST, LORA_BUSY, loraSPI);
Adafruit_ST7735 tft = Adafruit_ST7735(&tftSPI, TFT_CS, TFT_DC, TFT_RST);

// ── Estado 
volatile bool packetReceived = false;
String        serialBuffer   = "";
String        pendingTx      = "";
bool          hasPendingTx   = false;
bool          radioIsTx      = false;
int16_t       cursorY        = 32;

void IRAM_ATTR onReceive() {
  packetReceived = true;
}

// ── Display 
void drawHeader() {
  tft.fillRect(0, 0, 160, 18, ST77XX_NAVY);
  tft.setTextColor(ST77XX_WHITE);
  tft.setTextSize(1);
  tft.setCursor(4, 5);
  tft.print("BASE RESCATE  V2");
}

void displayLine(const String& label, const String& texto, uint16_t color) {
  if (cursorY > 68) {
    tft.fillRect(0, 18, 160, 62, ST77XX_BLACK);
    cursorY = 24;
  }
  tft.setTextColor(color);
  tft.setTextSize(1);
  tft.setCursor(2, cursorY);
  tft.print(label);
  cursorY += 10;
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(2, cursorY);
  String t = texto;
  if (t.length() > 22) t = t.substring(0, 19) + "...";
  tft.print(t);
  cursorY += 13;
}

// ── Volver a escuchar
void startListening() {
  radioIsTx = false;
  radio.setPacketReceivedAction(onReceive);
  radio.startReceive();
}

// ── Transmitir al V1 
void transmitToField(String message) {
  message.trim();
  if (message.length() == 0) return;

  radioIsTx = true;

  // Salir del modo RX continuo
  radio.standby();
  delay(50);

  // Reset completo del SX1262 para garantizar estado limpio
  radio.reset();
  delay(100);

  // Reconfigurar después del reset
  radio.begin(LORA_FREQ, LORA_BW, LORA_SF,
              LORA_CR, LORA_SYNC, LORA_POWER, LORA_PRE);
  radio.setDio2AsRfSwitch(true);
  delay(50);

  int state = radio.transmit(message);
  delay(50);

  if (state == RADIOLIB_ERR_NONE) {
    displayLine("> BASE:", message, ST77XX_CYAN);
  } else {
    displayLine("! TX ERR", String(state), ST77XX_RED);
  }

  startListening();
}

// ============================================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("BOOT OK");
  Serial.flush();

  pinMode(VEXT_PIN, OUTPUT);
  digitalWrite(VEXT_PIN, HIGH);
  delay(200);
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
  tft.print("Iniciando...");

  // Radio — igual que el sketch de diagnóstico que funcionó
  loraSPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_NSS);
  int state = radio.begin(LORA_FREQ, LORA_BW, LORA_SF,
                           LORA_CR, LORA_SYNC, LORA_POWER, LORA_PRE);
  if (state == RADIOLIB_ERR_NONE) {
    Serial.println("RADIO OK");
  } else {
    Serial.print("RADIO ERROR: ");
    Serial.println(state);
    Serial.flush();
    while (true) delay(1000);
  }

  radio.setDio2AsRfSwitch(true);
  radio.setPacketReceivedAction(onReceive);
  radio.startReceive();

  tft.fillRect(0, 18, 160, 62, ST77XX_BLACK);
  tft.setTextColor(ST77XX_GREEN);
  tft.setCursor(2, 24);
  tft.print("Listo.");
  cursorY = 38;

  Serial.println("ESCUCHANDO");
  Serial.flush();
}

// ============================================================
void loop() {

  // ── 1. Paquete LoRa recibido del V1 

  if (packetReceived) {
    packetReceived = false;

    String mensaje = "";
    int state = radio.readData(mensaje);

    if (state == RADIOLIB_ERR_NONE) {
      int rssi = (int)radio.getRSSI();

      // Ignorar ecos vacíos de la propia transmisión
      if (mensaje.length() == 0) {
        radio.startReceive();
        return;
      }

     
      Serial.print("MSG|");
      Serial.print(mensaje);
      Serial.print("|");
      Serial.println(rssi);
      Serial.flush();

      // Display según tipo de mensaje
      if (mensaje.startsWith("GPS:SIN_FIX")) {
        displayLine("GPS:", "Sin fix", ST77XX_RED);
      } else if (mensaje.startsWith("GPS:")) {
        String coords = mensaje.substring(4);
        int sep = coords.indexOf(',');
        displayLine("GPS:", sep > 0 ? coords.substring(0, sep) : coords, ST77XX_GREEN);
      } else {
        displayLine("CAMPO:", mensaje, ST77XX_YELLOW);
      }

    } else {
      Serial.print("RX ERROR: ");
      Serial.println(state);
      Serial.flush();
    }

    // Volver a escuchar 
    radio.startReceive();
  }

  // ── 2. Leer Serial del PC 
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      serialBuffer.trim();
      if (serialBuffer.length() > 0) {
        pendingTx    = serialBuffer;
        hasPendingTx = true;
      }
      serialBuffer = "";
    } else {
      serialBuffer += c;
    }
  }

  // ── 3. Transmitir si hay mensaje pendiente 
  if (hasPendingTx && !radioIsTx && !packetReceived) {
    hasPendingTx = false;
    String msg = pendingTx;
    pendingTx = "";
    transmitToField(msg);
  }
}