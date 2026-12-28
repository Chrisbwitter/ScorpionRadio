/*
  ===========================================================
   SCORPION TECHNOLOGIES  -  Internet Radio   (3.5" board)
   Board : LCDWiki ES3C35P 3.5" ESP32-S3 (320x480, ES8311 audio, SD card)
           - the same board as the Cartoon Portal / Spirit Portal
  ===========================================================
   Sketch folder needs 3 tabs:
     - this file
     - LGFX_ES3C35P.hpp   (copy it from your Cartoon Portal folder)
     - stations.h          (copy it from your old radio folder)
   (ES8311.h is NOT needed any more - the audio chip is set up in here.)

   Libraries (Library Manager):
     - LovyanGFX            (lovyan03)
     - ESP32-audioI2S       (schreibfaul1) - version 3.x or newer
   Board settings (Tools menu):
     - Board: ESP32S3 Dev Module
     - Flash Size: 16MB,  PSRAM: OPI PSRAM
     - Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)   <-- must be this one
     - USB CDC On Boot: Enabled

   Start-up logo / sound: put logo.jpg and logo.wav in the "Logo" folder on the
   SD card (same as your other projects). The SD card is optional - without it
   you get the built-in Scorpion Technologies screen and chime.
   You can also upload logo.jpg / logo.wav / stations.txt from your phone at the
   address shown at the bottom of the MENU screen.

   Padlock button: locks the screen (double tap to unlock).
   Rotate button (next to the padlock): each tap turns the screen a quarter turn.
*/

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <FS.h>
#include <FFat.h>
#include <SD_MMC.h>
#include <Wire.h>
#include <vector>
#include <algorithm>
#include <functional>
#include "driver/i2s_std.h"
#include "Audio.h"
#include "LGFX_ES3C35P.hpp"
#include "stations.h"

// If taps land on the opposite side of the screen, change this to 1
#define TOUCH_FLIP 0

// ---- Screen orientation ----
// The layout is drawn on a 240x320 (or 320x240 sideways) plan and scaled up
// to fill the real 320x480 screen, so everything stays sharp.
int  rot  = 0;
bool land = false;
int  SW = 240, SH = 320;        // layout size
int  PW = 320, PH = 480;        // real screen size
float KX = 1.0f, KY = 1.0f, KM = 1.0f;
volatile bool frameDirty = false;

typedef std::function<bool(int, int, int, int, int, const String&)> KeyFn;

// ---------------- Pins (3.5" board) ----------------
#define PIN_AMP_EN  1
#define I2S_MCLK    17
#define I2S_BCLK    18
#define I2S_LRC     21
#define I2S_DOUT    15
#define PIN_BAT     8
#define I2C_SDA     38
#define I2C_SCL     39
#define ES8311_ADDR 0x18
// SD card (same as the Cartoon Portal): CLK, CMD, D0, D1, D2, D3
#define SD_CLK 5
#define SD_CMD 4
#define SD_D0  6
#define SD_D1  7
#define SD_D2  2
#define SD_D3  3

// Speaker loudness boost. 0xBF = normal, 0xCF = +8dB (default), 0xD7 = +12dB.
#define DAC_BOOST   0xCF

// ---- Bluetooth headphones: KCX_BT_EMITTER V1.7 + PCM5102 DAC ----
// The old pins (2, 3, 21) are used by the SD card and sound on this board,
// so Bluetooth is switched off until the module is wired to free pins.
// Change BT_FITTED to 1 and fill in the pins once you've wired it.
#define BT_FITTED   0
#define KCX_RX_PIN  44
#define KCX_TX_PIN  43
#define KCX_LINK    -1
#define DAC2_BCK    -1
#define DAC2_WS     -1
#define DAC2_DIN    -1

// ---- Rewind ----
const uint32_t SHIFT_SECONDS = 180;
const int      SKIP_SECONDS  = 15;
const uint16_t LOCAL_PORT    = 8090;

static LGFX lcd;
static LGFX_Sprite frame(&lcd);   // whole screen is drawn here, then sent to the display
// The ST77922 panel can't rotate itself properly (sideways it scrambles and
// flickers), so the panel always stays upright and the picture is turned in
// software as it's sent. 'frame' (in PSRAM) is copied a strip at a time into a
// small buffer in internal RAM and sent from there. Sending straight from PSRAM
// gave blue lines and half-refreshed screens on the newer ESP32 core, because
// the screen hardware could read old picture data that hadn't left the cache yet.
#define STRIPE_ROWS 16
static uint16_t* stripe = nullptr;

bool sprOK = false, winOK = false;
uint16_t animPhase = 0;
Audio audio;
Preferences prefs;
WebServer web(80);

uint16_t C_BG, C_PANEL, C_PANEL2, C_ACCENT, C_ACCENT_DK, C_TEXT, C_DIM, C_GOOD, C_BAD, C_WARN, C_KEY;

// ---------------- Themes ----------------
enum { PAT_NONE, PAT_WOOD, PAT_GRID, PAT_DOTS, PAT_RAIN, PAT_STRIPES, PAT_DIAG, PAT_BRUSHED, PAT_RAINBOW,
       PAT_GRILLE, PAT_CLOTH, PAT_SLOTS, PAT_LEATHER, PAT_CHECKER };
enum { STYLE_RADIO, STYLE_TAPE, STYLE_VINYL };

struct Theme {
  const char* name;
  uint32_t cab, cab2, pat;
  uint32_t chrome, chromeDk, icon;
  uint32_t lcd, txt, dim;
  uint32_t dial, ink, needle;
  uint32_t play, label;
  uint8_t  pattern;
  bool     rainbow;
  uint8_t  style;
};

const Theme THEMES[] = {
  { "Retro Wood",   0x2E1C10, 0x422A18, 0x3A2414, 0xC8C8CD, 0x6E6E76, 0x2E1C10, 0x1C1000, 0xFFB028, 0x784E0E, 0xE8DAB0, 0x000000, 0xDC1E1E, 0xFFB028, 0x9A6A2A, PAT_WOOD,    false, STYLE_RADIO },
  { "Neon Nights",  0x08061A, 0x1E0A32, 0x2A0A44, 0xFF00C8, 0x5A0050, 0x08061A, 0x000000, 0x00FFF0, 0x005A64, 0x140028, 0xFF00C8, 0x00FFF0, 0x00FFF0, 0xFF00C8, PAT_GRID,    false, STYLE_RADIO },
  { "Vaporwave",    0x2A0A46, 0x50207A, 0x3A1460, 0xFF78DC, 0x8C328C, 0x2A0A46, 0x140028, 0xFF8CE6, 0x783C82, 0x50DCFF, 0x2A0A46, 0xFF3CA0, 0x50DCFF, 0x50DCFF, PAT_STRIPES, false, STYLE_RADIO },
  { "Matrix",       0x000A00, 0x002300, 0x004A10, 0x00C83C, 0x005A1E, 0x000A00, 0x000000, 0x00FF46, 0x00641E, 0x001E00, 0x00FF46, 0xC8FFC8, 0x00FF46, 0x00A032, PAT_RAIN,    false, STYLE_RADIO },
  { "Arctic Ice",   0x0A1E37, 0x19375A, 0x2A4E78, 0xDCEBF5, 0x7896AF, 0x0A1E37, 0x001428, 0x78DCFF, 0x285A78, 0xE1F0FA, 0x0A1E37, 0xFF5050, 0x78DCFF, 0x96C8E6, PAT_DOTS,    false, STYLE_RADIO },
  { "Bubblegum",    0xFF8CBE, 0xFFBEDC, 0xFFB0D4, 0xFFFFFF, 0xDC78AA, 0xC8287A, 0x3C0028, 0xFFE678, 0x8C4664, 0xFFF5C8, 0x781E50, 0x3CAAFF, 0x50C8FF, 0x78145A, PAT_DOTS,    false, STYLE_RADIO },
  { "Sunset Drive", 0x461428, 0x6E2832, 0x5A1E2E, 0xFFC878, 0xAA5A3C, 0x461428, 0x1E050A, 0xFF963C, 0x823C28, 0xFFDCA0, 0x461428, 0x9628C8, 0xFF6E3C, 0xFFAA64, PAT_STRIPES, false, STYLE_RADIO },
  { "Army Field",   0x343A1E, 0x4B522D, 0x2A2F18, 0xAAA582, 0x5F5F46, 0x282D16, 0x0A1908, 0x8CFF5A, 0x3C6E28, 0xCDC396, 0x1E1E0F, 0xE67800, 0xC8BE78, 0xAAA582, PAT_DIAG,    false, STYLE_RADIO },
  { "Hi-Fi Silver", 0xAFB2B9, 0x8C8F96, 0xA2A5AC, 0xEBECF0, 0x5A5C64, 0x282A32, 0x050F28, 0x5AAAFF, 0x284678, 0x141419, 0xDCDCDC, 0xFF3C28, 0xFF7800, 0x282A32, PAT_BRUSHED, false, STYLE_RADIO },
  { "Rainbow Funk", 0x14141E, 0x2D2D3C, 0x000000, 0xFFDC00, 0xC82878, 0x14141E, 0x000000, 0xFFFFFF, 0x6E6E6E, 0xFFFFFF, 0x14141E, 0xFF0064, 0x00DC78, 0xFFDC00, PAT_RAINBOW, true,  STYLE_RADIO },
  // ---- tape decks ----
  { "Walkman Blue", 0x1E3A6E, 0x2E5292, 0x16305C, 0xC8CCD4, 0x5A606C, 0x1E2A3A, 0xE8E0C8, 0x1A1A2A, 0x7A7060, 0x202020, 0x8A9AA8, 0x5A3218, 0xFF7A1E, 0xDDE4EE, PAT_BRUSHED, false, STYLE_TAPE },
  { "Boombox",      0x1A1A1C, 0x2E2E32, 0x3A3A40, 0xD0D0D6, 0x606068, 0x1A1A1C, 0x0A1A10, 0x50FF90, 0x2A7A4A, 0x2A2A2A, 0x55606A, 0x4A2A14, 0xE02828, 0xC8C8D0, PAT_GRILLE,  false, STYLE_TAPE },
  { "Gold Cassette",0x111111, 0x262218, 0x1C1A14, 0xD4AF37, 0x7A6420, 0x111111, 0xF2EEE2, 0x8A1010, 0x9A8A70, 0xEDEDED, 0x3A3A40, 0x3A2010, 0xD4AF37, 0xD4AF37, PAT_STRIPES, false, STYLE_TAPE },
  { "Hi-Fi Deck",   0xB8BAC0, 0x9A9CA2, 0xA8AAB0, 0x2A2A2E, 0x101012, 0xE8E8EC, 0x0A0A14, 0x30C8FF, 0x1A5A7A, 0x18181C, 0x6A7280, 0x4A2A14, 0x30C8FF, 0x1A1A1E, PAT_BRUSHED, false, STYLE_TAPE },
  // ---- record players ----
  { "Teak Player",  0x6B3E1E, 0x8A5430, 0x5A3218, 0xD8D8DC, 0x707078, 0x3A2010, 0x14100A, 0xFFC060, 0x7A5A30, 0x2A2A2A, 0x101010, 0xC8281E, 0x3CC85A, 0xF0DCB0, PAT_WOOD,    false, STYLE_VINYL },
  { "Jukebox",      0x8C1020, 0xB01C30, 0x701018, 0xE8E8EE, 0x8A8A92, 0x8C1020, 0xFFF4D8, 0x101020, 0x8A7A60, 0x1A3A8C, 0x0E0E10, 0xFFD020, 0x2AB0E0, 0xFFF4D8, PAT_CHECKER, false, STYLE_VINYL },
  { "Record Case",  0x2A8A8A, 0x3AA6A6, 0x237474, 0xF0EADC, 0x8A8478, 0x1E5A5A, 0xF4ECD8, 0x3A2A1A, 0x9A8A70, 0xE8E0CC, 0x111111, 0x2A8A8A, 0xE8603C, 0xF4ECD8, PAT_LEATHER, false, STYLE_VINYL },
  { "Club DJ",      0x101012, 0x24242A, 0x18181C, 0x3A3A42, 0x0A0A0C, 0x00E0FF, 0x000000, 0x00E0FF, 0x005A6A, 0x1E1E22, 0x08080A, 0xFF2A6A, 0xFF2A6A, 0x00E0FF, PAT_GRID,    false, STYLE_VINYL },
  // ---- real radios ----
  { "Bakelite",     0x4A2414, 0x6A3420, 0x5A2C18, 0xE8DCC0, 0x8A7A5A, 0x4A2414, 0xF0E2B8, 0x2A1408, 0x8A6A40, 0xF0E2B8, 0x3A1A0A, 0xC81E1E, 0xE8DCC0, 0xE8DCC0, PAT_CLOTH,   false, STYLE_RADIO },
  { "Transistor",   0xC41E24, 0xE0343A, 0xD8D8DC, 0xE6E6EA, 0x7A7A80, 0xC41E24, 0xF4F0E4, 0x1A1A1A, 0x8A8478, 0xF4F0E4, 0x1A1A1A, 0xC41E24, 0xF4F0E4, 0xFFFFFF, PAT_GRILLE,  false, STYLE_RADIO },
  { "Valve Radio",  0x3A2210, 0x5A3A1E, 0x6A5428, 0xC8A048, 0x6A5020, 0x2A1808, 0x1A0E04, 0xFFB850, 0x7A5020, 0xE8C878, 0x3A2410, 0x1A1A1A, 0xC8A048, 0xE8C878, PAT_CLOTH,   false, STYLE_RADIO },
  { "Seaside",      0x9ED8C4, 0xC4EADC, 0x8ACAB4, 0xFFF8EC, 0xA8A090, 0x3A6A5A, 0xFFF8EC, 0x2A4A40, 0x8AA89A, 0xFFF8EC, 0x3A6A5A, 0xE85A4A, 0xE85A4A, 0x2A4A40, PAT_SLOTS,   false, STYLE_RADIO },
};
const int THEME_COUNT = sizeof(THEMES) / sizeof(THEMES[0]);
int themeIdx = 0;

uint16_t R_CAB, R_CAB2, R_PAT, R_CHROME, R_CHROME_DK, R_ICON, R_LCD, R_ROW2, R_AMBER, R_AMBER_DIM,
         R_DIAL, R_INK, R_NEEDLE, R_PLAY, R_LABEL, R_GROOVE, R_SHINE, R_DIALTXT;
uint16_t RAINBOW[6];

// ---------------- Countries ----------------
struct Country { const char* code; const char* name; };
const Country COUNTRIES[] = {
  { "",   "UK - built-in list" },
  { "GB", "United Kingdom (all)" }, { "IE", "Ireland" },       { "US", "United States" },
  { "CA", "Canada" },               { "AU", "Australia" },     { "NZ", "New Zealand" },
  { "FR", "France" },               { "DE", "Germany" },       { "ES", "Spain" },
  { "IT", "Italy" },                { "PT", "Portugal" },      { "NL", "Netherlands" },
  { "BE", "Belgium" },              { "CH", "Switzerland" },   { "AT", "Austria" },
  { "DK", "Denmark" },              { "SE", "Sweden" },        { "NO", "Norway" },
  { "FI", "Finland" },              { "IS", "Iceland" },       { "PL", "Poland" },
  { "CZ", "Czechia" },              { "SK", "Slovakia" },      { "HU", "Hungary" },
  { "RO", "Romania" },              { "BG", "Bulgaria" },      { "GR", "Greece" },
  { "HR", "Croatia" },              { "RS", "Serbia" },        { "SI", "Slovenia" },
  { "UA", "Ukraine" },              { "RU", "Russia" },        { "TR", "Turkey" },
  { "LT", "Lithuania" },            { "LV", "Latvia" },        { "EE", "Estonia" },
  { "MT", "Malta" },                { "CY", "Cyprus" },        { "BR", "Brazil" },
  { "MX", "Mexico" },               { "AR", "Argentina" },     { "CO", "Colombia" },
  { "CL", "Chile" },                { "PE", "Peru" },          { "JM", "Jamaica" },
  { "ZA", "South Africa" },         { "NG", "Nigeria" },       { "KE", "Kenya" },
  { "GH", "Ghana" },                { "EG", "Egypt" },         { "MA", "Morocco" },
  { "AE", "UAE" },                  { "IN", "India" },         { "PK", "Pakistan" },
  { "TH", "Thailand" },             { "PH", "Philippines" },   { "ID", "Indonesia" },
  { "MY", "Malaysia" },             { "SG", "Singapore" },     { "JP", "Japan" },
  { "KR", "South Korea" },
};
const int COUNTRY_COUNT = sizeof(COUNTRIES) / sizeof(COUNTRIES[0]);
String countryCode = "";

// ---------------- Data ----------------
struct Station { String name; String url; };
std::vector<Station> stations;
SemaphoreHandle_t stMux;

struct Net { String ssid; int rssi; bool open; };
std::vector<Net> nets;

enum Screen { SCR_WIFI, SCR_KEYS, SCR_RADIO, SCR_LIST, SCR_MENU, SCR_LOCK, SCR_BT, SCR_CHARGE, SCR_OFF };
bool charging = false;
Screen screen = SCR_WIFI;

enum ListKind { LK_STATIONS, LK_COUNTRY, LK_THEMES };
ListKind listKind = LK_STATIONS;
const int LST_Y = 36;
int LST_H = 284;
float listOff = 0, listVel = 0;
int listRowH = 36, listCount = 0;
bool touchDown = false;

String wifiSsid, wifiPass, selSsid, typed, wifiMsg;
int lastWifiCode = 0;
bool showPass = false;
int kbMode = 0;
int netPage = 0;
int curStation = 0;
int volume = 12;
bool fsOK = false;
bool sdOK = false;
bool userStopped = false;
int retries = 0;
uint32_t failTime = 0;
uint32_t lastTouchMs = 0;
uint32_t lastLockTap = 0;

const int MAX_SAVED = 5;
String savedSsid[MAX_SAVED], savedPass[MAX_SAVED];
int savedCount = 0;

portMUX_TYPE infoMux = portMUX_INITIALIZER_UNLOCKED;
char streamTitle[160] = "";
volatile bool titleChanged = false;
volatile int  bitrateKbps = 0;
volatile bool bitrateChanged = false;
volatile int  requestStation = -1;
volatile bool requestStop = false;
volatile int  audioState = 0;   // 0 idle, 1 connecting, 2 playing, 3 failed, 4 paused

uint8_t* rb = nullptr;
uint32_t rbSize = 0;
volatile uint32_t wPos = 0;
volatile uint32_t rPos = 0;
volatile uint32_t nextStart = 0;
volatile uint32_t byteRate = 16000;
volatile bool fetchRun = false;
volatile int  fetchGen = 0;
volatile int  fetchState = 0;
String fetchUrl;
String streamType = "audio/mpeg";
volatile bool paused = false;
volatile bool requestResume = false;
volatile bool seekPending = false;
volatile int  requestSeek = 0;
int behindSec = 0;
struct TitleMark { uint32_t pos; char t[100]; };
TitleMark titleMarks[16];
volatile int titleHead = 0, titleCount = 0;

struct BtDev { String name; String addr; };
std::vector<BtDev> btDevs;
bool kcxFound = false, btLinked = false, speakerOn = true;
bool btEnabled = false;
String btMsg, kcxLine;
i2s_chan_handle_t dac2 = nullptr;
uint32_t dac2Rate = 0;

struct NetReader {
  WiFiClient* s;
  uint8_t buf[512];
  int len = 0, pos = 0;
  uint32_t last = 0;
  int get() {
    if (pos < len) return buf[pos++];
    for (;;) {
      int a = s->available();
      if (a > 0) {
        len = s->read(buf, a < (int)sizeof(buf) ? a : (int)sizeof(buf));
        pos = 0; last = millis();
        if (len > 0) return buf[pos++];
      } else if (!s->connected()) return -1;
      if (millis() - last > 10000) return -1;
      delay(2);
    }
  }
};

void fetchTask(void*);
void serverTask(void*);

// ======================================================================
//  Screen drawing (layout is scaled up to the 3.5" screen)
// ======================================================================
const lgfx::IFont* bigFont(const lgfx::IFont* f) {
  if (KM < 1.2f) return f;
  if (f == &fonts::Font0)                return &fonts::Font2;
  if (f == &fonts::Font2)                return &fonts::FreeSans9pt7b;
  if (f == &fonts::FreeSans9pt7b)        return &fonts::FreeSans12pt7b;
  if (f == &fonts::FreeSansBold9pt7b)    return &fonts::FreeSansBold12pt7b;
  if (f == &fonts::FreeSansOblique9pt7b) return &fonts::FreeSansOblique12pt7b;
  if (f == &fonts::FreeSansBold12pt7b)   return &fonts::FreeSansBold18pt7b;
  if (f == &fonts::FreeSansBold18pt7b)   return &fonts::FreeSansBold24pt7b;
  return f;
}

// Draws in layout units and scales to the real screen
struct Canvas {
  LGFX_Sprite* s = &frame;
  static int X(int v) { return (int)lroundf(v * KX); }
  static int Y(int v) { return (int)lroundf(v * KY); }
  static int R(int v) { int r = (int)lroundf(v * KM); return (r < 1 && v > 0) ? 1 : r; }
  static uint16_t color565(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
  void d() { frameDirty = true; }
  void fillScreen(uint16_t c) { d(); s->fillScreen(c); }
  void fillRect(int x, int y, int w, int h, uint16_t c) { d(); int x0 = X(x), y0 = Y(y); s->fillRect(x0, y0, X(x + w) - x0, Y(y + h) - y0, c); }
  void drawRect(int x, int y, int w, int h, uint16_t c) { d(); int x0 = X(x), y0 = Y(y); s->drawRect(x0, y0, X(x + w) - x0, Y(y + h) - y0, c); }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) { d(); int x0 = X(x), y0 = Y(y); s->fillRoundRect(x0, y0, X(x + w) - x0, Y(y + h) - y0, R(r), c); }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) { d(); int x0 = X(x), y0 = Y(y); s->drawRoundRect(x0, y0, X(x + w) - x0, Y(y + h) - y0, R(r), c); }
  void drawFastHLine(int x, int y, int w, uint16_t c) { fillRect(x, y, w, 1, c); }
  void drawFastVLine(int x, int y, int h, uint16_t c) { fillRect(x, y, 1, h, c); }
  void drawPixel(int x, int y, uint16_t c) { fillRect(x, y, 1, 1, c); }
  void drawLine(int x0, int y0, int x1, int y1, uint16_t c) { d(); s->drawLine(X(x0), Y(y0), X(x1), Y(y1), c); }
  void fillCircle(int x, int y, int r, uint16_t c) { d(); s->fillCircle(X(x), Y(y), R(r), c); }
  void drawCircle(int x, int y, int r, uint16_t c) { d(); s->drawCircle(X(x), Y(y), R(r), c); }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) { d(); s->fillTriangle(X(x0), Y(y0), X(x1), Y(y1), X(x2), Y(y2), c); }
  void fillArc(int x, int y, int r0, int r1, float a0, float a1, uint16_t c) { d(); s->fillArc(X(x), Y(y), R(r0), R(r1), a0, a1, c); }
  void setClipRect(int x, int y, int w, int h) { int x0 = X(x), y0 = Y(y); s->setClipRect(x0, y0, X(x + w) - x0, Y(y + h) - y0); }
  void clearClipRect() { s->clearClipRect(); }
  void startWrite() { s->startWrite(); }
  void endWrite() { s->endWrite(); }
  void setFont(const lgfx::IFont* f) { s->setFont(bigFont(f)); }
  void setTextColor(uint16_t c) { s->setTextColor(c); }
  void setTextColor(uint16_t c, uint16_t bg) { s->setTextColor(c, bg); }
  template <typename T> void setTextDatum(T dt) { s->setTextDatum(dt); }
  void drawString(const String& t, int x, int y) { d(); s->drawString(t, X(x), Y(y)); }
  void drawString(const char* t, int x, int y) { d(); s->drawString(t, X(x), Y(y)); }
  int textWidth(const String& t) { return (int)lroundf(s->textWidth(t) / KX); }
  int textWidth(const char* t) { return (int)lroundf(s->textWidth(t) / KX); }
};
static Canvas tft;

void show() {
  frameDirty = false;
  const uint16_t* src = (const uint16_t*)frame.getBuffer();
  if (!stripe) stripe = (uint16_t*)heap_caps_malloc(LCD_W * STRIPE_ROWS * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!src || !stripe) { frame.pushSprite(0, 0); return; }
  const int W = LCD_W, H = LCD_H;     // real panel, upright: 320 x 480
  lcd.startWrite();
  for (int y0 = 0; y0 < H; y0 += STRIPE_ROWS) {
    for (int py = y0; py < y0 + STRIPE_ROWS; py++) {
      uint16_t* d = stripe + (py - y0) * W;
      if (rot == 0) {        // frame is 320 x 480, same way up as the panel
        memcpy(d, src + py * W, W * 2);
      } else if (rot == 1) { // frame is 480 x 320
        const uint16_t* col = src + py;                    // lx = py
        for (int px = 0; px < W; px++) d[px] = col[(W - 1 - px) * H];     // ly = 319 - px
      } else if (rot == 2) { // frame is 320 x 480, upside down
        const uint16_t* row = src + (H - 1 - py) * W;      // ly = 479 - py
        for (int px = 0; px < W; px++) d[px] = row[W - 1 - px];           // lx = 319 - px
      } else {               // rot 3, frame is 480 x 320
        const uint16_t* col = src + (H - 1 - py);          // lx = 479 - py
        for (int px = 0; px < W; px++) d[px] = col[px * H];               // ly = px
      }
    }
    lcd.pushImage(0, y0, W, STRIPE_ROWS, (const lgfx::swap565_t*)stripe);
    lcd.waitDMA();           // strip fully sent before it's refilled
  }
  lcd.endWrite();
}

void pump() { if (frameDirty) show(); }


// ======================================================================
//  Audio chip (ES8311) set-up - same settings as the Cartoon Portal
// ======================================================================
void esWrite(uint8_t r, uint8_t v) { Wire.beginTransmission(ES8311_ADDR); Wire.write(r); Wire.write(v); Wire.endTransmission(); }

bool initCodec() {
  Wire.begin(I2C_SDA, I2C_SCL, 100000);
  Wire.beginTransmission(ES8311_ADDR);
  if (Wire.endTransmission() != 0) { Wire.end(); return false; }
  esWrite(0x00, 0x1F); delay(20);
  const uint8_t regs[][2] = { {0x00,0x00},{0x00,0x80},{0x01,0x3F},{0x02,0x00},{0x03,0x10},{0x04,0x10},{0x05,0x00},
    {0x06,0x03},{0x07,0x00},{0x08,0xFF},{0x09,0x0C},{0x0A,0x0C},{0x0D,0x01},{0x0E,0x02},
    {0x12,0x00},{0x13,0x10},{0x1C,0x6A},{0x37,0x08},{0x32,DAC_BOOST},{0x31,0x00} };
  for (auto& r : regs) esWrite(r[0], r[1]);
  Wire.end();
  return true;
}

// ======================================================================
//  Built-in start-up chime (made once and kept in the board's flash)
// ======================================================================
bool makeChime() {
  if (!fsOK) return false;
  if (FFat.exists("/chime.wav")) return true;
  const int SR = 22050;
  const int N = SR * 13 / 10;
  File f = FFat.open("/chime.wav", FILE_WRITE);
  if (!f) return false;
  uint8_t h[44];
  auto w32 = [](uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; };
  memcpy(h, "RIFF", 4);         w32(h + 4, 36 + N * 2);
  memcpy(h + 8, "WAVEfmt ", 8); w32(h + 16, 16);
  h[20] = 1; h[21] = 0; h[22] = 1; h[23] = 0;
  w32(h + 24, SR);              w32(h + 28, SR * 2);
  h[32] = 2; h[33] = 0; h[34] = 16; h[35] = 0;
  memcpy(h + 36, "data", 4);    w32(h + 40, N * 2);
  f.write(h, 44);
  const float notes[4] = { 523.25f, 659.25f, 783.99f, 1046.5f };
  const float start[4] = { 0.0f, 0.15f, 0.30f, 0.45f };
  static int16_t buf[256];
  for (int i = 0; i < N; i += 256) {
    int n = min(256, N - i);
    for (int k = 0; k < n; k++) {
      float t = (float)(i + k) / SR, v = 0;
      for (int j = 0; j < 4; j++) {
        float dt = t - start[j];
        if (dt < 0) continue;
        float env = expf(-dt * 3.5f) * (dt < 0.01f ? dt / 0.01f : 1.0f);
        float ph = 2.0f * PI * notes[j] * dt;
        v += env * (sinf(ph) + 0.3f * sinf(2.0f * ph));
      }
      buf[k] = (int16_t)constrain(v * 6000.0f, -32000.0f, 32000.0f);
    }
    f.write((uint8_t*)buf, n * 2);
  }
  f.close();
  return true;
}

// ======================================================================
//  Upload page: put your own logo / sound / station list on the board
// ======================================================================
File upFile;
String upMsg;
bool webOn = false;

String fileInfo(const char* path) {
  if (!fsOK || !FFat.exists(path)) return "<i>not uploaded</i>";
  File f = FFat.open(path);
  String s = String(f.size() / 1024) + " KB";
  f.close();
  return s;
}

void webRoot() {
  String p = F("<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
               "<title>Scorpion Radio</title><style>"
               "body{font-family:sans-serif;background:#05080f;color:#eee;max-width:480px;margin:auto;padding:16px}"
               "h1{color:#50b4ff;font-size:22px;letter-spacing:2px}.box{background:#101a2a;border-radius:10px;padding:14px;margin:12px 0}"
               "input[type=submit],a.btn{background:#1e6ed8;color:#fff;border:0;border-radius:6px;padding:8px 14px;"
               "font-weight:bold;text-decoration:none;display:inline-block;margin-top:8px}"
               ".msg{color:#3cc85a}</style></head><body><h1>SCORPION RADIO</h1>");
  if (upMsg.length()) p += "<p class='msg'>" + upMsg + "</p>";
  p += "<div class='box'><b>Start-up logo</b> (.jpg, not progressive) - " + fileInfo("/logo.jpg") +
       "<form method='POST' action='/upload' enctype='multipart/form-data'>"
       "<input type='file' name='f' accept='.jpg,.jpeg'><br><input type='submit' value='Upload logo'></form></div>";
  p += "<div class='box'><b>Start-up sound</b> (.wav, keep it short) - " + fileInfo("/logo.wav") +
       "<form method='POST' action='/upload' enctype='multipart/form-data'>"
       "<input type='file' name='f' accept='.wav'><br><input type='submit' value='Upload sound'></form></div>";
  p += "<div class='box'><b>Station list</b> (stations.txt, Name|URL per line) - " + fileInfo("/stations.txt") +
       "<form method='POST' action='/upload' enctype='multipart/form-data'>"
       "<input type='file' name='f' accept='.txt'><br><input type='submit' value='Upload stations'></form></div>";
  p += "<div class='box'>Free space: " + String(fsOK ? (unsigned)(FFat.freeBytes() / 1024) : 0) + " KB<br>"
       "<a class='btn' href='/reset'>Go back to built-in logo and chime</a></div>";
  p += F("<p>Changes show next time the radio starts.</p></body></html>");
  web.send(200, "text/html", p);
  upMsg = "";
}

void webUploadData() {
  HTTPUpload& u = web.upload();
  if (u.status == UPLOAD_FILE_START) {
    String n = u.filename; n.toLowerCase();
    String path = (n.endsWith(".jpg") || n.endsWith(".jpeg")) ? "/logo.jpg" :
                  n.endsWith(".wav") ? "/logo.wav" :
                  n.endsWith(".txt") ? "/stations.txt" : "";
    if (fsOK && path.length()) {
      upFile = FFat.open(path, FILE_WRITE);
      upMsg = upFile ? "Saved " + u.filename : String("Couldn't save - memory full?");
    } else upMsg = "Only .jpg, .wav or .txt files please";
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (upFile) upFile.write(u.buf, u.currentSize);
  } else if (u.status == UPLOAD_FILE_END || u.status == UPLOAD_FILE_ABORTED) {
    if (upFile) upFile.close();
    if (u.status == UPLOAD_FILE_ABORTED) upMsg = "Upload stopped part way";
  }
}

void webStart() {
  web.on("/", webRoot);
  web.on("/upload", HTTP_POST, []() { web.sendHeader("Location", "/"); web.send(303); }, webUploadData);
  web.on("/reset", []() {
    if (fsOK) { FFat.remove("/logo.jpg"); FFat.remove("/logo.wav"); }
    upMsg = "Back to the built-in logo and chime";
    web.sendHeader("Location", "/"); web.send(303);
  });
  web.begin();
  MDNS.begin("scorpion-radio");
  webOn = true;
  Serial.println("Upload page: http://" + WiFi.localIP().toString());
}

// ======================================================================
//  Audio task
// ======================================================================
uint32_t shiftWindow() {
  uint32_t w = SHIFT_SECONDS * byteRate;
  uint32_t m = rbSize > 262144 ? rbSize - 131072 : rbSize / 2;
  return w < m ? w : m;
}

uint32_t clampPos(uint32_t p) {
  uint32_t w = wPos, win = shiftWindow();
  uint32_t oldest = w > win ? w - win : 0;
  if ((int32_t)(p - oldest) < 0) p = oldest;
  if ((int32_t)(p - w) > 0) p = w;
  return p;
}

uint32_t playPos() {
  if (audioState == 2) return rPos - audio.inBufferFilled();
  return rPos;
}

String localUrl() {
  xSemaphoreTake(stMux, portMAX_DELAY);
  String t = streamType;
  xSemaphoreGive(stMux);
  t.toLowerCase();
  const char* ext = ".mp3";
  if (t.indexOf("aac") >= 0 || t.indexOf("mp4") >= 0) ext = ".aac";
  else if (t.indexOf("ogg") >= 0 || t.indexOf("opus") >= 0) ext = ".ogg";
  else if (t.indexOf("flac") >= 0) ext = ".flac";
  return String("http://127.0.0.1:") + LOCAL_PORT + "/stream" + ext;
}

void playFrom(uint32_t from) {
  nextStart = from;
  rPos = from;
  audioState = 1;
  bool ok = audio.connecttohost(localUrl().c_str());
  audioState = ok ? 2 : 3;
}

void audioTask(void*) {
  for (;;) {
    int req = requestStation;
    if (req >= 0) {
      requestStation = -1;
      audio.stopSong();
      paused = false; seekPending = false; requestResume = false;
      fetchRun = false;
      uint32_t t = millis();
      while ((fetchState == 1 || fetchState == 2) && millis() - t < 3000) vTaskDelay(10);
      String url;
      xSemaphoreTake(stMux, portMAX_DELAY);
      if (req < (int)stations.size()) url = stations[req].url;
      xSemaphoreGive(stMux);
      if (!url.length()) { audioState = 3; continue; }
      static bool helpersStarted = false;
      if (rb && !helpersStarted) {
        helpersStarted = true;
        xTaskCreatePinnedToCore(fetchTask,  "fetch",  12288, nullptr, 2, nullptr, 0);
        xTaskCreatePinnedToCore(serverTask, "server", 6144,  nullptr, 2, nullptr, 0);
      }
      if (!rb) {
        audioState = 1;
        bool ok = audio.connecttohost(url.c_str());
        audioState = ok ? 2 : 3;
        continue;
      }
      wPos = 0; rPos = 0; nextStart = 0; titleCount = 0; byteRate = 16000;
      xSemaphoreTake(stMux, portMAX_DELAY);
      fetchUrl = url;
      xSemaphoreGive(stMux);
      fetchGen++;
      fetchState = 1;
      fetchRun = true;
      audioState = 1;
      t = millis();
      while (wPos < 12000 && fetchState != 3 && requestStation < 0 && millis() - t < 15000) vTaskDelay(20);
      if (requestStation >= 0) continue;
      if (wPos < 12000) { audioState = 3; continue; }
      playFrom(0);
    }
    if (requestStop) {
      requestStop = false;
      uint32_t p = playPos();
      audio.stopSong();
      vTaskDelay(30);
      if (rb) { nextStart = rPos = clampPos(p); paused = true; }
      audioState = 4;
    }
    if (requestResume) {
      requestResume = false;
      if (paused && rb) { paused = false; playFrom(clampPos(rPos)); }
    }
    if (seekPending) {
      seekPending = false;
      if (rb && wPos > 0) {
        uint32_t p = playPos();
        audio.stopSong();
        vTaskDelay(30);
        paused = false;
        playFrom(clampPos(p + (int32_t)(requestSeek * (int32_t)byteRate)));
      }
    }
    audio.loop();
    if (audioState == 2 && !audio.isRunning()) audioState = 3;
    if (audioState == 2 && rb && fetchState == 3 && wPos == rPos) audioState = 3;
    vTaskDelay(1);
  }
}

// ======================================================================
//  Rewind: download task and local player link
// ======================================================================
void ringWrite(const uint8_t* d, int n) {
  uint32_t idx = wPos % rbSize;
  uint32_t first = (uint32_t)n < rbSize - idx ? (uint32_t)n : rbSize - idx;
  memcpy(rb + idx, d, first);
  if (first < (uint32_t)n) memcpy(rb, d + first, n - first);
  wPos += n;
}

String readHdrLine(Client& c, uint32_t timeoutMs) {
  String s;
  uint32_t t = millis();
  while (millis() - t < timeoutMs) {
    if (c.available()) {
      char ch = c.read();
      if (ch == '\n') break;
      if (ch != '\r' && s.length() < 512) s += ch;
    } else if (!c.connected()) break;
    else vTaskDelay(2);
  }
  s.trim();
  return s;
}

void appendCp(String& out, uint32_t cp);

String utf8Plain(const char* s) {
  String out;
  const uint8_t* p = (const uint8_t*)s;
  while (*p) {
    uint32_t c = *p++;
    if (c >= 0xC0) {
      int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : 1;
      c &= (0x3F >> extra);
      for (int k = 0; k < extra && *p; k++) c = (c << 6) | (*p++ & 0x3F);
    }
    appendCp(out, c);
  }
  return out;
}

void addTitleMark(uint32_t pos, const String& title) {
  portENTER_CRITICAL(&infoMux);
  int i = titleHead;
  titleMarks[i].pos = pos;
  strlcpy(titleMarks[i].t, title.c_str(), sizeof(titleMarks[i].t));
  titleHead = (i + 1) % 16;
  if (titleCount < 16) titleCount++;
  portEXIT_CRITICAL(&infoMux);
}

void readMeta(Client& c) {
  static char meta[4081];
  uint32_t t = millis();
  while (!c.available() && c.connected() && millis() - t < 5000) vTaskDelay(2);
  int len = c.read();
  if (len <= 0) return;
  len *= 16;
  int got = 0;
  t = millis();
  while (got < len && millis() - t < 5000) {
    if (c.available()) { int n = c.read((uint8_t*)meta + got, len - got); if (n > 0) got += n; }
    else if (!c.connected()) break;
    else vTaskDelay(2);
  }
  meta[got] = 0;
  char* p = strstr(meta, "StreamTitle='");
  if (!p) return;
  p += 13;
  char* e = strstr(p, "';");
  if (!e) e = strrchr(p, '\'');
  if (e) *e = 0;
  addTitleMark(wPos, utf8Plain(p));
}

bool streamFrom(String url, int gen) {
  for (int hop = 0; hop < 6; hop++) {
    bool https = url.startsWith("https://");
    if (!https && !url.startsWith("http://")) return false;
    String rest = url.substring(https ? 8 : 7);
    int sl = rest.indexOf('/');
    String hp = sl < 0 ? rest : rest.substring(0, sl);
    String path = sl < 0 ? String("/") : rest.substring(sl);
    int co = hp.indexOf(':');
    String host = co < 0 ? hp : hp.substring(0, co);
    uint16_t port = co < 0 ? (https ? 443 : 80) : hp.substring(co + 1).toInt();

    WiFiClient plain;
    WiFiClientSecure tls;
    tls.setInsecure();
    Client& c = https ? (Client&)tls : (Client&)plain;
    if (!c.connect(host.c_str(), port)) { Serial.printf("stream: can't reach %s\n", host.c_str()); return false; }
    c.print(String("GET ") + path + " HTTP/1.0\r\nHost: " + host +
            "\r\nUser-Agent: ScorpionRadio/1.0\r\nIcy-MetaData: 1\r\nAccept: */*\r\nConnection: close\r\n\r\n");

    String st = readHdrLine(c, 8000);
    int sp = st.indexOf(' ');
    int code = sp > 0 ? st.substring(sp + 1).toInt() : 0;
    String loc, ctype;
    int metaint = 0, br = 0;
    for (;;) {
      String h = readHdrLine(c, 5000);
      if (!h.length()) break;
      int k = h.indexOf(':');
      if (k < 0) continue;
      String key = h.substring(0, k); key.toLowerCase();
      String v = h.substring(k + 1); v.trim();
      if (key == "location") loc = v;
      else if (key == "content-type") { ctype = v; ctype.toLowerCase(); }
      else if (key == "icy-metaint") metaint = v.toInt();
      else if (key == "icy-br") br = v.toInt();
    }
    Serial.printf("stream: %s -> %d %s\n", host.c_str(), code, ctype.c_str());
    if (code >= 300 && code < 400 && loc.length()) {
      c.stop();
      if (loc.startsWith("/")) loc = String(https ? "https://" : "http://") + hp + loc;
      url = loc;
      continue;
    }
    if (code != 200) { c.stop(); return false; }

    String lp = path; lp.toLowerCase();
    int q = lp.indexOf('?');
    if (q >= 0) lp = lp.substring(0, q);
    if (ctype.indexOf("vnd.apple") >= 0 || lp.endsWith(".m3u8")) { c.stop(); return false; }
    if (ctype.indexOf("mpegurl") >= 0 || ctype.indexOf("scpls") >= 0 || lp.endsWith(".m3u") || lp.endsWith(".pls")) {
      String next;
      uint32_t t = millis();
      while (millis() - t < 6000 && !next.length()) {
        String line = readHdrLine(c, 3000);
        if (!line.length() && !c.connected() && !c.available()) break;
        int h = line.indexOf("http");
        if (h >= 0) next = line.substring(h);
      }
      c.stop();
      if (!next.length()) return false;
      url = next;
      continue;
    }
    if (ctype.startsWith("text/")) { c.stop(); return false; }
    if (!ctype.length()) {
      if (lp.endsWith(".aac")) ctype = "audio/aac";
      else if (lp.endsWith(".ogg") || lp.endsWith(".opus")) ctype = "audio/ogg";
      else if (lp.endsWith(".flac")) ctype = "audio/flac";
      else ctype = "audio/mpeg";
    }
    xSemaphoreTake(stMux, portMAX_DELAY);
    streamType = ctype;
    xSemaphoreGive(stMux);
    if (br > 0 && br < 1000) byteRate = br * 125;
    fetchState = 2;

    static uint8_t buf[1024];
    int metaLeft = metaint;
    uint32_t last = millis();
    while (fetchRun && gen == fetchGen) {
      int a = c.available();
      if (a <= 0) {
        if (!c.connected() || millis() - last > 10000) break;
        vTaskDelay(2);
        continue;
      }
      int want = a > 1024 ? 1024 : a;
      if (metaint && want > metaLeft) want = metaLeft;
      int n = c.read(buf, want);
      if (n <= 0) { vTaskDelay(2); continue; }
      last = millis();
      ringWrite(buf, n);
      if (metaint) {
        metaLeft -= n;
        if (metaLeft <= 0) { readMeta(c); metaLeft = metaint; }
      }
    }
    c.stop();
    return true;
  }
  return false;
}

void fetchTask(void*) {
  for (;;) {
    if (!fetchRun) {
      if (fetchState != 3) fetchState = 0;
      vTaskDelay(20);
      continue;
    }
    int gen = fetchGen;
    xSemaphoreTake(stMux, portMAX_DELAY);
    String url = fetchUrl;
    xSemaphoreGive(stMux);
    int fails = 0;
    while (fetchRun && gen == fetchGen) {
      uint32_t before = wPos;
      streamFrom(url, gen);
      if (!fetchRun || gen != fetchGen) break;
      if (wPos - before > 65536) fails = 0; else fails++;
      if (fails >= 4) { fetchState = 3; fetchRun = false; break; }
      vTaskDelay(1500);
    }
    if (fetchState != 3) fetchState = 0;
  }
}

void serverTask(void*) {
  WiFiServer srv(LOCAL_PORT);
  bool begun = false;
  WiFiClient cl;
  uint32_t pos = 0;
  for (;;) {
    if (!begun) {
      if (WiFi.status() == WL_CONNECTED) { srv.begin(); srv.setNoDelay(true); begun = true; }
      else { vTaskDelay(200); continue; }
    }
    WiFiClient n = srv.accept();
    if (n) {
      cl.stop();
      cl = n;
      uint32_t t = millis();
      int nl = 0;
      while (millis() - t < 1500 && nl < 2) {
        if (cl.available()) { char ch = cl.read(); if (ch == '\n') nl++; else if (ch != '\r') nl = 0; }
        else vTaskDelay(2);
      }
      xSemaphoreTake(stMux, portMAX_DELAY);
      String ct = streamType;
      xSemaphoreGive(stMux);
      cl.print("HTTP/1.0 200 OK\r\nContent-Type: " + ct + "\r\nConnection: close\r\n\r\n");
      pos = nextStart;
    }
    if (cl && cl.connected() && rb) {
      uint32_t w = wPos, win = shiftWindow();
      uint32_t avail = w - pos;
      if (avail < 0x80000000 && avail > win + 65536) { pos = w - win; avail = win; }
      if (avail > 0 && avail < 0x80000000) {
        uint32_t idx = pos % rbSize;
        uint32_t chunk = avail < 2048 ? avail : 2048;
        if (chunk > rbSize - idx) chunk = rbSize - idx;
        int sent = cl.write(rb + idx, chunk);
        if (sent > 0) { pos += sent; rPos = pos; }
        else vTaskDelay(5);
      } else vTaskDelay(5);
    } else vTaskDelay(10);
  }
}

// ======================================================================
//  Bluetooth
// ======================================================================
void dac2Begin() {
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  cc.auto_clear = true;
  if (i2s_new_channel(&cc, &dac2, NULL) != ESP_OK) { dac2 = nullptr; return; }
  i2s_std_config_t sc = {
    .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(44100),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = I2S_GPIO_UNUSED,
      .bclk = (gpio_num_t)DAC2_BCK,
      .ws   = (gpio_num_t)DAC2_WS,
      .dout = (gpio_num_t)DAC2_DIN,
      .din  = I2S_GPIO_UNUSED,
      .invert_flags = { false, false, false },
    },
  };
  if (i2s_channel_init_std_mode(dac2, &sc) != ESP_OK) { i2s_del_channel(dac2); dac2 = nullptr; return; }
  i2s_channel_enable(dac2);
  dac2Rate = 44100;
}

void dac2Write(int32_t* buf, size_t words) {
  if (!dac2 || !words) return;
  uint32_t sr = audio.getSampleRate();
  if (sr >= 8000 && sr <= 96000 && sr != dac2Rate) {
    i2s_channel_disable(dac2);
    i2s_std_clk_config_t ck = I2S_STD_CLK_DEFAULT_CONFIG(sr);
    i2s_channel_reconfig_std_clock(dac2, &ck);
    i2s_channel_enable(dac2);
    dac2Rate = sr;
  }
  size_t done = 0;
  i2s_channel_write(dac2, buf, words * 4, &done, 0);
}

void audio_process_i2s(int32_t* outBuff, int16_t validSamples, bool* continueI2S) {
  dac2Write(outBuff, validSamples);
}

void audio_process_i2s(int16_t* outBuff, uint16_t validSamples, uint8_t bitsPerSample, uint8_t channels, bool* continueI2S) {
  static int32_t tmp[256];
  uint32_t total = (uint32_t)validSamples * 2;
  for (uint32_t i = 0; i < total; i += 256) {
    uint32_t n = total - i < 256 ? total - i : 256;
    for (uint32_t k = 0; k < n; k++) tmp[k] = (int32_t)outBuff[i + k] << 16;
    dac2Write(tmp, n);
  }
}

void kcxSend(const String& cmd) {
  if (!BT_FITTED) return;
  Serial1.print(cmd);
  Serial1.print("\r\n");
  Serial.println("KCX <- " + cmd);
}

void drawBt();

void kcxPoll() {
  if (!BT_FITTED || !btEnabled) return;
  bool changed = false;
  while (Serial1.available()) {
    char c = Serial1.read();
    if (c == '\n') {
      String l = kcxLine;
      kcxLine = "";
      l.trim();
      if (!l.length()) continue;
      Serial.println("KCX -> " + l);
      if (l.startsWith("OK+") && !kcxFound) { kcxFound = true; changed = true; }
      if (l.startsWith("MacAdd:")) {
        int comma = l.indexOf(',');
        String addr = l.substring(7, comma > 0 ? comma : l.length());
        int ni = l.indexOf("Name:");
        String name = ni > 0 ? utf8Plain(l.substring(ni + 5).c_str()) : addr;
        bool have = false;
        for (auto& d : btDevs) if (d.addr == addr) have = true;
        if (!have && btDevs.size() < 5) { btDevs.push_back({ name, addr }); changed = true; }
        kcxFound = true;
      }
    } else if (c >= 32 && c < 127 && kcxLine.length() < 160) kcxLine += c;
  }
  bool link = digitalRead(KCX_LINK) == HIGH;
  if (link != btLinked) { btLinked = link; changed = true; if (link) btMsg = "Connected!"; }
  if (changed && screen == SCR_BT) drawBt();
}

void startBtHardware() {
  static bool started = false;
  if (started || !BT_FITTED) return;
  started = true;
  pinMode(KCX_LINK, INPUT_PULLDOWN);
  Serial1.begin(115200, SERIAL_8N1, KCX_RX_PIN, KCX_TX_PIN);
  kcxSend("AT+");
  dac2Begin();
}

void setSpeaker(bool on) {
  speakerOn = on;
  prefs.putBool("spk", on);
  digitalWrite(PIN_AMP_EN, on ? LOW : HIGH);
}

void onAudioEvent(Audio::msg_t m) {
  if (!m.msg) return;
  switch (m.e) {
    case Audio::evt_streamtitle:
      portENTER_CRITICAL(&infoMux);
      strlcpy(streamTitle, m.msg, sizeof(streamTitle));
      portEXIT_CRITICAL(&infoMux);
      titleChanged = true;
      break;
    case Audio::evt_bitrate:
      bitrateKbps = atoi(m.msg) / 1000;
      if (atoi(m.msg) >= 16000) byteRate = atoi(m.msg) / 8;
      bitrateChanged = true;
      break;
    default:
      Serial.printf("audio %s: %s\n", m.s ? m.s : "", m.msg);
      break;
  }
}

String getTitle() {
  char buf[160];
  portENTER_CRITICAL(&infoMux);
  memcpy(buf, streamTitle, sizeof(buf));
  portEXIT_CRITICAL(&infoMux);
  buf[159] = 0;
  return String(buf);
}

// ======================================================================
//  Themes
// ======================================================================
uint16_t c565(uint32_t rgb) { return tft.color565((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }

uint32_t mix(uint32_t a, uint32_t b, int pct) {
  int r = (((a >> 16) & 0xFF) * (100 - pct) + ((b >> 16) & 0xFF) * pct) / 100;
  int g = (((a >> 8) & 0xFF) * (100 - pct) + ((b >> 8) & 0xFF) * pct) / 100;
  int bl = ((a & 0xFF) * (100 - pct) + (b & 0xFF) * pct) / 100;
  return (r << 16) | (g << 8) | bl;
}

void applyTheme(int i) {
  themeIdx = constrain(i, 0, THEME_COUNT - 1);
  const Theme& t = THEMES[themeIdx];
  R_CAB = c565(t.cab);       R_CAB2 = c565(t.cab2);         R_PAT = c565(t.pat);
  R_CHROME = c565(t.chrome); R_CHROME_DK = c565(t.chromeDk); R_ICON = c565(t.icon);
  R_LCD = c565(t.lcd);       R_AMBER = c565(t.txt);         R_AMBER_DIM = c565(t.dim);
  R_ROW2 = c565(mix(t.lcd, t.txt, 9));
  R_DIAL = c565(t.dial);     R_INK = c565(t.ink);           R_NEEDLE = c565(t.needle);
  R_PLAY = c565(t.play);     R_LABEL = c565(t.label);
  R_GROOVE = c565(mix(t.ink, 0xFFFFFF, 14));
  R_SHINE  = c565(mix(t.ink, 0xFFFFFF, 42));
  int lum = (((t.dial >> 16) & 0xFF) * 3 + ((t.dial >> 8) & 0xFF) * 6 + (t.dial & 0xFF)) / 10;
  R_DIALTXT = lum > 140 ? c565(0x141414) : c565(0xF0F0F0);
  const uint32_t rbc[6] = { 0xFF2A2A, 0xFF9A00, 0xFFE600, 0x2AE05A, 0x2A9AFF, 0xB04AFF };
  for (int k = 0; k < 6; k++) RAINBOW[k] = c565(rbc[k]);
}

void cabFill(int x, int y, int w, int h) {
  tft.fillRect(x, y, w, h, R_CAB);
  int p = THEMES[themeIdx].pattern;
  if (p == PAT_NONE) return;
  tft.setClipRect(x, y, w, h);
  switch (p) {
    case PAT_WOOD:
      for (int yy = y; yy < y + h; yy++) {
        int k = (yy * 37) % 17;
        if (k < 3) tft.drawFastHLine(x, yy, w, R_PAT);
        else if (k == 5) tft.drawFastHLine(x + (yy * 29) % 120, yy, 90, R_CAB2);
      }
      break;
    case PAT_GRID:
      for (int gx = x - (x % 20); gx < x + w; gx += 20) tft.drawFastVLine(gx, y, h, R_PAT);
      for (int gy = y - (y % 20); gy < y + h; gy += 20) tft.drawFastHLine(x, gy, w, R_PAT);
      break;
    case PAT_DOTS:
      for (int gy = y - (y % 16) - 16; gy < y + h + 16; gy += 16)
        for (int gx = x - (x % 16) - 16; gx < x + w + 16; gx += 16)
          tft.fillCircle(gx + ((gy / 16) % 2) * 8, gy, 2, R_PAT);
      break;
    case PAT_RAIN:
      for (int c = x - (x % 10); c < x + w; c += 10) {
        int off = (c * 53) % 40;
        for (int s = ((y - off) / 40) * 40 + off - 40; s < y + h; s += 40) tft.drawFastVLine(c, s, 14, R_PAT);
      }
      break;
    case PAT_STRIPES:
      for (int gy = y - (y % 24); gy < y + h; gy += 24) tft.fillRect(x, gy, w, 12, R_PAT);
      break;
    case PAT_DIAG:
    case PAT_RAINBOW: {
      int step = (p == PAT_DIAG) ? 14 : 12;
      int d0 = x + y - ((x + y) % step);
      for (int d = d0; d < x + w + y + h; d += step) {
        uint16_t col = (p == PAT_DIAG) ? R_PAT : RAINBOW[(d / step) % 6];
        tft.drawLine(d - y, y, d - y - h, y + h, col);
        if (p == PAT_DIAG) tft.drawLine(d - y + 1, y, d - y - h + 1, y + h, col);
      }
      break;
    }
    case PAT_BRUSHED:
      for (int yy = y; yy < y + h; yy++) if ((yy * 29) % 7 < 2) tft.drawFastHLine(x, yy, w, R_PAT);
      break;
    case PAT_GRILLE:
      for (int gy = y - (y % 6); gy < y + h; gy += 6)
        for (int gx = x - (x % 6) + ((gy / 6) % 2) * 3; gx < x + w; gx += 6)
          tft.fillRect(gx, gy, 2, 2, R_PAT);
      break;
    case PAT_CLOTH:
      for (int yy = y - (y % 3); yy < y + h; yy += 3) tft.drawFastHLine(x, yy, w, R_PAT);
      for (int xx = x - (x % 6); xx < x + w; xx += 6) tft.drawFastVLine(xx, y, h, R_PAT);
      break;
    case PAT_SLOTS:
      for (int gy = y - (y % 22) - 22; gy < y + h; gy += 22)
        for (int gx = x - (x % 8); gx < x + w; gx += 8)
          tft.fillRoundRect(gx, gy + 3, 3, 16, 1, R_PAT);
      break;
    case PAT_LEATHER:
      tft.startWrite();
      for (int yy = y; yy < y + h; yy += 2)
        for (int xx = x; xx < x + w; xx += 2) {
          uint32_t hsh = (uint32_t)xx * 73856093u ^ (uint32_t)yy * 19349663u;
          if (((hsh >> 7) % 5) == 0) tft.drawPixel(xx, yy, R_PAT);
        }
      tft.endWrite();
      break;
    case PAT_CHECKER:
      for (int gy = y - (y % 16); gy < y + h; gy += 16)
        for (int gx = x - (x % 16); gx < x + w; gx += 16)
          if (((gx / 16) + (gy / 16)) % 2) tft.fillRect(gx, gy, 16, 16, R_PAT);
      break;
  }
  tft.clearClipRect();
}

// ======================================================================
//  Touch + rotation
// ======================================================================
bool readTouch(int32_t* x, int32_t* y) {
  int32_t px, py;
  if (!lcd.getTouch(&px, &py)) return false;            // upright panel coordinates
  if (TOUCH_FLIP) { px = LCD_W - 1 - px; py = LCD_H - 1 - py; }
  int32_t lx = px, ly = py;                             // turn them to match the picture
  if (rot == 1)      { lx = py;             ly = LCD_W - 1 - px; }
  else if (rot == 2) { lx = LCD_W - 1 - px; ly = LCD_H - 1 - py; }
  else if (rot == 3) { lx = LCD_H - 1 - py; ly = px; }
  px = lx; py = ly;
  *x = constrain((int32_t)(px / KX), (int32_t)0, (int32_t)(SW - 1));
  *y = constrain((int32_t)(py / KY), (int32_t)0, (int32_t)(SH - 1));
  return true;
}

void applyRotation() {
  lcd.setRotation(0);                 // panel always upright - turning is done in show()
  PW = (rot & 1) ? LCD_H : LCD_W;
  PH = (rot & 1) ? LCD_W : LCD_H;
  land = PW > PH;
  SW = land ? 320 : 240;
  SH = land ? 240 : 320;
  KX = (float)PW / SW;
  KY = (float)PH / SH;
  KM = KX < KY ? KX : KY;
  LST_H = SH - LST_Y;
  frame.deleteSprite();
  frame.setPsram(true);
  frame.setColorDepth(16);
  if (!frame.createSprite(PW, PH)) Serial.println("Screen buffer: not enough memory");
  frame.fillScreen(TFT_BLACK);
  frameDirty = true;
}

// ======================================================================
//  Drawing helpers
// ======================================================================
bool hit(int tx, int ty, int x, int y, int w, int h) { return tx >= x && tx < x + w && ty >= y && ty < y + h; }

void button(int x, int y, int w, int h, const char* label, uint16_t bg, uint16_t fg,
            const lgfx::IFont* f = &fonts::FreeSansBold9pt7b) {
  tft.fillRoundRect(x, y, w, h, 7, bg);
  tft.setFont(f);
  tft.setTextColor(fg, bg);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.drawString(label, x + w / 2, y + h / 2 + 1);
}

String fitTo(Canvas& g, String s, int maxW) {
  if (g.textWidth(s) <= maxW) return s;
  while (s.length() && g.textWidth(s + "...") > maxW) s.remove(s.length() - 1);
  return s + "...";
}

String fit(String s, int maxW) { return fitTo(tft, s, maxW); }

std::vector<String> wrapText(const String& text, int maxW, int maxLines) {
  std::vector<String> out;
  String line;
  int start = 0, len = text.length();
  while (start < len) {
    int sp = text.indexOf(' ', start);
    if (sp < 0) sp = len;
    String word = text.substring(start, sp);
    start = sp + 1;
    if (!word.length()) continue;
    String test = line.length() ? line + " " + word : word;
    if (tft.textWidth(test) <= maxW) { line = test; continue; }
    if (line.length()) out.push_back(line);
    while (word.length() > 1 && tft.textWidth(word) > maxW) {
      int n = word.length();
      while (n > 1 && tft.textWidth(word.substring(0, n)) > maxW) n--;
      out.push_back(word.substring(0, n));
      word = word.substring(n);
    }
    line = word;
  }
  if (line.length()) out.push_back(line);
  if ((int)out.size() > maxLines) {
    out.resize(maxLines);
    String& l = out.back();
    while (l.length() && tft.textWidth(l + "...") > maxW) l.remove(l.length() - 1);
    l += "...";
  }
  return out;
}

void drawHeader(const char* title, const char* rightBtn) {
  tft.fillRect(0, 0, SW, 34, C_PANEL);
  tft.drawFastHLine(0, 34, SW, C_ACCENT);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextColor(C_ACCENT, C_PANEL);
  tft.setTextDatum(lgfx::textdatum_t::middle_left);
  tft.drawString(title, 8, 17);
  if (rightBtn) button(SW - 68, 4, 64, 26, rightBtn, C_KEY, C_TEXT, &fonts::Font2);
}

void drawBars(int x, int y, int rssi, uint16_t on, uint16_t off) {
  int lvl = rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : rssi > -85 ? 1 : 0;
  for (int i = 0; i < 4; i++) {
    int h = 4 + i * 3;
    tft.fillRect(x + i * 5, y + 14 - h, 3, h, i < lvl ? on : off);
  }
}

void drawLock(int x, int y, uint16_t col) {
  tft.drawRoundRect(x + 2, y, 6, 8, 3, col);
  tft.fillRect(x, y + 5, 10, 8, col);
}

int batteryPercent() {
  uint32_t mv = analogReadMilliVolts(PIN_BAT) * 2;
  if (mv < 2500) return -1;
  int p = (int)(((int)mv - 3300) * 100 / (4200 - 3300));
  return constrain(p, 0, 100);
}

// ======================================================================
//  Splash screen
// ======================================================================
bool jpegSize(fs::FS& fs, const char* path, int& w, int& h, bool& progressive) {
  File f = fs.open(path);
  if (!f) return false;
  if (f.read() != 0xFF || f.read() != 0xD8) { f.close(); return false; }
  while (f.available()) {
    int c = f.read();
    if (c != 0xFF) continue;
    int m = f.read();
    while (m == 0xFF) m = f.read();
    if (m < 0) break;
    if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
    int len = (f.read() << 8) | f.read();
    if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
      f.read();
      h = (f.read() << 8) | f.read();
      w = (f.read() << 8) | f.read();
      progressive = (m == 0xC2);
      f.close();
      return w > 0 && h > 0;
    }
    if (len < 2) break;
    f.seek(f.position() + len - 2);
  }
  f.close();
  return false;
}

// built-in start screen in the style of the Scorpion Technologies logo
void drawBuiltinLogo() {
  uint16_t B1 = tft.color565(10, 40, 90), B2 = tft.color565(30, 110, 220), B3 = tft.color565(90, 190, 255);
  uint16_t SILVER = tft.color565(220, 226, 236);
  int cx = SW / 2, ty = land ? 100 : 150;
  // circuit lines coming in from both sides
  const int rows[4] = { -80, -64, 78, 94 };
  for (int k = 0; k < 4; k++) {
    if (land && k >= 2) break;
    int y = ty + rows[k], len = 40 + k * 12, dy = (k % 2) ? 10 : -10;
    tft.drawFastHLine(0, y, len, B2);
    tft.drawLine(len, y, len + 12, y + dy, B2);
    tft.fillCircle(len + 12, y + dy, 2, B3);
    tft.drawFastHLine(SW - len, y, len, B2);
    tft.drawLine(SW - len - 1, y, SW - len - 13, y + dy, B2);
    tft.fillCircle(SW - len - 13, y + dy, 2, B3);
  }
  // glowing rings
  int ry = ty - 52;
  tft.drawCircle(cx, ry, 26, B1);
  tft.drawCircle(cx, ry, 25, B1);
  tft.drawCircle(cx, ry, 20, B2);
  tft.drawCircle(cx, ry, 14, B3);
  tft.fillCircle(cx, ry, 5, B3);
  // SCORPION in silver with a blue glow
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setFont(&fonts::FreeSansBold18pt7b);
  tft.setTextColor(B1);
  tft.drawString("SCORPION", cx - 2, ty); tft.drawString("SCORPION", cx + 2, ty);
  tft.drawString("SCORPION", cx, ty - 2); tft.drawString("SCORPION", cx, ty + 2);
  tft.setTextColor(B2);
  tft.drawString("SCORPION", cx - 1, ty); tft.drawString("SCORPION", cx + 1, ty);
  tft.setTextColor(SILVER);
  tft.drawString("SCORPION", cx, ty);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextColor(B3);
  tft.drawString("T E C H N O L O G I E S", cx, ty + 32);
  tft.setFont(&fonts::FreeSansOblique9pt7b);
  tft.setTextColor(C_DIM);
  tft.drawString("Internet Radio", cx, ty + 56);
}

void splash() {
  tft.fillScreen(TFT_BLACK);
  int cx = SW / 2;
  bool logo = false;
  fs::FS* lfs = nullptr;
  const char* lpath = nullptr;
  if (fsOK && FFat.exists("/logo.jpg")) { lfs = &FFat; lpath = "/logo.jpg"; }
  else if (sdOK && SD_MMC.exists("/Logo/logo.jpg")) { lfs = &SD_MMC; lpath = "/Logo/logo.jpg"; }
  if (lfs) {
    int w = 0, h = 0; bool prog = false;
    if (jpegSize(*lfs, lpath, w, h, prog)) {
      float s = min((float)PW / w, (float)PH / h);
      int dw = (int)(w * s), dh = (int)(h * s);
      logo = frame.drawJpgFile(*lfs, lpath, (PW - dw) / 2, (PH - dh) / 2, dw, dh, 0, 0, s, s);
      frameDirty = true;
      Serial.printf("logo %dx%d scale %.2f %s\n", w, h, s, prog ? "(progressive JPG - not supported)" : "");
    }
  }
  if (!logo) drawBuiltinLogo();
  uint16_t BAR = tft.color565(30, 110, 220);
  tft.drawRoundRect(cx - 80, SH - 40, 160, 10, 4, C_DIM);
  show();

  bool sound = false;
  fs::FS* wfs = nullptr;
  const char* wav = nullptr;
  if (fsOK && FFat.exists("/logo.wav")) { wfs = &FFat; wav = "/logo.wav"; }
  else if (sdOK && SD_MMC.exists("/Logo/logo.wav")) { wfs = &SD_MMC; wav = "/Logo/logo.wav"; }
  else if (fsOK && FFat.exists("/chime.wav")) { wfs = &FFat; wav = "/chime.wav"; }
  if (wav) sound = audio.connecttoFS(*wfs, wav);

  uint32_t t0 = millis();
  for (int i = 0; i <= 156; i += 4) {
    tft.fillRoundRect(cx - 78, SH - 38, i, 6, 3, BAR);
    if (i % 16 == 0 || i == 156) show();
    uint32_t t = millis();
    while (millis() - t < 16) { if (sound) audio.loop(); delay(1); }
  }
  while (sound && audio.isRunning() && millis() - t0 < 8000) { audio.loop(); delay(1); }
  if (sound) audio.stopSong();
  delay(300);
}

// ======================================================================
//  Wi-Fi list screen
// ======================================================================
const int NET_Y = 52, NET_ROWH = 36;
int netRows() { return land ? 4 : 6; }

void drawWifi() {
  tft.fillScreen(C_BG);
  drawHeader("Choose Wi-Fi", WiFi.status() == WL_CONNECTED ? "Back" : nullptr);

  tft.setFont(&fonts::Font2);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(wifiMsg.length() ? C_BAD : C_DIM, C_BG);
  tft.drawString(wifiMsg.length() ? wifiMsg : String("Tap your network"), SW / 2, 43);

  if (nets.empty()) {
    tft.setFont(&fonts::FreeSans9pt7b);
    tft.setTextColor(C_DIM, C_BG);
    tft.drawString("No networks found", SW / 2, SH / 2 - 20);
    tft.drawString("Tap Rescan", SW / 2, SH / 2 + 4);
  }
  int rows = netRows();
  for (int r = 0; r < rows; r++) {
    int idx = netPage * rows + r;
    if (idx >= (int)nets.size()) break;
    int y = NET_Y + r * NET_ROWH;
    uint16_t bg = (nets[idx].ssid == wifiSsid) ? C_ACCENT_DK : (r % 2 ? C_BG : C_PANEL2);
    tft.fillRect(0, y, SW, NET_ROWH, bg);
    tft.setFont(&fonts::FreeSans9pt7b);
    tft.setTextColor(C_TEXT, bg);
    tft.setTextDatum(lgfx::textdatum_t::middle_left);
    tft.drawString(fit(nets[idx].ssid, SW - 70), 8, y + NET_ROWH / 2);
    if (!nets[idx].open) drawLock(SW - 48, y + 11, C_DIM);
    drawBars(SW - 30, y + 10, nets[idx].rssi, C_ACCENT, C_KEY);
  }
  int pages = max(1, (int)((nets.size() + rows - 1) / rows));
  int by = SH - 42;
  button(4,           by, 70, 38, "< Prev", netPage > 0 ? C_KEY : C_PANEL, netPage > 0 ? C_TEXT : C_DIM);
  button(SW / 2 - 42, by, 84, 38, "Rescan", C_ACCENT, TFT_BLACK);
  button(SW - 74,     by, 70, 38, "Next >", netPage < pages - 1 ? C_KEY : C_PANEL, netPage < pages - 1 ? C_TEXT : C_DIM);
}

void scanNetworks() {
  tft.fillScreen(C_BG);
  drawHeader("Choose Wi-Fi", nullptr);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(C_TEXT, C_BG);
  tft.drawString("Scanning...", SW / 2, SH / 2 - 10);
  show();

  WiFi.mode(WIFI_STA);
  int n = WiFi.scanNetworks();
  nets.clear();
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (auto& e : nets) if (e.ssid == s) { dup = true; if (WiFi.RSSI(i) > e.rssi) e.rssi = WiFi.RSSI(i); }
    if (!dup) nets.push_back({ s, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN });
  }
  WiFi.scanDelete();
  std::sort(nets.begin(), nets.end(), [](const Net& a, const Net& b) { return a.rssi > b.rssi; });
  netPage = 0;
  drawWifi();
}

// ======================================================================
//  Keyboard screen
// ======================================================================
const char* KB_LOWER[4] = { "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm" };
const char* KB_UPPER[4] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" };
const char* KB_SYM[4]   = { "1234567890", "!@#$%^&*()", "-_=+;:'\"?", "/.,[]|~" };
enum { K_SHIFT = -1, K_DEL = -2, K_MODE = -3, K_SPACE = -4, K_EYE = -5, K_OK = -6 };

int kbY()     { return land ? 90 : 124; }
int kbPitch() { return land ? 30 : 39; }
int kbKeyH()  { return land ? 28 : 36; }
int fieldY()  { return land ? 52 : 64; }
int fieldH()  { return land ? 32 : 44; }

bool layoutKeys(const KeyFn& fn) {
  const char** rows = kbMode == 0 ? KB_LOWER : kbMode == 1 ? KB_UPPER : KB_SYM;
  int kw = SW / 10, y0 = kbY(), p = kbPitch(), kh = kbKeyH();
  for (int r = 0; r < 3; r++) {
    const char* s = rows[r];
    int n = strlen(s), x0 = (SW - n * kw) / 2, y = y0 + r * p;
    for (int i = 0; i < n; i++) if (fn(x0 + i * kw, y, kw, kh, s[i], String(s[i]))) return true;
  }
  int y = y0 + 3 * p;
  int side = (SW - 7 * kw) / 2;
  if (fn(0, y, side, kh, K_SHIFT, "^")) return true;
  const char* s = rows[3];
  for (int i = 0, n = strlen(s); i < n; i++) if (fn(side + i * kw, y, kw, kh, s[i], String(s[i]))) return true;
  if (fn(SW - side, y, side, kh, K_DEL, "<-")) return true;
  y = y0 + 4 * p;
  int a = SW * 56 / 240, b = SW * 58 / 240, bw = SW * 96 / 240, c = SW * 156 / 240, cw = SW * 36 / 240, d = SW * 194 / 240;
  if (fn(0, y, a,      kh, K_MODE,  kbMode == 2 ? "abc" : "?123")) return true;
  if (fn(b, y, bw,     kh, K_SPACE, "space")) return true;
  if (fn(c, y, cw,     kh, K_EYE,   showPass ? "Hide" : "Show")) return true;
  if (fn(d, y, SW - d, kh, K_OK,    "OK")) return true;
  return false;
}

void drawField() {
  int fy = fieldY(), fh = fieldH();
  tft.fillRoundRect(8, fy, SW - 16, fh, 6, C_PANEL);
  tft.drawRoundRect(8, fy, SW - 16, fh, 6, C_ACCENT);
  String shown;
  if (showPass) shown = typed;
  else for (unsigned i = 0; i < typed.length(); i++) shown += '*';
  shown += "_";
  tft.setFont(&fonts::FreeSans9pt7b);
  while (shown.length() > 1 && tft.textWidth(shown) > SW - 32) shown.remove(0, 1);
  tft.setTextColor(C_TEXT, C_PANEL);
  tft.setTextDatum(lgfx::textdatum_t::middle_left);
  tft.drawString(shown, 16, fy + fh / 2);
}

void drawKeys() {
  tft.fillRect(0, kbY() - 6, SW, SH - kbY() + 6, C_BG);
  layoutKeys([](int x, int y, int w, int h, int code, const String& label) {
    uint16_t bg = C_KEY, fg = C_TEXT;
    if (code == K_OK) { bg = C_GOOD; fg = TFT_BLACK; }
    if (code == K_SHIFT && kbMode == 1) { bg = C_ACCENT; fg = TFT_BLACK; }
    tft.fillRoundRect(x + 1, y + 1, w - 2, h - 2, 5, bg);
    tft.setFont(label.length() > 1 ? (const lgfx::IFont*)&fonts::Font2 : (const lgfx::IFont*)&fonts::FreeSans9pt7b);
    tft.setTextColor(fg, bg);
    tft.setTextDatum(lgfx::textdatum_t::middle_center);
    tft.drawString(label, x + w / 2, y + h / 2 + 1);
    return false;
  });
}

void drawKeyboard() {
  tft.fillScreen(C_BG);
  drawHeader("Wi-Fi Password", "Back");
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(lgfx::textdatum_t::middle_left);
  tft.setTextColor(C_DIM, C_BG);
  tft.drawString(fit("Network: " + selSsid, SW - 16), 8, land ? 43 : 50);
  drawField();
  drawKeys();
}

// ======================================================================
//  Wi-Fi connect
// ======================================================================
bool connectWiFi(const String& ssid, const String& pass) {
  int cx = SW / 2;
  int y1 = land ? 78 : 110, y2 = land ? 106 : 140, dotsY = land ? 140 : 186, cancelY = land ? 180 : 240;
  tft.fillScreen(C_BG);
  drawHeader("Wi-Fi", nullptr);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextColor(C_DIM, C_BG);
  tft.drawString("Connecting to", cx, y1);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  tft.setTextColor(C_ACCENT, C_BG);
  tft.drawString(fit(ssid, SW - 20), cx, y2);
  button(cx - 50, cancelY, 100, 40, "Cancel", C_KEY, C_TEXT);
  show();

  WiFi.disconnect();
  delay(100);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid.c_str(), pass.c_str());
  Serial.printf("WiFi: connecting to %s, free memory %u\n", ssid.c_str(), (unsigned)ESP.getFreeHeap());

  uint32_t t0 = millis(), tDot = 0;
  int dots = 0;
  bool retried = false;
  while (millis() - t0 < 20000) {
    if (WiFi.status() == WL_CONNECTED) return true;
    if (!retried && millis() - t0 > 7000) {
      retried = true;
      Serial.printf("WiFi: retrying, status was %d\n", WiFi.status());
      WiFi.disconnect();
      delay(300);
      WiFi.begin(ssid.c_str(), pass.c_str());
    }
    if (millis() - tDot > 300) {
      tDot = millis();
      dots = (dots + 1) % 6;
      tft.fillRect(cx - 60, dotsY - 10, 120, 20, C_BG);
      for (int i = 0; i < dots; i++) tft.fillCircle(cx - 25 + i * 10, dotsY, 3, C_ACCENT);
    }
    pump();
    int32_t x, y;
    if (readTouch(&x, &y) && hit(x, y, cx - 50, cancelY, 100, 40)) break;
    delay(30);
  }
  lastWifiCode = WiFi.status();
  Serial.printf("WiFi: failed, status %d, free memory %u\n", lastWifiCode, (unsigned)ESP.getFreeHeap());
  WiFi.disconnect();
  return false;
}

String wifiFailText() {
  switch (lastWifiCode) {
    case WL_NO_SSID_AVAIL:   return "Network not found (code 1)";
    case WL_CONNECT_FAILED:  return "Wrong password? (code 4)";
    case WL_DISCONNECTED:    return "Router didn't answer (code 6)";
    case WL_IDLE_STATUS:     return "Wi-Fi didn't start (code 0)";
    default:                 return "Couldn't connect (code " + String(lastWifiCode) + ")";
  }
}

void drawRadio();
void drawDial();
void playStation(int i);
void rememberNet(const String& ssid, const String& pass);
int findSaved(const String& ssid);

void doConnect(const String& ssid, const String& pass) {
  requestStop = true;
  if (connectWiFi(ssid, pass)) {
    wifiSsid = ssid; wifiPass = pass;
    rememberNet(ssid, pass);
    wifiMsg = "";
    screen = SCR_RADIO;
    drawRadio();
    playStation(curStation);
  } else {
    wifiMsg = wifiFailText();
    screen = SCR_WIFI;
    if (nets.empty()) scanNetworks(); else drawWifi();
  }
}

// ======================================================================
//  Radio screen  (portrait and landscape layouts)
// ======================================================================
int leftW()    { return land ? 268 : 240; }
int lcdW()     { return land ? 246 : 218; }
int lcdCX()    { return 11 + lcdW() / 2; }
int lcdRight() { return 11 + lcdW() - 7; }
int dialY()    { return land ? 152 : 164; }
int ctrlCY()   { return land ? 211 : 230; }

// top bar positions: battery | % | gap | padlock | gap | rotate | gap | signal ... THEME MENU
const int LOCK_CX = 75, ROT_CX = 102, BARS_X = 119;
int themeX() { return land ? SW - 98 : 145; }
int themeW() { return land ? 50 : 44; }
int menuX()  { return land ? SW - 46 : 193; }
int menuW()  { return 44; }

void drawLockIcon(int cx) {
  int cy = 13;
  tft.fillCircle(cx, cy, 10, R_CAB2);
  tft.drawRoundRect(cx - 4, cy - 8, 9, 10, 4, R_CHROME);
  tft.drawRoundRect(cx - 3, cy - 7, 7, 9, 3, R_CHROME);
  tft.fillRoundRect(cx - 6, cy - 2, 13, 9, 2, R_CHROME);
  tft.fillCircle(cx, cy + 2, 1, R_CAB2);
}

void drawRotateIcon(int cx) {
  int cy = 13;
  tft.fillCircle(cx, cy, 10, R_CAB2);
  tft.fillArc(cx, cy, 7, 5, 40, 320, R_CHROME);
  tft.fillTriangle(cx + 2, cy - 2, cx + 7, cy - 7, cx + 8, cy + 1, R_CHROME);
}

void drawTopBar() {
  cabFill(0, 0, SW, 28);
  int b = batteryPercent();
  tft.drawRect(2, 8, 22, 12, R_CHROME);                  // battery
  tft.fillRect(24, 11, 2, 6, R_CHROME);
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(lgfx::textdatum_t::middle_left);
  if (b >= 0) {
    tft.fillRect(4, 10, (b * 18) / 100, 8, b < 20 ? C_BAD : C_GOOD);
    tft.setTextColor(R_LABEL);
    tft.drawString(String(b) + "%", 28, 14);             // percentage
  }
  drawLockIcon(LOCK_CX);                                 // padlock
  drawRotateIcon(ROT_CX);                                // rotate
  if (WiFi.status() == WL_CONNECTED) drawBars(BARS_X, 6, WiFi.RSSI(), R_AMBER, R_CAB2);
  else {
    drawBars(BARS_X, 6, -100, R_AMBER, R_CAB2);
    tft.drawLine(BARS_X - 1, 6, BARS_X + 18, 21, C_BAD);
    tft.drawLine(BARS_X, 6, BARS_X + 19, 21, C_BAD);
  }
  button(themeX(), 3, themeW(), 22, "THEME", R_CAB2, R_CHROME, &fonts::Font2);
  button(menuX(),  3, menuW(),  22, "MENU",  R_CAB2, R_CHROME, &fonts::Font2);
}

void drawLcdFrame() {
  int w = lcdW(), h = land ? 122 : 134;
  tft.fillRoundRect(6, 30, w + 10, h, 10, R_CHROME_DK);
  tft.fillRoundRect(8, 32, w + 6, h - 4, 9, R_CHROME);
  tft.fillRoundRect(11, 35, w, h - 10, 7, R_LCD);
}

void drawStationName() {
  tft.fillRect(14, 38, 104, 46, R_LCD);
  tft.setTextDatum(lgfx::textdatum_t::top_left);
  tft.setFont(&fonts::Font2);
  tft.setTextColor(R_AMBER_DIM, R_LCD);
  tft.drawString("CH", 18, 42);
  tft.setFont(stations.size() > 99 ? &fonts::Font4 : &fonts::Font7);
  tft.setTextColor(R_AMBER, R_LCD);
  char num[5];
  snprintf(num, sizeof(num), "%02d", curStation + 1);
  tft.drawString(num, 42, stations.size() > 99 ? 48 : 38);
  int w = lcdW();
  tft.fillRect(14, 88, w - 6, 26, R_LCD);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setFont(&fonts::FreeSansBold12pt7b);
  String nm = stations.empty() ? String("No stations") : stations[curStation].name;
  if (tft.textWidth(nm) > w - 10) tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextColor(R_AMBER, R_LCD);
  tft.drawString(fit(nm, w - 10), lcdCX(), 101);
  drawDial();
}

void drawTitle() {
  int w = lcdW();
  int top = land ? 113 : 116;
  tft.fillRect(14, top, w - 6, land ? 33 : 40, R_LCD);
  tft.drawFastHLine(20, top, w - 18, R_AMBER_DIM);
  String t = getTitle();
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(lgfx::textdatum_t::top_center);
  if (!t.length()) {
    tft.setTextColor(R_AMBER_DIM, R_LCD);
    tft.drawString("- - -", lcdCX(), top + 12);
    return;
  }
  tft.setTextColor(R_AMBER, R_LCD);
  auto lines = wrapText(t, w - 14, 2);
  for (size_t i = 0; i < lines.size(); i++)
    tft.drawString(lines[i], lcdCX(), top + (land ? 2 : 4) + i * (land ? 15 : 17));
}

void drawStatus() {
  int rx = lcdRight() - 102;
  tft.fillRect(rx, 38, 106, 46, R_LCD);
  String s, s2; uint16_t c = R_AMBER;
  int st = audioState;
  String behind = "-" + String(behindSec / 60) + ":" + (behindSec % 60 < 10 ? "0" : "") + String(behindSec % 60);
  if (WiFi.status() != WL_CONNECTED)  { s = "NO WIFI"; c = C_BAD; }
  else if (st == 1) { s = "TUNING..."; }
  else if (st == 2 && behindSec > 0) { s = "REPLAY"; s2 = behind + " >LIVE"; }
  else if (st == 2) { s = "ON AIR"; if (bitrateKbps > 0) s2 = String(bitrateKbps) + " kbps"; }
  else if (st == 3) { s = (retries < 5 && !userStopped) ? "RETRYING" : "NO SIGNAL"; c = C_BAD; }
  else if (st == 4) { s = "PAUSED"; c = R_AMBER_DIM; if (behindSec > 0) s2 = behind; }
  tft.setTextDatum(lgfx::textdatum_t::top_right);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextColor(c, R_LCD);
  tft.drawString(s, lcdRight(), 44);
  tft.setFont(&fonts::Font2);
  tft.setTextColor(R_AMBER_DIM, R_LCD);
  if (s2.length()) tft.drawString(s2, lcdRight(), 64);
  else if (countryCode.length()) tft.drawString(countryCode, lcdRight(), 64);
  if (st == 2) tft.fillCircle(rx + 6, 52, 4, C_BAD);
}

// ---------- the window under the display: tuning dial, cassette or record ----------
void drawDialWin(Canvas& g, int ox, int oy, int w, int h) {
  g.fillRoundRect(ox, oy, w, h, 5, R_DIAL);
  g.drawRoundRect(ox, oy, w, h, 5, R_CHROME_DK);
  int span = w - 24;
  for (int i = 0; i <= 40; i++) {
    int x = ox + 12 + i * span / 40;
    int th = land ? ((i % 10 == 0) ? 10 : (i % 5 == 0) ? 7 : 3)
                  : ((i % 10 == 0) ? 12 : (i % 5 == 0) ? 8 : 4);
    g.drawFastVLine(x, oy + 3, th, R_INK);
  }
  g.setFont(&fonts::Font0);
  g.setTextColor(R_INK, R_DIAL);
  g.setTextDatum(lgfx::textdatum_t::bottom_center);
  const char* lab[5] = { "88", "92", "96", "100", "104" };
  for (int i = 0; i < 5; i++) g.drawString(lab[i], ox + 12 + i * span / 4, oy + h - 2);
  int n = max(1, (int)stations.size() - 1);
  int nx = ox + 12 + (curStation * span) / n;
  g.fillRect(nx - 1, oy + 1, 3, h - 2, R_NEEDLE);
}

void drawTapeWin(Canvas& g, int ox, int oy, int w, int h) {
  g.fillRoundRect(ox, oy, w, h, 4, R_DIAL);
  g.drawRoundRect(ox, oy, w, h, 4, R_CHROME_DK);
  int cx = ox + w / 2, cy = oy + h / 2;
  int r = h / 2 - 2, d = 38;
  int wx = cx - d - r - 4, ww = 2 * (d + r + 4);
  g.fillRoundRect(wx, oy + 2, ww, h - 4, 3, R_INK);
  g.fillCircle(cx - d, cy, r - 1, R_NEEDLE);
  g.fillCircle(cx + d, cy, r - 5, R_NEEDLE);
  g.drawFastHLine(cx - d, oy + h - 4, 2 * d, R_NEEDLE);
  for (int s = -1; s <= 1; s += 2) {
    int hx = cx + s * d;
    g.fillCircle(hx, cy, 6, TFT_WHITE);
    g.fillCircle(hx, cy, 3, R_INK);
    for (int k = 0; k < 3; k++) {
      float an = (animPhase * 20 + k * 120) * DEG_TO_RAD;
      float c = cosf(an), sn = sinf(an);
      g.drawLine(hx + (int)(3 * c), cy + (int)(3 * sn), hx + (int)(6 * c), cy + (int)(6 * sn), R_INK);
    }
  }
  g.setFont(&fonts::Font0);
  g.setTextColor(R_DIALTXT);
  g.setTextDatum(lgfx::textdatum_t::middle_left);
  g.drawString("SIDE A", ox + 6, cy);
  g.setTextDatum(lgfx::textdatum_t::middle_right);
  g.drawString("C-90", ox + w - 6, cy);
}

void drawVinylWin(Canvas& g, int ox, int oy, int w, int h) {
  g.fillRoundRect(ox, oy, w, h, 4, R_DIAL);
  g.drawRoundRect(ox, oy, w, h, 4, R_CHROME_DK);
  int rcx = ox + 54, cy = oy + h / 2, R = 48;
  g.setClipRect(ox + 1, oy + 1, w - 2, h - 2);
  g.fillCircle(rcx, cy, R, R_INK);
  for (int rr = R - 3; rr > 20; rr -= 3) g.drawCircle(rcx, cy, rr, R_GROOVE);
  for (int s = 0; s < 2; s++)
    for (int k = 0; k < 8; k++) {
      float an = (animPhase * 24 + s * 180 + k * 2.5f) * DEG_TO_RAD;
      float c = cosf(an), sn = sinf(an);
      g.drawLine(rcx + (int)(22 * c), cy + (int)(22 * sn), rcx + (int)((R - 3) * c), cy + (int)((R - 3) * sn), R_SHINE);
    }
  g.fillCircle(rcx, cy, 18, R_NEEDLE);
  float ma = animPhase * 24 * DEG_TO_RAD;
  g.fillCircle(rcx + (int)(11 * cosf(ma)), cy + (int)(11 * sinf(ma)), 2, R_INK);
  g.fillCircle(rcx, cy, 2, R_CHROME);
  g.clearClipRect();
  int px = rcx + R + 26, py = oy + 5;
  int hx = rcx + 38, hy = cy + 3;
  g.drawLine(px, py, hx, hy, R_CHROME);
  g.drawLine(px, py + 1, hx, hy + 1, R_CHROME);
  g.fillRect(hx - 5, hy - 1, 9, 5, R_CHROME);
  g.fillCircle(px, py, 5, R_CHROME_DK);
  g.fillCircle(px, py, 3, R_CHROME);
  g.fillCircle(ox + w - 52, cy, 3, audioState == 2 ? c565(0x30E050) : R_CHROME_DK);
  g.setFont(&fonts::Font0);
  g.setTextColor(R_DIALTXT);
  g.setTextDatum(lgfx::textdatum_t::middle_right);
  g.drawString("33 RPM", ox + w - 6, cy);
}

void drawWindow() {
  int lw = leftW(), ry = dialY() + (land ? 3 : 5), w = lw - 16, h = land ? 24 : 30;
  int st = THEMES[themeIdx].style;
  if (st == STYLE_TAPE) drawTapeWin(tft, 8, ry, w, h);
  else if (st == STYLE_VINYL) drawVinylWin(tft, 8, ry, w, h);
  else drawDialWin(tft, 8, ry, w, h);
}

void drawDial() {
  cabFill(0, dialY(), leftW(), land ? 30 : 38);
  drawWindow();
}

void chromeButton(int cx, int cy, int r, uint16_t face) {
  if (THEMES[themeIdx].style == STYLE_TAPE) {
    tft.fillRoundRect(cx - r, cy - r + 3, 2 * r, 2 * r, 4, TFT_BLACK);
    tft.fillRoundRect(cx - r, cy - r, 2 * r, 2 * r, 4, R_CHROME_DK);
    tft.fillRoundRect(cx - r + 2, cy - r + 2, 2 * r - 4, 2 * r - 7, 3, face);
    return;
  }
  tft.fillCircle(cx, cy + 2, r, TFT_BLACK);
  tft.fillCircle(cx, cy, r, R_CHROME_DK);
  tft.fillCircle(cx, cy, r - 3, face);
}

void drawControls() {
  int cy = ctrlCY();
  cabFill(0, land ? 182 : 202, leftW(), 58);
  chromeButton(26, cy, 20, R_CHROME);
  tft.fillRect(15, cy - 7, 3, 14, R_ICON);
  tft.fillTriangle(18, cy, 27, cy - 7, 27, cy + 7, R_ICON);
  tft.fillTriangle(27, cy, 36, cy - 7, 36, cy + 7, R_ICON);
  chromeButton(73, cy, 20, R_CHROME);
  chromeButton(167, cy, 20, R_CHROME);
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(R_ICON, R_CHROME);
  tft.drawString("-15", 73, cy + 1);
  tft.drawString("+15", 167, cy + 1);
  chromeButton(120, cy, 25, R_PLAY);
  if (audioState == 1 || audioState == 2) {
    tft.fillRect(110, cy - 11, 7, 22, R_ICON);
    tft.fillRect(123, cy - 11, 7, 22, R_ICON);
  } else {
    tft.fillTriangle(112, cy - 12, 112, cy + 12, 132, cy, R_ICON);
  }
  chromeButton(214, cy, 20, R_CHROME);
  tft.fillTriangle(204, cy - 7, 204, cy + 7, 213, cy, R_ICON);
  tft.fillTriangle(213, cy - 7, 213, cy + 7, 222, cy, R_ICON);
  tft.fillRect(222, cy - 7, 3, 14, R_ICON);
}

void drawVolume() {
  bool rbw = THEMES[themeIdx].rainbow;
  if (land) {
    int x0 = 268, cx = 294;
    cabFill(x0, 28, SW - x0, SH - 28);
    button(272, 32, 44, 36, "+", R_CHROME, R_ICON, &fonts::FreeSansBold12pt7b);
    for (int i = 0; i < 21; i++) {
      int w = 8 + (i * 30) / 20;
      int y = 158 - i * 4;
      uint16_t on = rbw ? RAINBOW[(i * 6) / 21] : R_AMBER;
      tft.fillRect(cx - w / 2, y, w, 3, i < volume ? on : R_CAB2);
    }
    tft.setFont(&fonts::Font0);
    tft.setTextDatum(lgfx::textdatum_t::middle_center);
    tft.setTextColor(R_LABEL);
    tft.drawString("VOL " + String(volume), cx, 168);
    button(272, 176, 44, 32, "-", R_CHROME, R_ICON, &fonts::FreeSansBold12pt7b);
    button(272, 212, 44, 24, "List", R_CAB2, R_CHROME, &fonts::Font2);
    return;
  }
  cabFill(0, 260, 240, 60);
  button(6,   266, 38, 38, "-", R_CHROME, R_ICON, &fonts::FreeSansBold12pt7b);
  button(152, 266, 38, 38, "+", R_CHROME, R_ICON, &fonts::FreeSansBold12pt7b);
  button(196, 266, 40, 38, "List", R_CAB2, R_CHROME, &fonts::Font2);
  for (int i = 0; i < 21; i++) {
    int x = 50 + (i * 98) / 21;
    int h = 6 + i;
    uint16_t on = rbw ? RAINBOW[(i * 6) / 21] : R_AMBER;
    tft.fillRect(x, 300 - h, 3, h, i < volume ? on : R_CAB2);
  }
  tft.setFont(&fonts::Font0);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(R_LABEL);
  tft.drawString("VOLUME " + String(volume), 98, 311);
}

void drawRadio() {
  cabFill(0, 0, SW, SH);
  drawTopBar();
  drawLcdFrame();
  drawStationName();
  drawTitle();
  drawStatus();
  drawControls();
  drawVolume();
  titleChanged = false;
  bitrateChanged = false;
  lastTouchMs = millis();
}

void playStation(int i) {
  if (stations.empty()) return;
  curStation = (i + stations.size()) % stations.size();
  prefs.putInt("station", curStation);
  portENTER_CRITICAL(&infoMux); streamTitle[0] = 0; portEXIT_CRITICAL(&infoMux);
  bitrateKbps = 0;
  userStopped = false;
  retries = 0;
  audioState = 1;
  requestStation = curStation;
  if (screen == SCR_RADIO) { drawStationName(); drawTitle(); drawStatus(); drawControls(); }
}

void setVolume(int v) {
  volume = constrain(v, 0, 21);
  audio.setVolume(volume);
  prefs.putInt("vol", volume);
  drawVolume();
}

void stopAudioAndWait() {
  userStopped = true;
  requestStation = -1;
  requestStop = true;
  uint32_t t = millis();
  while ((requestStop || audioState == 1) && millis() - t < 6000) delay(10);
  paused = false;
  fetchRun = false;
  t = millis();
  while ((fetchState == 1 || fetchState == 2) && millis() - t < 3000) delay(10);
}

// ======================================================================
//  Saved Wi-Fi networks
// ======================================================================
void loadSavedNets() {
  savedCount = prefs.getInt("ncount", 0);
  if (savedCount > MAX_SAVED) savedCount = MAX_SAVED;
  for (int i = 0; i < savedCount; i++) {
    savedSsid[i] = prefs.getString(("ns" + String(i)).c_str(), "");
    savedPass[i] = prefs.getString(("np" + String(i)).c_str(), "");
  }
  String old = prefs.getString("ssid", "");
  if (savedCount == 0 && old.length()) {
    savedSsid[0] = old; savedPass[0] = prefs.getString("pass", ""); savedCount = 1;
  }
}

void writeSavedNets() {
  prefs.putInt("ncount", savedCount);
  for (int i = 0; i < savedCount; i++) {
    prefs.putString(("ns" + String(i)).c_str(), savedSsid[i]);
    prefs.putString(("np" + String(i)).c_str(), savedPass[i]);
  }
}

int findSaved(const String& ssid) {
  for (int i = 0; i < savedCount; i++) if (savedSsid[i] == ssid) return i;
  return -1;
}

void rememberNet(const String& ssid, const String& pass) {
  int i = findSaved(ssid);
  if (i < 0) i = (savedCount < MAX_SAVED) ? savedCount++ : MAX_SAVED - 1;
  for (int j = i; j > 0; j--) { savedSsid[j] = savedSsid[j - 1]; savedPass[j] = savedPass[j - 1]; }
  savedSsid[0] = ssid; savedPass[0] = pass;
  writeSavedNets();
}

bool autoConnect() {
  if (savedCount == 0) return false;
  tft.fillScreen(C_BG);
  drawHeader("Wi-Fi", nullptr);
  tft.setFont(&fonts::FreeSans9pt7b);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(C_TEXT, C_BG);
  tft.drawString("Looking for saved Wi-Fi...", SW / 2, SH / 2 - 10);
  show();
  WiFi.mode(WIFI_STA);
  int n = WiFi.scanNetworks();
  int best = -1, bestRssi = -999;
  for (int i = 0; i < n; i++) {
    int k = findSaved(WiFi.SSID(i));
    if (k >= 0 && WiFi.RSSI(i) > bestRssi) { best = k; bestRssi = WiFi.RSSI(i); }
  }
  WiFi.scanDelete();
  if (best < 0) { wifiMsg = "No saved Wi-Fi in range"; return false; }
  if (connectWiFi(savedSsid[best], savedPass[best])) {
    wifiSsid = savedSsid[best]; wifiPass = savedPass[best];
    rememberNet(wifiSsid, wifiPass);
    return true;
  }
  wifiMsg = "Couldn't reach " + savedSsid[best];
  return false;
}

// ======================================================================
//  Menu
// ======================================================================
void themedHeader(const char* title) {
  tft.fillRect(0, 0, SW, 34, R_CAB2);
  tft.drawFastHLine(0, 34, SW, R_AMBER);
  tft.drawFastHLine(0, 35, SW, R_CAB);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextDatum(lgfx::textdatum_t::middle_left);
  tft.setTextColor(R_LABEL, R_CAB2);
  tft.drawString(title, 10, 17);
  button(SW - 68, 4, 64, 26, "Back", R_CHROME, R_ICON, &fonts::Font2);
}

void menuRect(int i, int& x, int& y, int& w, int& h) {
  if (land) { x = 8 + (i % 2) * 156; y = 42 + (i / 2) * 56; w = 148; h = 48; }
  else      { x = 14; y = 42 + i * 44; w = 212; h = 38; }
}

void drawMenu() {
  cabFill(0, 0, SW, SH);
  themedHeader("MENU");
  const char* labels[6] = { "Wi-Fi networks", "Bluetooth", "Country", "Themes", "Rotate screen", "Back to radio" };
  const lgfx::IFont* f = land ? (const lgfx::IFont*)&fonts::FreeSans9pt7b : (const lgfx::IFont*)&fonts::FreeSansBold9pt7b;
  for (int i = 0; i < 6; i++) {
    int x, y, w, h;
    menuRect(i, x, y, w, h);
    button(x, y, w, h, labels[i], i == 5 ? R_PLAY : R_CHROME, R_ICON, f);
  }
  String wl = WiFi.status() == WL_CONNECTED ? ("Upload logo: http://" + WiFi.localIP().toString())
                                            : String("Wi-Fi: not connected");
  tft.setFont(&fonts::Font0);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(R_LABEL);
  tft.drawString(fit(wl, SW - 8), SW / 2, SH - 10);
}

// ======================================================================
//  Bluetooth screen
// ======================================================================
int btBtnY()      { return land ? 86 : 100; }
int btBtnH()      { return land ? 32 : 34; }
int btBtnW()      { return land ? 98 : 72; }
int btBtnX(int k) { return 8 + k * (btBtnW() + (land ? 5 : 4)); }
int btDevY(int i) { return (land ? 138 : 158) + i * (land ? 20 : 30); }
int btDevH()      { return land ? 18 : 27; }

void drawBt() {
  cabFill(0, 0, SW, SH);
  themedHeader("Bluetooth");
  int boxY = land ? 40 : 42, boxH = land ? 40 : 50, l1 = land ? 52 : 56, l2 = land ? 70 : 78;
  tft.fillRoundRect(8, boxY, SW - 16, boxH, 8, R_LCD);
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(lgfx::textdatum_t::middle_left);
  tft.setTextColor(kcxFound ? R_AMBER : C_BAD, R_LCD);
  tft.drawString(!BT_FITTED ? "Module: not wired on this board yet" :
                 kcxFound ? "Module: KCX found" : "Module: not found - check wiring", 16, l1);
  tft.setTextColor(btLinked ? R_AMBER : R_AMBER_DIM, R_LCD);
  tft.drawString(btLinked ? "Headphones: CONNECTED" : "Headphones: not connected", 16, l2);

  int by = btBtnY(), bh = btBtnH(), bw = btBtnW();
  button(btBtnX(0), by, bw, bh, "Search", R_CHROME, R_ICON, &fonts::Font2);
  button(btBtnX(1), by, bw, bh, "Forget", R_CHROME, R_ICON, &fonts::Font2);
  button(btBtnX(2), by, bw, bh, speakerOn ? "Spk ON" : "Spk OFF",
         speakerOn ? R_PLAY : R_CAB2, speakerOn ? R_ICON : R_CHROME, &fonts::Font2);

  int labelY = land ? 128 : 148;
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(lgfx::textdatum_t::middle_left);
  tft.setTextColor(R_LABEL);
  String lbl = (land && btMsg.length()) ? btMsg : String("Tap your headphones:");
  tft.drawString(fit(lbl, SW - 20), 10, labelY);
  for (int i = 0; i < (int)btDevs.size() && i < 5; i++) {
    int y = btDevY(i);
    tft.fillRoundRect(8, y, SW - 16, btDevH(), 6, R_LCD);
    tft.setFont(&fonts::FreeSans9pt7b);
    tft.setTextColor(R_AMBER, R_LCD);
    tft.drawString(fit(btDevs[i].name, SW - 32), 16, y + btDevH() / 2);
  }
  if (btDevs.empty()) {
    tft.setFont(&fonts::Font2);
    tft.setTextColor(R_LABEL);
    tft.drawString("Put headphones in pairing mode,", 10, labelY + 28);
    tft.drawString("then tap Search.", 10, labelY + 46);
  }
  if (!land && btMsg.length()) {
    tft.setFont(&fonts::Font0);
    tft.setTextDatum(lgfx::textdatum_t::middle_center);
    tft.setTextColor(R_LABEL);
    tft.drawString(fit(btMsg, 224), 120, 312);
  }
}

void openBt() {
  screen = SCR_BT;
  btMsg = "";
  if (!btEnabled) { btEnabled = true; prefs.putBool("bt", true); startBtHardware(); }
  if (!kcxFound) kcxSend("AT+");
  drawBt();
}

// ======================================================================
//  Lock screen (padlock button locks it, double tap to unlock)
// ======================================================================
int lockTop() { return land ? 36 : 80; }

void drawLockInfo() {
  int top = lockTop(), cx = SW / 2;
  tft.fillRect(14, top + 10, SW - 28, 120, R_LCD);
  if (stations.empty()) return;
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setFont(stations.size() > 99 ? &fonts::Font4 : &fonts::Font7);
  tft.setTextColor(R_AMBER, R_LCD);
  char num[5];
  snprintf(num, sizeof(num), "%02d", curStation + 1);
  tft.drawString(num, cx, top + 38);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.drawString(fit(stations[curStation].name, SW - 36), cx, top + 80);
  tft.setFont(&fonts::Font2);
  String t = getTitle();
  tft.setTextColor(t.length() ? R_AMBER : R_AMBER_DIM, R_LCD);
  auto lines = wrapText(t.length() ? t : String("- - -"), SW - 36, 2);
  for (size_t i = 0; i < lines.size(); i++) tft.drawString(lines[i], cx, top + 104 + i * 16);
}

void drawLockScreen() {
  int top = lockTop(), h = land ? 134 : 140, cx = SW / 2;
  cabFill(0, 0, SW, SH);
  tft.fillRoundRect(6, top, SW - 12, h, 10, R_CHROME_DK);
  tft.fillRoundRect(8, top + 2, SW - 16, h - 4, 9, R_CHROME);
  tft.fillRoundRect(11, top + 5, SW - 22, h - 10, 7, R_LCD);
  drawLockInfo();
  int pY = land ? 174 : 236;
  tft.drawRoundRect(cx - 12, pY, 24, 26, 10, R_PLAY);
  tft.drawRoundRect(cx - 11, pY + 1, 22, 24, 9, R_PLAY);
  tft.fillRoundRect(cx - 18, pY + 16, 36, 28, 4, R_PLAY);
  tft.fillCircle(cx, pY + 27, 4, R_ICON);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(R_LABEL);
  tft.drawString("DOUBLE TAP TO UNLOCK", cx, land ? 230 : 300);
  tft.setFont(&fonts::Font2);
  tft.drawString("SCORPION RADIO", cx, land ? 18 : 40);
}

void lockScreen() { screen = SCR_LOCK; drawLockScreen(); }

// ---------- "Turn the screen off while charging?" ----------
int cpX() { return SW / 2 - 106; }
int cpY() { return land ? 44 : 90; }

void drawChargePrompt() {
  int x = cpX(), y = cpY(), cx = SW / 2;
  tft.fillRoundRect(x, y, 212, 150, 12, R_CHROME_DK);
  tft.fillRoundRect(x + 2, y + 2, 208, 146, 11, R_LCD);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextColor(R_AMBER, R_LCD);
  tft.drawString("CHARGING", cx, y + 24);
  tft.setFont(&fonts::Font2);
  tft.drawString("Turn the screen off", cx, y + 52);
  tft.drawString("while charging?", cx, y + 70);
  button(cx - 90, y + 94, 80, 42, "Yes", R_PLAY, R_ICON);
  button(cx + 10, y + 94, 80, 42, "No",  R_CHROME, R_ICON);
}

void screenOffNow() { screen = SCR_OFF; tft.fillScreen(TFT_BLACK); show(); lcd.setBrightness(0); }
void wakeScreen()   { lcd.setBrightness(220); screen = SCR_RADIO; drawRadio(); }

void checkCharging() {
  static uint32_t last = 0;
  static int hist[6];
  static int n = 0;
  static bool usbWas = false;
  if (millis() - last < 1500) return;
  last = millis();
  bool usb = (bool)Serial;
  int mv = analogReadMilliVolts(PIN_BAT) * 2;
  bool plugged = false, unplugged = false;
  if (usb && !usbWas) plugged = true;
  if (!usb && usbWas) unplugged = true;
  usbWas = usb;
  if (mv >= 2500) {
    int lo = mv, hi = mv;
    for (int i = 0; i < (n < 6 ? n : 6); i++) { lo = min(lo, hist[i]); hi = max(hi, hist[i]); }
    hist[n % 6] = mv; n++;
    if (n >= 6) {
      if (mv - lo >= 120) plugged = true;
      if (hi - mv >= 120) unplugged = true;
    }
  }
  if (plugged && !charging) {
    charging = true; n = 0;
    Serial.println("Charger connected");
    if (screen == SCR_RADIO || screen == SCR_LOCK) { screen = SCR_CHARGE; drawChargePrompt(); }
  } else if (unplugged && charging) {
    charging = false; n = 0;
    Serial.println("Charger removed");
    if (screen == SCR_OFF || screen == SCR_CHARGE) wakeScreen();
  }
}
void unlockScreen() { lcd.setBrightness(220); screen = SCR_RADIO; lastTouchMs = millis(); drawRadio(); }

// ======================================================================
//  Swipe lists (stations, countries, themes)
// ======================================================================
int currentCountryIdx() {
  for (int i = 0; i < COUNTRY_COUNT; i++) if (countryCode == COUNTRIES[i].code) return i;
  return 0;
}

String countryLabel() {
  return countryCode.length() ? String(COUNTRIES[currentCountryIdx()].name) : String("UK");
}

float maxListOff() { return max(0, listCount * listRowH - LST_H); }

void setListOff(float o) { listOff = constrain(o, 0.0f, maxListOff()); }

void drawRow(Canvas& g, int i, int y) {
  bool sel = (listKind == LK_STATIONS && i == curStation) ||
             (listKind == LK_COUNTRY  && i == currentCountryIdx()) ||
             (listKind == LK_THEMES   && i == themeIdx);
  uint16_t bg = sel ? R_AMBER : (i % 2 ? R_LCD : R_ROW2);
  uint16_t fg = sel ? R_LCD : R_AMBER;
  uint16_t fd = sel ? R_LCD : R_AMBER_DIM;
  g.fillRect(0, y, SW, listRowH, bg);
  int cy = y + listRowH / 2;
  g.setTextDatum(lgfx::textdatum_t::middle_left);
  if (listKind == LK_STATIONS) {
    g.setFont(&fonts::Font2);
    g.setTextColor(fd, bg);
    g.drawString(String(i + 1), 8, cy);
    g.setFont(&fonts::FreeSans9pt7b);
    g.setTextColor(fg, bg);
    g.drawString(fitTo(g, stations[i].name, SW - 46), 38, cy);
  } else if (listKind == LK_COUNTRY) {
    g.setFont(&fonts::FreeSans9pt7b);
    g.setTextColor(fg, bg);
    g.drawString(fitTo(g, COUNTRIES[i].name, SW - 60), 10, cy);
    g.setFont(&fonts::Font2);
    g.setTextColor(fd, bg);
    g.setTextDatum(lgfx::textdatum_t::middle_right);
    g.drawString(COUNTRIES[i].code[0] ? COUNTRIES[i].code : "UK", SW - 12, cy);
  } else {
    const Theme& t = THEMES[i];
    g.setFont(&fonts::FreeSans9pt7b);
    g.setTextColor(fg, bg);
    g.drawString(fitTo(g, t.name, SW - 116), 10, cy);
    const uint32_t sw[5] = { t.cab, t.chrome, t.lcd, t.txt, t.play };
    for (int k = 0; k < 5; k++) {
      int sx = SW - 106 + k * 19;
      g.fillRoundRect(sx, cy - 8, 16, 16, 3, c565(sw[k]));
      g.drawRoundRect(sx, cy - 8, 16, 16, 3, fd);
    }
  }
}

void drawListBody() {
  Canvas* g = &tft;
  int oy = LST_Y;
  tft.setClipRect(0, LST_Y, SW, LST_H);
  g->fillRect(0, oy, SW, LST_H, R_LCD);
  int first = (int)listOff / listRowH;
  for (int i = first; i < listCount; i++) {
    int y = oy + i * listRowH - (int)listOff;
    if (y >= oy + LST_H) break;
    drawRow(*g, i, y);
  }
  if (listCount == 0) {
    g->setFont(&fonts::FreeSans9pt7b);
    g->setTextColor(R_AMBER_DIM, R_LCD);
    g->setTextDatum(lgfx::textdatum_t::middle_center);
    g->drawString("No stations", SW / 2, oy + 100);
  }
  int total = listCount * listRowH;
  if (total > LST_H) {
    int th = max(24, LST_H * LST_H / total);
    int ty = (int)(listOff * (LST_H - th) / (total - LST_H));
    g->fillRoundRect(SW - 5, oy + ty, 4, th, 2, R_AMBER_DIM);
  }
  tft.clearClipRect();
}

void drawListHeader() {
  if (listKind == LK_STATIONS) {
    themedHeader("");
    tft.setFont(&fonts::FreeSansBold9pt7b);
    tft.setTextDatum(lgfx::textdatum_t::middle_left);
    tft.setTextColor(R_LABEL, R_CAB2);
    tft.drawString(fit(countryLabel(), SW - 156), 8, 17);
    button(SW - 142, 4, 70, 26, "Country", R_CHROME, R_ICON, &fonts::Font2);
  } else if (listKind == LK_COUNTRY) {
    themedHeader("Country");
  } else {
    themedHeader("Themes");
  }
}

void openList(ListKind k) {
  listKind = k;
  listVel = 0;
  int sel = 0;
  if (k == LK_STATIONS) { listCount = stations.size(); listRowH = 36; sel = curStation; }
  else if (k == LK_COUNTRY) { listCount = COUNTRY_COUNT; listRowH = 38; sel = currentCountryIdx(); }
  else { listCount = THEME_COUNT; listRowH = 42; sel = themeIdx; }
  setListOff(sel * listRowH - LST_H / 2 + listRowH / 2);
  screen = SCR_LIST;
  drawListHeader();
  drawListBody();
}

// ======================================================================
//  Stations: built-in, uploaded list, or downloaded per country
// ======================================================================
String cachePath(const String& cc) { return "/radio/" + cc + ".txt"; }

bool loadStationFile(fs::FS& fs, const char* path, std::vector<Station>& out) {
  if (!fs.exists(path)) return false;
  File f = fs.open(path);
  while (f && f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (!line.length() || line[0] == '#') continue;
    int bar = line.indexOf('|');
    if (bar < 1) continue;
    String n = line.substring(0, bar), u = line.substring(bar + 1);
    n.trim(); u.trim();
    if (u.length()) out.push_back({ n, u });
  }
  if (f) f.close();
  return !out.empty();
}

void loadBuiltin(std::vector<Station>& out) {
  out.clear();
  if (fsOK && loadStationFile(FFat, "/stations.txt", out)) return;
  if (sdOK && loadStationFile(SD_MMC, "/stations.txt", out)) return;
  for (int i = 0; i < BUILTIN_COUNT; i++) out.push_back({ BUILTIN_STATIONS[i].name, BUILTIN_STATIONS[i].url });
}

void replaceStations(std::vector<Station>& fresh) {
  xSemaphoreTake(stMux, portMAX_DELAY);
  stations.swap(fresh);
  xSemaphoreGive(stMux);
}

void appendCp(String& out, uint32_t cp) {
  static const char* LAT1 = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  static const char* LATA = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
  static const char* CYR[32] = { "A","B","V","G","D","E","Zh","Z","I","Y","K","L","M","N","O","P",
                                 "R","S","T","U","F","Kh","Ts","Ch","Sh","Shch","","Y","","E","Yu","Ya" };
  if (cp < 0x20) { out += ' '; return; }
  if (cp < 0x7F) { out += (char)cp; return; }
  if (cp >= 0xC0 && cp <= 0xFF) { out += LAT1[cp - 0xC0]; return; }
  if (cp >= 0x100 && cp <= 0x17F) { out += LATA[cp - 0x100]; return; }
  if (cp >= 0x410 && cp <= 0x44F) {
    String s = CYR[(cp - 0x410) % 32];
    if (cp >= 0x430) s.toLowerCase();
    out += s; return;
  }
  switch (cp) {
    case 0x401: out += "Yo"; return;  case 0x451: out += "yo"; return;
    case 0x404: out += "Ye"; return;  case 0x454: out += "ye"; return;
    case 0x406: out += "I";  return;  case 0x456: out += "i";  return;
    case 0x407: out += "Yi"; return;  case 0x457: out += "yi"; return;
    case 0x2018: case 0x2019: out += '\''; return;
    case 0x201C: case 0x201D: out += '"'; return;
    case 0x2013: case 0x2014: out += '-'; return;
    case 0x2022: case 0xB7: out += '.'; return;
  }
}

String readJsonString(NetReader& rd) {
  String out;
  for (;;) {
    int c = rd.get();
    if (c < 0 || c == '"') break;
    uint32_t cp = c;
    if (c == '\\') {
      int e = rd.get();
      if (e == 'u') {
        char hx[5] = { 0 };
        for (int k = 0; k < 4; k++) hx[k] = (char)rd.get();
        cp = strtoul(hx, nullptr, 16);
      } else if (e == 'n' || e == 't' || e == 'r') cp = ' ';
      else cp = e;
    } else if (c >= 0x80) {
      int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : 0;
      cp = c & (0x3F >> extra);
      for (int k = 0; k < extra; k++) cp = (cp << 6) | (rd.get() & 0x3F);
    }
    if (out.length() < 120) appendCp(out, cp);
  }
  return out;
}

bool goodCodec(String c) {
  c.toUpperCase();
  return c == "MP3" || c == "AAC" || c == "AAC+" || c == "OGG" || c == "FLAC" || c == "OPUS";
}

int fetchDY() { return land ? -50 : 0; }

void drawFetchScreen(const char* name, int found, const char* msg) {
  int dy = fetchDY(), cx = SW / 2;
  tft.fillRect(14, 120 + dy, SW - 28, 80, R_LCD);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextColor(R_AMBER, R_LCD);
  tft.drawString(fit(name, SW - 36), cx, 138 + dy);
  tft.setFont(&fonts::Font2);
  tft.setTextColor(R_AMBER_DIM, R_LCD);
  tft.drawString(msg, cx, 164 + dy);
  if (found > 0) tft.drawString("Found " + String(found) + " stations", cx, 184 + dy);
  show();
}

bool fetchCountry(const String& cc, const char* name) {
  int dy = fetchDY();
  cabFill(0, 0, SW, SH);
  tft.fillRoundRect(6, 106 + dy, SW - 12, 108, 10, R_CHROME_DK);
  tft.fillRoundRect(8, 108 + dy, SW - 16, 104, 9, R_CHROME);
  tft.fillRoundRect(11, 111 + dy, SW - 22, 98, 7, R_LCD);
  tft.setFont(&fonts::FreeSansBold9pt7b);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(R_LABEL);
  tft.drawString("TUNING IN...", SW / 2, 70 + dy);
  drawFetchScreen(name, 0, "Getting station list");
  if (WiFi.status() != WL_CONNECTED) { drawFetchScreen(name, 0, "No Wi-Fi connection"); delay(1800); return false; }

  stopAudioAndWait();
  const char* HOSTS[] = { "de1.api.radio-browser.info", "de2.api.radio-browser.info",
                          "fi1.api.radio-browser.info", "all.api.radio-browser.info" };
  std::vector<Station> got;
  for (const char* host : HOSTS) {
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.useHTTP10(true);
    http.setTimeout(15000);
    http.setUserAgent("ScorpionRadio/1.0");
    String url = String("https://") + host + "/json/stations/search?countrycode=" + cc +
                 "&hidebroken=true&order=clickcount&reverse=true&limit=160";
    Serial.println(url);
    if (!http.begin(client, url)) continue;
    int code = http.GET();
    Serial.printf("radio-browser %s -> %d\n", host, code);
    if (code != 200) { http.end(); continue; }

    NetReader rd;
    rd.s = http.getStreamPtr();
    rd.last = millis();
    String key, val, sName, sUrl, sUrl2, sCodec;
    bool expectKey = true; int hls = 0, depth = 0;
    String scalar;
    int c;
    while ((c = rd.get()) >= 0 && got.size() < 100) {
      if (c == '"') {
        String s = readJsonString(rd);
        if (depth == 2 || depth < 2) {
          if (expectKey) key = s;
          else if (key == "name") sName = s;
          else if (key == "url_resolved") sUrl = s;
          else if (key == "url") sUrl2 = s;
          else if (key == "codec") sCodec = s;
        }
      } else if (c == '{') {
        depth++;
        if (depth == 2) { sName = ""; sUrl = ""; sUrl2 = ""; sCodec = ""; hls = 0; }
        expectKey = true;
      } else if (c == '}' || c == ',') {
        if (!expectKey && key == "hls" && scalar.toInt() == 1) hls = 1;
        scalar = "";
        expectKey = true;
        if (c == '}') {
          if (depth == 2) {
            String u = sUrl.length() ? sUrl : sUrl2;
            sName.trim();
            while (sName.indexOf("  ") >= 0) sName.replace("  ", " ");
            if (sName.length() < 2) sName = "Station " + String(got.size() + 1);
            bool dup = false;
            for (auto& e : got) if (e.name.equalsIgnoreCase(sName)) { dup = true; break; }
            if (!dup && !hls && u.length() && u.indexOf(".m3u8") < 0 && goodCodec(sCodec)) {
              got.push_back({ sName, u });
              if (got.size() % 10 == 0) drawFetchScreen(name, got.size(), "Getting station list");
            }
          }
          depth--;
        }
      } else if (c == '[') depth++;
      else if (c == ']') depth--;
      else if (c == ':') expectKey = false;
      else if (!expectKey && c > ' ') scalar += (char)c;
    }
    http.end();
    if (!got.empty()) break;
  }

  if (got.empty()) {
    drawFetchScreen(name, 0, "Couldn't get stations");
    delay(1800);
    return false;
  }
  drawFetchScreen(name, got.size(), "Done!");
  if (fsOK) {                                   // keep a copy inside the board
    if (!FFat.exists("/radio")) FFat.mkdir("/radio");
    File f = FFat.open(cachePath(cc), FILE_WRITE);
    if (f) { for (auto& s : got) f.print(s.name + "|" + s.url + "\n"); f.close(); }
  }
  replaceStations(got);
  delay(500);
  return true;
}

void chooseCountry(int idx) {
  if (idx == 0) {
    stopAudioAndWait();
    std::vector<Station> b;
    loadBuiltin(b);
    replaceStations(b);
    countryCode = "";
  } else {
    String cc = COUNTRIES[idx].code;
    if (!fetchCountry(cc, COUNTRIES[idx].name)) {
      openList(LK_COUNTRY);
      playStation(curStation);
      return;
    }
    countryCode = cc;
  }
  prefs.putString("cc", countryCode);
  curStation = 0;
  openList(LK_STATIONS);
  playStation(0);
}

// ======================================================================
//  Touch handling
// ======================================================================
void openWifiSettings() {
  screen = SCR_WIFI;
  wifiMsg = "";
  scanNetworks();
}

void rotateScreen() {
  rot = (rot + 1) & 3;
  prefs.putInt("rot", rot);
  applyRotation();
  drawRadio();
}

void handleTap(int x, int y) {
  switch (screen) {
    case SCR_WIFI: {
      if (WiFi.status() == WL_CONNECTED && hit(x, y, SW - 68, 4, 64, 26)) { screen = SCR_RADIO; drawRadio(); return; }
      int rows = netRows();
      for (int r = 0; r < rows; r++) {
        int idx = netPage * rows + r;
        if (idx < (int)nets.size() && hit(x, y, 0, NET_Y + r * NET_ROWH, SW, NET_ROWH)) {
          selSsid = nets[idx].ssid;
          if (nets[idx].open) { doConnect(selSsid, ""); return; }
          { int k = findSaved(selSsid); typed = (k >= 0) ? savedPass[k] : ""; }
          showPass = false; kbMode = 0;
          screen = SCR_KEYS; drawKeyboard();
          return;
        }
      }
      int pages = max(1, (int)((nets.size() + rows - 1) / rows));
      int by = SH - 42;
      if (hit(x, y, 4, by, 70, 38) && netPage > 0) { netPage--; drawWifi(); }
      else if (hit(x, y, SW / 2 - 42, by, 84, 38)) { wifiMsg = ""; scanNetworks(); }
      else if (hit(x, y, SW - 74, by, 70, 38) && netPage < pages - 1) { netPage++; drawWifi(); }
      break;
    }
    case SCR_KEYS: {
      if (hit(x, y, SW - 68, 4, 64, 26)) { screen = SCR_WIFI; drawWifi(); return; }
      int code = 0;
      bool found = layoutKeys([&](int kx, int ky, int kw, int kh, int c, const String&) {
        if (hit(x, y, kx, ky, kw, kh)) { code = c; return true; }
        return false;
      });
      if (!found) return;
      if (code > 0) { if (typed.length() < 63) typed += (char)code; drawField(); }
      else if (code == K_DEL)   { if (typed.length()) typed.remove(typed.length() - 1); drawField(); }
      else if (code == K_SPACE) { if (typed.length() < 63) typed += ' '; drawField(); }
      else if (code == K_SHIFT) { kbMode = (kbMode == 1) ? 0 : 1; drawKeys(); }
      else if (code == K_MODE)  { kbMode = (kbMode == 2) ? 0 : 2; drawKeys(); }
      else if (code == K_EYE)   { showPass = !showPass; drawField(); drawKeys(); }
      else if (code == K_OK)    { doConnect(selSsid, typed); }
      break;
    }
    case SCR_RADIO: {
      if (hit(x, y, menuX() - 2, 0, menuW() + 4, 30))   { screen = SCR_MENU; drawMenu(); return; }
      if (hit(x, y, themeX() - 2, 0, themeW() + 4, 30)) { openList(LK_THEMES); return; }
      if (hit(x, y, LOCK_CX - 12, 0, 24, 30))           { lockScreen(); return; }     // padlock
      if (hit(x, y, ROT_CX - 12, 0, 24, 30))            { rotateScreen(); return; }   // rotate
      if (behindSec > 0 && hit(x, y, lcdRight() - 102, 36, 108, 50)) {
        requestSeek = 100000; seekPending = true; userStopped = false; return;
      }
      if (hit(x, y, 6, 30, land ? 256 : 228, land ? 152 : 172)) { openList(LK_STATIONS); return; }
      int cy = ctrlCY(), ty = cy - 26;
      if (hit(x, y, 2, ty, 46, 54))   { playStation(curStation - 1); return; }
      if (hit(x, y, 190, ty, 48, 54)) { playStation(curStation + 1); return; }
      if (hit(x, y, 49, ty, 46, 54) && wPos > 0)  { requestSeek = -SKIP_SECONDS; seekPending = true; userStopped = false; return; }
      if (hit(x, y, 145, ty, 45, 54) && wPos > 0) { requestSeek =  SKIP_SECONDS; seekPending = true; userStopped = false; return; }
      if (hit(x, y, 95, cy - 28, 50, 58)) {
        if (audioState == 1 || audioState == 2) { userStopped = true; requestStop = true; }
        else if (audioState == 4 && paused) { userStopped = false; requestResume = true; }
        else playStation(curStation);
        return;
      }
      if (land) {
        if (hit(x, y, 268, 28, 52, 44))  { setVolume(volume + 1); return; }
        if (hit(x, y, 268, 172, 52, 38)) { setVolume(volume - 1); return; }
        if (hit(x, y, 268, 210, 52, 30)) { openList(LK_STATIONS); return; }
      } else {
        if (hit(x, y, 4, 262, 44, 46))   { setVolume(volume - 1); return; }
        if (hit(x, y, 148, 262, 44, 46)) { setVolume(volume + 1); return; }
        if (hit(x, y, 194, 262, 46, 46)) { openList(LK_STATIONS); return; }
      }
      break;
    }
    case SCR_MENU: {
      if (hit(x, y, SW - 68, 0, 68, 34)) { screen = SCR_RADIO; drawRadio(); return; }
      for (int i = 0; i < 6; i++) {
        int bx, by, bw, bh;
        menuRect(i, bx, by, bw, bh);
        if (!hit(x, y, bx, by, bw, bh + 4)) continue;
        if (i == 0) openWifiSettings();
        else if (i == 1) openBt();
        else if (i == 2) openList(LK_COUNTRY);
        else if (i == 3) openList(LK_THEMES);
        else if (i == 4) {
          rot = (rot + 1) & 3;
          prefs.putInt("rot", rot);
          applyRotation();
          drawMenu();
        } else { screen = SCR_RADIO; drawRadio(); }
        return;
      }
      break;
    }
    case SCR_BT: {
      if (hit(x, y, SW - 68, 0, 68, 34)) { screen = SCR_MENU; drawMenu(); return; }
      int by = btBtnY(), bh = btBtnH(), bw = btBtnW();
      if (hit(x, y, btBtnX(0), by, bw, bh)) {
        btDevs.clear();
        btMsg = "Searching... (headphones in pairing mode)";
        kcxSend("AT+RESET");
        drawBt(); return;
      }
      if (hit(x, y, btBtnX(1), by, bw, bh)) {
        kcxSend("AT+DELVMLINK");
        delay(400);
        kcxSend("AT+RESET");
        btDevs.clear();
        btMsg = "Forgotten - tap Search to find headphones";
        drawBt(); return;
      }
      if (hit(x, y, btBtnX(2), by, bw, bh)) { setSpeaker(!speakerOn); drawBt(); return; }
      for (int i = 0; i < (int)btDevs.size() && i < 5; i++) {
        if (hit(x, y, 8, btDevY(i), SW - 16, btDevH())) {
          kcxSend("AT+ADDLINKADD=" + btDevs[i].addr);
          delay(400);
          kcxSend("AT+RESET");
          btMsg = "Connecting to " + btDevs[i].name + "...";
          drawBt(); return;
        }
      }
      break;
    }
    case SCR_LOCK:
      break;
    case SCR_CHARGE: {
      int cx = SW / 2, py = cpY() + 94;
      if (hit(x, y, cx - 90, py, 80, 42)) { screenOffNow(); return; }
      if (hit(x, y, cx + 10, py, 80, 42)) { screen = SCR_RADIO; drawRadio(); return; }
      break;
    }
    case SCR_OFF:
      wakeScreen();
      break;
    case SCR_LIST: {
      if (hit(x, y, SW - 68, 0, 68, 35)) {
        if (listKind == LK_COUNTRY) openList(LK_STATIONS);
        else { screen = SCR_RADIO; drawRadio(); }
        return;
      }
      if (listKind == LK_STATIONS && hit(x, y, SW - 146, 0, 76, 35)) { openList(LK_COUNTRY); return; }
      if (y < LST_Y) return;
      int idx = (int)((y - LST_Y + listOff) / listRowH);
      if (idx < 0 || idx >= listCount) return;
      if (listKind == LK_STATIONS) { screen = SCR_RADIO; drawRadio(); playStation(idx); }
      else if (listKind == LK_COUNTRY) chooseCountry(idx);
      else {
        applyTheme(idx);
        prefs.putInt("theme", themeIdx);
        drawListHeader();
        drawListBody();
      }
      break;
    }
  }
}

void handleTouch() {
  static bool wasTouched = false;
  static uint32_t lastTap = 0;
  static int sx = 0, sy = 0, lastY = 0;
  static float startOff = 0;
  static bool dragging = false;
  static bool listPress = false;

  int32_t x, y;
  bool t = readTouch(&x, &y);
  touchDown = t;
  if (t) lastTouchMs = millis();

  if (screen == SCR_LIST) {
    if (t && !wasTouched) {
      sx = x; sy = y; lastY = y; startOff = listOff; dragging = false; listVel = 0; listPress = true;
    } else if (t && wasTouched) {
      if (listPress && sy >= LST_Y) {
        if (!dragging && abs((int)y - sy) > 8) dragging = true;
        if (dragging) {
          float v = (float)(lastY - y);
          listVel = listVel * 0.4f + v * 0.6f;
          lastY = y;
          float before = listOff;
          setListOff(startOff + (sy - y));
          if (listOff != before) drawListBody();
        }
      }
    } else if (!t && wasTouched) {
      if (listPress) {
        if (!dragging) { listVel = 0; handleTap(sx, sy); }
        else listVel = constrain(listVel, -45.0f, 45.0f);
      }
      dragging = false;
      listPress = false;
    }
    wasTouched = t;
    return;
  }

  if (t && !wasTouched) {
    if (screen == SCR_LOCK) {
      if (millis() - lastLockTap < 450) { lastLockTap = 0; unlockScreen(); }
      else lastLockTap = millis();
    } else if (millis() - lastTap > 180) {
      lastTap = millis();
      handleTap(x, y);
    }
  }
  wasTouched = t;
}

// ======================================================================
//  Setup / loop
// ======================================================================
void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  pinMode(PIN_AMP_EN, OUTPUT);
  digitalWrite(PIN_AMP_EN, HIGH);
  stMux = xSemaphoreCreateMutex();

  bool codecOK = initCodec();          // audio chip first, before the screen/touch start
  lcd.init();
  lcd.setBrightness(220);

  C_BG        = tft.color565(10, 14, 22);
  C_PANEL     = tft.color565(24, 30, 42);
  C_PANEL2    = tft.color565(17, 22, 32);
  C_ACCENT    = tft.color565(255, 122, 0);
  C_ACCENT_DK = tft.color565(110, 52, 0);
  C_TEXT      = TFT_WHITE;
  C_DIM       = tft.color565(125, 135, 150);
  C_GOOD      = tft.color565(60, 200, 90);
  C_BAD       = tft.color565(235, 65, 60);
  C_WARN      = tft.color565(245, 195, 40);
  C_KEY       = tft.color565(45, 55, 72);

  prefs.begin("radio", false);
  rot = prefs.getInt("rot", 0) & 3;
  applyRotation();
  applyTheme(prefs.getInt("theme", 0));
  volume = prefs.getInt("vol", 12);
  countryCode = prefs.getString("cc", "");

  // internal flash storage (formats itself the very first time - takes a few seconds)
  tft.fillScreen(TFT_BLACK);
  tft.setFont(&fonts::Font2);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(C_DIM, TFT_BLACK);
  tft.drawString("Starting...", SW / 2, SH / 2);
  show();
  fsOK = FFat.begin(true);
  SD_MMC.setPins(SD_CLK, SD_CMD, SD_D0, SD_D1, SD_D2, SD_D3);
  sdOK = SD_MMC.begin();
  Serial.printf("SD card: %s\n", sdOK ? "OK" : "not found (that's fine)");
  Serial.printf("Internal storage: %s\n", fsOK ? "OK" : "not available - check partition scheme");
  makeChime();

  Audio::audio_info_callback = onAudioEvent;
  audio.setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT, I2S_MCLK);
  audio.setVolume(volume);
  if (!codecOK) Serial.println("ES8311 audio chip not found!");
  digitalWrite(PIN_AMP_EN, LOW);

  splash();

  size_t big = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  if (big > 1800000) {
    size_t sz = big - 1600000;
    if (sz > 4718592) sz = 4718592;
    rb = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM);
    if (rb) rbSize = sz;
  }
  Serial.printf("Rewind buffer: %u bytes\n", (unsigned)rbSize);

  speakerOn = prefs.getBool("spk", true);
  digitalWrite(PIN_AMP_EN, speakerOn ? LOW : HIGH);
  btEnabled = prefs.getBool("bt", false);
  if (btEnabled) startBtHardware();
  Serial.printf("Free memory after setup: %u\n", (unsigned)ESP.getFreeHeap());

  if (!codecOK) {
    tft.fillScreen(TFT_BLACK);
    tft.setFont(&fonts::FreeSansBold9pt7b);
    tft.setTextDatum(lgfx::textdatum_t::middle_center);
    tft.setTextColor(C_WARN, TFT_BLACK);
    tft.drawString("Audio chip not found", SW / 2, SH / 2);
    show();
    delay(2000);
  }

  loadSavedNets();
  curStation = prefs.getInt("station", 0);

  bool haveCountry = false;
  if (countryCode.length() && fsOK) haveCountry = loadStationFile(FFat, cachePath(countryCode).c_str(), stations);
  if (!haveCountry) loadBuiltin(stations);
  if (curStation >= (int)stations.size()) curStation = 0;

  xTaskCreatePinnedToCore(audioTask, "audio", 16384, nullptr, 3, nullptr, 0);

  if (autoConnect()) {
    if (countryCode.length() && !haveCountry) {
      int ci = currentCountryIdx();
      if (!fetchCountry(countryCode, COUNTRIES[ci].name)) countryCode = "";
      curStation = 0;
    }
    screen = SCR_RADIO;
    drawRadio();
    playStation(curStation);
  } else {
    screen = SCR_WIFI;
    scanNetworks();
  }
  lastTouchMs = millis();
}

void updateTimeShift() {
  static uint32_t last = 0;
  if (millis() - last < 400) return;
  last = millis();
  if (!rb || wPos == 0) { if (behindSec) { behindSec = 0; if (screen == SCR_RADIO) drawStatus(); } return; }
  uint32_t p = playPos();
  uint32_t w = wPos;
  int b = 0;
  bool live = !paused && (w - rPos) < 8192;
  if (!live && (int32_t)(w - p) > 0) b = (w - p) / (byteRate ? byteRate : 16000);
  if (b != behindSec) { behindSec = b; if (screen == SCR_RADIO) drawStatus(); }

  char t[100] = "";
  bool found = false;
  portENTER_CRITICAL(&infoMux);
  for (int i = 0; i < titleCount; i++) {
    int idx = (titleHead - 1 - i + 16) % 16;
    if ((int32_t)(p - titleMarks[idx].pos) >= 0) { strlcpy(t, titleMarks[idx].t, sizeof(t)); found = true; break; }
  }
  portEXIT_CRITICAL(&infoMux);
  if (found && strcmp(t, streamTitle) != 0) {
    portENTER_CRITICAL(&infoMux);
    strlcpy(streamTitle, t, sizeof(streamTitle));
    portEXIT_CRITICAL(&infoMux);
    titleChanged = true;
  }
}

void loop() {
  handleTouch();
  kcxPoll();
  checkCharging();
  updateTimeShift();

  // upload page for your logo / sound (starts once Wi-Fi is connected)
  if (!webOn && WiFi.status() == WL_CONNECTED) webStart();
  if (webOn) web.handleClient();

  static int lastState = -1;
  static bool lastWifi = true;
  static uint32_t lastBar = 0;
  static uint32_t lastAnim = 0;

  int st = audioState;
  if (st != lastState) {
    lastState = st;
    if (st == 3) failTime = millis();
    if (st == 2) retries = 0;
    if (screen == SCR_RADIO) { drawStatus(); drawControls(); drawWindow(); }
  }

  if (screen == SCR_LIST && !touchDown && fabsf(listVel) > 0.6f) {
    float before = listOff;
    setListOff(listOff + listVel);
    listVel *= 0.92f;
    if (listOff == before) listVel = 0;
    else drawListBody();
  }

  // turn the cassette reels / spin the record while it plays
  if (screen == SCR_RADIO && THEMES[themeIdx].style != STYLE_RADIO && st == 2 && millis() - lastAnim > 110) {
    lastAnim = millis();
    animPhase++;
    drawWindow();
  }

  // keep the song title up to date on the lock screen
  if (screen == SCR_LOCK && titleChanged) { titleChanged = false; drawLockInfo(); }

  if (st == 3 && !userStopped && retries < 5 && WiFi.status() == WL_CONNECTED &&
      millis() - failTime > 4000 && requestStation < 0) {
    retries++;
    requestStation = curStation;
  }

  if (screen == SCR_RADIO) {
    if (titleChanged)   { titleChanged = false; drawTitle(); }
    if (bitrateChanged) { bitrateChanged = false; drawStatus(); }
    bool w = WiFi.status() == WL_CONNECTED;
    if (w != lastWifi || millis() - lastBar > 10000) {
      lastWifi = w; lastBar = millis();
      drawTopBar(); drawStatus();
    }
  }
  pump();                     // send any changes to the screen
  delay(screen == SCR_LIST ? 2 : 10);
}