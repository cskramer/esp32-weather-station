#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TJpg_Decoder.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#ifdef LCD_ST7789
#include <Adafruit_ST7789.h>
#else
#include <Adafruit_ILI9341.h>
#endif
#include <SD.h>
#include <FS.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSans9pt7b.h>
#include <time.h>
#include <math.h>

struct CamSite { const char *name; float lat, lon, radius; const char *url; bool fill; bool small; };
bool drawCached(const CamSite *cam);
bool rawBegin(const CamSite *cam,int sw,int sh);
void rawEnd();

// ESP32-32E 2.8" display: ESP32-WROOM-32E (4 MB flash, no PSRAM), 320x240 SPI screen,
// XPT2046 resistive touch on its own SPI pins.
#define LCD_CS 15
#define LCD_DC 2
#define LCD_SCK 14
#define LCD_MOSI 13
#define LCD_MISO 12
#define LCD_BL 21
#define TOUCH_CS 33
#define TOUCH_IRQ 36
#define TOUCH_SCK 25
#define TOUCH_MOSI 32
#define TOUCH_MISO 39
// microSD slot (own SPI bus)
#define SD_CS 5
#define SD_SCK 18
#define SD_MISO 19
#define SD_MOSI 23

// Colors look inverted (like a photo negative)? Change this to true.
#define LCD_INVERT false
// Touch calibration: raw readings at the screen edges. If taps land in the wrong
// place, adjust these (swap a min and max to flip that axis). Remove the // in
// front of TOUCH_DEBUG to print raw values to the serial monitor.
#define TOUCH_X_MIN 200
#define TOUCH_X_MAX 3700
#define TOUCH_Y_MIN 240
#define TOUCH_Y_MAX 3800
//#define TOUCH_DEBUG

SPIClass lcdSPI(HSPI);
SPIClass sdSPI(VSPI);
bool sdOK=false;   // true when a microSD card was found at boot
#ifdef LCD_ST7789
Adafruit_ST7789 lcd(&lcdSPI, LCD_CS, LCD_DC, -1);
#else
Adafruit_ILI9341 lcd(&lcdSPI, LCD_DC, LCD_CS, -1);
#endif
Preferences prefs;

const uint16_t BG = 0x10A3;
const uint16_t PANEL = 0x21A7;
const uint16_t EDGE = 0x3A49;
const uint16_t WHITE = 0xFFFF;
const uint16_t MUTED = 0xAD55;
const uint16_t AQUA = 0x6EBC;
const uint16_t YELLOW = 0xFEA0;
const uint16_t GREEN = 0x864F;
const uint16_t RED = 0xF9A7;
const uint16_t BLUECARD = 0x1948;
const uint16_t ORANGE = 0xFD20;
const uint16_t SOFTBLUE = 0x64B9;
const uint16_t NIGHT_BG = 0x080F;
const uint16_t NIGHT_PANEL = 0x112A;
const uint16_t DAY_BG = 0x1123; // calmer navy for daytime
const uint16_t DAY_PANEL = 0x2228;
bool darkCity = true;
uint16_t uiBG = NIGHT_BG;
uint16_t uiPanel = NIGHT_PANEL;
String weatherUpdatedAt = "";


struct Location {
  String name = "Tokyo";
  String country = "Japan";
  float lat = 35.6762f;
  float lon = 139.6503f;
  float elev = NAN;  // meters; NAN = let Open-Meteo use its own terrain model
};
Location location;
struct SearchResult { String name, country, admin; float lat, lon; };
SearchResult searchResults[4];
int resultCount = 0;

String wifiName, wifiPass;
String statusText = "Starting";
String editBuffer;
String editTitle;
int keyboardMode = 0; // 0 alpha, 1 numbers
bool shiftKeys = true;
bool weatherValid = false;
bool timeConfigured = false;
bool touching = false;
bool displayFahrenheit = true;
float temperature = NAN, feels = NAN, wind = NAN;
int humidity = 0, weatherCode = -1, utcOffset = 9 * 3600; // Tokyo default
unsigned long lastWeatherAttempt = 0;
unsigned long lastClockPaint = 0;
unsigned long lastWiFiTry = 0;
bool refreshRequested = false;
// Auto-cycle through the saved places (Settings -> Cycle places).
// Cycle interval choices in minutes (0 = off). Each tap on the Settings button steps to the next.
const uint8_t CYCLE_CHOICES[] = {0, 1, 3, 5, 10};
const int CYCLE_CHOICE_COUNT = sizeof(CYCLE_CHOICES)/sizeof(CYCLE_CHOICES[0]);
int cycleChoice = 0;  // index into CYCLE_CHOICES
unsigned long lastCycle = 0;
bool autoCycle() { return CYCLE_CHOICES[cycleChoice] > 0; }
unsigned long cycleMs() { return (unsigned long)CYCLE_CHOICES[cycleChoice] * 60000UL; }
bool showWifiPassword = false;
bool wifiConnectionOK = false;
String wifiConnectionDetail;
String apiErrorDetail;

// Avoid ESP32 Arduino core Network identifier collision.
struct WifiScanEntry { String ssid; int rssi; };
WifiScanEntry networks[20];
int networkCount = 0;
int networkPage = 0;
String wifiScanMessage = "Not scanned";
String pendingSSID;

enum Page { HOME, SETTINGS, WIFI_LIST, CITY_SEARCH, CITY_RESULTS, KEYBOARD, WIFI_STATUS, PLACES };
Page page = HOME;
enum EditPurpose { WIFI_PASS, CITY_QUERY };
EditPurpose editPurpose = CITY_QUERY;

// Drawing helpers
void textAt(int x,int y,const String &s,uint16_t color=WHITE,int scale=2) {
  lcd.setTextColor(color); lcd.setTextSize(scale); lcd.setCursor(x,y); lcd.print(s);
}
void centered(int y,const String &s,uint16_t color=WHITE,int scale=2) {
  int x = max(4, (320-(int)s.length()*6*scale)/2);
  textAt(x,y,s,color,scale);
}
void button(int x,int y,int w,int h,const String &label,bool active=true,int size=2) {
  lcd.fillRoundRect(x,y,w,h,6,active?PANEL:EDGE);
  lcd.drawRoundRect(x,y,w,h,6,EDGE);
  int tx=x+max(4,(w-(int)label.length()*6*size)/2);
  int ty=y+(h-8*size)/2;
  textAt(tx,ty,label,active?WHITE:MUTED,size);
}
void heading(const String &name) {
  lcd.fillScreen(BG);
  textAt(9,9,name,AQUA,2);
  lcd.drawFastHLine(8,35,304,EDGE);
}
void homeFooter(const String &s);
void footer(const String &s) {
  if(page==HOME) { homeFooter(s); return; }
  lcd.fillRect(0,220,320,20,BG);
  textAt(8,226,s.substring(0,49),MUTED,1);
}
String trunc(const String &s,int n) { return s.length()<=n?s:s.substring(0,n-1)+"~"; }

const char* description(int c) {
  if(c==0) return "Clear";
  if(c==1) return "Mostly clear";
  if(c==2) return "Partly cloudy";
  if(c==3) return "Cloudy";
  if(c==45||c==48) return "Fog";
  if(c>=51&&c<=57) return "Drizzle";
  if(c>=61&&c<=67) return "Rain";
  if(c>=71&&c<=77) return "Snow";
  if(c>=80&&c<=82) return "Rain showers";
  if(c>=85&&c<=86) return "Snow showers";
  if(c>=95) return "Thunderstorms";
  return "Weather unavailable";
}

String clockText(bool date=false) {
  time_t now = time(nullptr);
  if(now < 1700000000) return date?"Waiting for time":"--:--";
  time_t local = now + utcOffset;
  struct tm parts;
  gmtime_r(&local,&parts);
  char out[40];
  strftime(out,sizeof(out),date?"%a, %b %d, %Y":"%I:%M %p",&parts);
  return String(out);
}

// The bundled Adafruit FreeSans fonts use proportional, smooth-shaped
// glyphs instead of the original chunky 5x7 block characters.
void smoothAt(int x,int baseline,const String &str,uint16_t color,
              const GFXfont *font) {
  lcd.setFont(font);
  lcd.setTextSize(1);
  lcd.setTextColor(color);
  lcd.setCursor(x,baseline);
  lcd.print(str);
  lcd.setFont(NULL);
}

void setCityTheme() {
  time_t now=time(nullptr);
  int hour=12;
  if(now > 1700000000) {
    time_t cityNow=now+utcOffset;
    struct tm p;
    gmtime_r(&cityNow,&p);
    hour=p.tm_hour;
  }
  darkCity=(hour<7 || hour>=19);
  uiBG=darkCity?NIGHT_BG:DAY_BG;
  uiPanel=darkCity?NIGHT_PANEL:DAY_PANEL;
}

void drawSun(int cx,int cy) {
  lcd.fillCircle(cx,cy,13,YELLOW);
  for(int i=0;i<8;i++) {
    float a=i*3.14159f/4;
    lcd.drawLine(cx+(int)(cos(a)*17),cy+(int)(sin(a)*17),
                 cx+(int)(cos(a)*22),cy+(int)(sin(a)*22),YELLOW);
  }
}
void drawCloud(int x,int y,uint16_t c=WHITE) {
  lcd.fillCircle(x+13,y+16,10,c);
  lcd.fillCircle(x+27,y+12,14,c);
  lcd.fillCircle(x+43,y+18,9,c);
  lcd.fillRoundRect(x+6,y+17,44,13,6,c);
}
void drawWeatherIcon(int code,int x,int y) {
  if(code==0 || code==1) drawSun(x+26,y+25);
  else if(code==2) {
    drawSun(x+38,y+13);
    drawCloud(x,y+10);
  } else if(code>=51 && code<=82) {
    drawCloud(x,y);
    for(int i=0;i<3;i++) lcd.drawLine(x+12+i*14,y+35,x+8+i*14,y+43,SOFTBLUE);
  } else if((code>=85 && code<=86) || (code>=71 && code<=77)) {
    drawCloud(x,y);
    for(int i=0;i<3;i++) {
      int q=x+12+i*14;
      lcd.drawLine(q-3,y+39,q+3,y+39,WHITE);
      lcd.drawLine(q,y+36,q,y+42,WHITE);
    }
  } else if(code>=95) {
    drawCloud(x,y);
    lcd.fillTriangle(x+30,y+30,x+19,y+44,x+29,y+43,YELLOW);
  } else drawCloud(x,y+6);
}

void wifiIndicator() {
  // Tiny radio-signal meter: signal bars, not a web-service indicator.
  int r=WiFi.RSSI();
  int bars=WiFi.status()!=WL_CONNECTED?0:r>-55?4:r>-67?3:r>-78?2:1;
  for(int i=0;i<4;i++) {
    int h=3+i*3;
    lcd.fillRect(243+i*6,23-h,4,h,i<bars?GREEN:EDGE);
  }
}

// Small antialiased-looking proportional font (GFX FreeFont is not true AA).
void smoothSmall(int x,int baseline,const String &str,uint16_t c) {
  smoothAt(x,baseline,str,c,&FreeSans9pt7b);
}
// ---- Webcam background ----
// This board has no PSRAM, so the picture is kept as a small JPEG in RAM and decoded
// straight to the screen. The info box at the bottom shows the picture darkened.
// One entry per place that gets a camera background. A place matches when it is
// within `radius` degrees (~111 km per degree) of the entry; if several match,
// the nearest one wins.
// fill=false: shrink the whole picture to fit (dark bars if the shape differs).
// fill=true : shrink, then crop the center so the picture covers the whole screen.
// small=true : the picture is small (about 90 KB or less). It is kept in RAM, so it
//             survives screen redraws.
// small=false: a large (e.g. 1080p) picture. It is never stored: it is decoded straight
//             from the network to the screen, so a redraw means downloading it again.
const CamSite CAM_SITES[] = {
  {"Kiruna", 67.8558f, 20.2253f, 0.3f, "http://www.reservoirproduction.se/destination/Images/latest.jpg", true, true},
  {"Pikes Peak", 38.8405f, -105.0443f, 0.05f, "https://websvc.coloradosprings.gov/ppcam/COGEntry.jpg", true, false},
  {"Greeley", 40.4233f, -104.7091f, 0.15f, "https://liveviewstorage120914.blob.core.windows.net/liveview-storage/image.jpg", true, false},
  {"Colorado Springs", 38.8339f, -104.8214f, 0.3f, "https://mediaassets.koaa.com/weatherimages/COS_STUDIO_KOAA_DIRECT_FEED.jpg", true, false},
  // To add another: {"Name", lat, lon, radius, "https://...jpg", fill, small},
};
const int CAM_SITE_COUNT = sizeof(CAM_SITES)/sizeof(CAM_SITES[0]);
const CamSite *bgSite = nullptr;   // which site the stored picture belongs to
const size_t CAM_MAX_BYTES = 90000;  // largest picture this board will download
const unsigned long CAM_INTERVAL_MS = 300000UL; // 5 minutes
bool bgValid = false;
bool pictureOnScreen = false;  // a streamed (large) picture is currently drawn on the home screen
uint8_t *camBuf = nullptr;  // the downloaded JPEG
size_t camLen = 0;
uint8_t camScale = 1;
int camOffX = 0, camOffY = 0;
unsigned long lastCamAttempt = 0;
String camDetail;

// The camera background applies only to places listed in CAM_SITES.
const CamSite *currentCam() {
  const CamSite *best=nullptr;
  float bestD2=1e9f;
  for(int i=0;i<CAM_SITE_COUNT;i++) {
    float dLat=location.lat-CAM_SITES[i].lat;
    float dLon=(location.lon-CAM_SITES[i].lon)*cosf(location.lat*0.0174533f);
    float d2=dLat*dLat+dLon*dLon;
    if(d2<CAM_SITES[i].radius*CAM_SITES[i].radius && d2<bestD2) {best=&CAM_SITES[i]; bestD2=d2;}
  }
  return best;
}
// Only places whose picture fits on this board are fetched.
bool camEnabled() { return currentCam()!=nullptr; }
// Only show the stored picture if it belongs to the place currently selected.
bool bgActive() { return bgValid && camBuf && bgSite && bgSite==currentCam(); }

void blit(int x,int y,int w,int h,uint16_t *px) {
  lcd.startWrite();
  lcd.setAddrWindow(x,y,w,h);
  lcd.writePixels(px,(uint32_t)w*h);
  lcd.endWrite();
}
// ---- Translucent info box ----
// The bottom info box (y >= 150) shows the picture darkened to half brightness.
// There is no room for a full copy of the screen, so the darkened box area is kept as
// a compact 8-bit (RGB332, dithered) copy; text is erased by redrawing from that copy.
const int BOX_Y=150, BOX_H=90;
uint8_t *boxBg=nullptr;   // 320 x 90 bytes
bool boxPic=false;        // true while the box holds a picture instead of a solid color
inline uint8_t to332(uint16_t c,int x,int y) {
  static const int bay[4]={0,2,3,1};
  int t=bay[(x&1)|((y&1)<<1)];
  int r=((c>>11)&31)+t, g=((c>>5)&63)+2*t, b=(c&31)+2*t;
  if(r>31) r=31;
  if(g>63) g=63;
  if(b>31) b=31;
  return ((r>>2)<<5)|((g>>3)<<2)|(b>>3);
}
inline uint16_t from332(uint8_t v) {
  uint16_t r3=v>>5, g3=(v>>2)&7, b2=v&3;
  return (((r3<<2)|(r3>>1))<<11)|(((g3<<3)|g3)<<5)|((b2<<3)|(b2<<1)|(b2>>1));
}
inline uint16_t shade(uint16_t c) { return (c>>1)&0x7BEF; }   // half brightness
void beginBox() {
  if(!boxBg) return;
  memset(boxBg,0,320*BOX_H);
  boxPic=true;
  lcd.fillRect(0,BOX_Y,320,BOX_H,0);
}

// JPEG decoder output: draw each block on the screen, clipped to the visible area.
// Rows in the info box are darkened and copied into boxBg.
bool lcdOutput(int16_t x,int16_t y,uint16_t w,uint16_t h,uint16_t *bmp) {
  int dx=x+camOffX, dy=y+camOffY;
  if(dy>=240 || dx>=320 || dy+(int)h<=0 || dx+(int)w<=0) return true;
  if(dx>=0 && dx+(int)w<=320 && dy>=0 && dy+(int)h<=BOX_Y) { blit(dx,dy,w,h,bmp); return true; }
  static uint16_t line[320];
  for(int r=0;r<(int)h;r++) {
    int yy=dy+r;
    if(yy<0 || yy>=240) continue;
    int c0=dx<0?-dx:0;
    int c1=(dx+(int)w>320)?(320-dx):(int)w;
    if(c1<=c0) continue;
    const uint16_t *src=bmp+r*w+c0;
    int n=c1-c0;
    if(yy<BOX_Y || !boxBg) { blit(dx+c0,yy,n,1,(uint16_t*)src); continue; }
    uint8_t *store=boxBg+(yy-BOX_Y)*320+dx+c0;
    for(int i=0;i<n;i++) {
      uint8_t v=to332(src[i],dx+c0+i,yy);
      store[i]=v;
      line[i]=shade(from332(v));
    }
    blit(dx+c0,yy,n,1,line);
  }
  return true;
}
void initBackground() {
  boxBg=(uint8_t*)malloc(320*BOX_H);  // allocated once at boot, while memory is not fragmented
  TJpgDec.setCallback(lcdOutput);
  TJpgDec.setSwapBytes(false);
}
// keep=true: a streamed picture is already on screen, so leave it and only redraw on top.
void paintBackground(bool keep) {
  if(keep) return;
  pictureOnScreen=false;
  boxPic=false;
  lcd.fillScreen(uiBG);
  if(bgActive()) {
    beginBox();
    TJpgDec.setJpgScale(camScale);
    TJpgDec.drawJpg(0,0,camBuf,camLen);
  } else {
    const CamSite *c=currentCam();
    if(sdOK && c && drawCached(c)) return;   // last saved picture, shown right away
    Serial.printf("[%lu] no saved picture for %s (%s): download requested\n",millis()/1000,c?c->name:"-",camDetail.c_str());
    if(c) lastCamAttempt=0;                  // no picture yet: download one soon
  }
}
// Small buttons are solid panels; the big info box is translucent (see darkRect).
void panelFill(int x,int y,int w,int h,int r) {
  lcd.fillRoundRect(x,y,w,h,r,uiPanel);
  lcd.drawRoundRect(x,y,w,h,r,EDGE);
}
// Erases an area of the info box: restores the darkened picture, or a solid color.
void darkRect(int x,int y,int w,int h) {
  if(boxPic && boxBg && y>=BOX_Y && x>=0 && x+w<=320 && y+h<=240) {
    static uint16_t line[320];
    for(int r=0;r<h;r++) {
      const uint8_t *st=boxBg+(y+r-BOX_Y)*320+x;
      for(int i=0;i<w;i++) line[i]=shade(from332(st[i]));
      blit(x,y+r,w,1,line);
    }
    return;
  }
  lcd.fillRect(x,y,w,h,uiPanel);
}
void homeFooter(const String &s) {
  darkRect(0,212,244,28);
  textAt(8,226,s.substring(0,36),MUTED,1);
}

void metricCard(int x,int y,int w,const String &label,
                const String &value,uint16_t accent) {
  panelFill(x,y,w,44,8);
  lcd.fillRoundRect(x+6,y+7,3,29,2,accent);
  // Compact header leaves room for the large value.
  textAt(x+15,y+6,label,MUTED,1);
  textAt(x+15,y+20,value,WHITE,2);
}

bool clockDirty=true;
String lastClockKey;

// Text with a 1px black shadow so it stays readable straight on the picture.
void shadowSmooth(int x,int baseline,const String &str) {
  smoothAt(x+1,baseline+1,str,0x0000,&FreeSans9pt7b);
  smoothAt(x,baseline,str,WHITE,&FreeSans9pt7b);
}
void smoothRight(int xr,int baseline,const String &str,uint16_t color,const GFXfont *font) {
  int16_t bx,by; uint16_t bw,bh;
  lcd.setFont(font); lcd.setTextSize(1);
  lcd.getTextBounds(str,0,baseline,&bx,&by,&bw,&bh);
  lcd.setFont(NULL);
  smoothAt(xr-(int)bw,baseline,str,color,font);
}

// Time and date, bottom-left. Only repaints when the text changes.
void drawClockOnly() {
  if(page!=HOME) return;
  time_t now=time(nullptr);
  String t="--:--", ap="", dateStr="Syncing time...";
  if(now>=1700000000) {
    time_t local=now+utcOffset;
    struct tm p;
    gmtime_r(&local,&p);
    char digits[10],meridian[4],d[30];
    strftime(digits,sizeof(digits),"%I:%M",&p);
    strftime(meridian,sizeof(meridian),"%p",&p);
    strftime(d,sizeof(d),"%a %b %d",&p);
    t=String(digits);
    if(t.startsWith("0")) t.remove(0,1);
    ap=String(meridian);
    dateStr=String(d);
  }
  String key=t+ap+dateStr;
  if(!clockDirty && key==lastClockKey) return;
  clockDirty=false; lastClockKey=key;
  darkRect(0,152,170,48);
  int16_t bx,by; uint16_t bw,bh;
  lcd.setFont(&FreeSansBold12pt7b); lcd.setTextSize(1);
  lcd.getTextBounds(t,8,176,&bx,&by,&bw,&bh);
  lcd.setFont(NULL);
  smoothAt(8,176,t,WHITE,&FreeSansBold12pt7b);
  if(ap.length()) textAt((int)bx+(int)bw+6,168,ap,AQUA,1);
  smoothSmall(8,194,dateStr,MUTED);
}

void home() {
  bool keepPic = pictureOnScreen && page==HOME && bgSite && bgSite==currentCam();
  { const CamSite *cc=currentCam();
    Serial.printf("[%lu] home() keep=%d onScreen=%d page=%d bgSite=%s cam=%s\n",millis()/1000,(int)keepPic,(int)pictureOnScreen,(int)page,bgSite?bgSite->name:"-",cc?cc->name:"-"); }
  page=HOME;
  setCityTheme();
  paintBackground(keepPic);

  // Top: place name drawn straight on the picture, signal bars and SET.
  String placeLabel = location.name + ", " + location.country;
  shadowSmooth(8,19,trunc(placeLabel,24));
  wifiIndicator();
  panelFill(272,8,38,23,5);
  textAt(279,16,"SET",WHITE,1);

  // Bottom: one information box across the screen.
  darkRect(0,150,320,90);
  lcd.drawFastHLine(0,150,320,EDGE);
  clockDirty=true;
  drawClockOnly();

  // Temperature, right side.
  String temp=weatherValid?String(temperature,0):"--";
  int16_t tx,ty; uint16_t tw,th;
  lcd.setFont(&FreeSansBold12pt7b); lcd.setTextSize(1);
  lcd.getTextBounds(temp,0,176,&tx,&ty,&tw,&th);
  lcd.setFont(NULL);
  int tempX=312-22-(int)tw;
  smoothAt(tempX,176,temp,YELLOW,&FreeSansBold12pt7b);
  lcd.drawCircle(tempX+(int)tw+5,163,2,AQUA);                 // degree sign
  textAt(tempX+(int)tw+9,160,displayFahrenheit?"F":"C",AQUA,2);

  // Conditions under the temperature.
  smoothRight(312,194,trunc(description(weatherCode),22),WHITE,&FreeSans9pt7b);

  // Feels / humidity / wind on one line.
  String f=weatherValid?String(feels,0)+(displayFahrenheit?"F":"C"):"--";
  String h=weatherValid?String(humidity)+"%":"--";
  String w=weatherValid?String(wind,0)+(displayFahrenheit?"mph":"kmh"):"--";
  textAt(8,203,"FEELS",MUTED,1);    textAt(42,203,f,WHITE,1);
  textAt(112,203,"HUMIDITY",MUTED,1); textAt(166,203,h,WHITE,1);
  textAt(216,203,"WIND",MUTED,1);   textAt(246,203,w,WHITE,1);

  textAt(259,221,"REFRESH",AQUA,1);   // plain text on the panel; the old button area still works for taps
  footer(statusText);
}
void settings() {
  page=SETTINGS; heading("Settings");
  button(12,40,296,30,"Wi-Fi networks",true,2);
  button(12,74,296,30,"Choose city",true,2);
  button(12,108,296,30,"Saved places",true,2);
  button(12,142,296,30,cycleChoice==0?String("Cycle places: Off"):String("Cycle: every ")+String((int)CYCLE_CHOICES[cycleChoice])+" min",true,2);
  button(12,176,296,30,displayFahrenheit?"Units: Fahrenheit":"Units: Celsius",true,2);
  button(12,210,296,26,"Back");
}

// Saved places: fixed presets with their own menu, separate from the city search.
// To add one (up to 4): add a line here. elev is meters, or NAN to use the terrain model.
struct Preset { const char *name; const char *country; float lat, lon, elev; };
const Preset PRESETS[] = {
  {"Kiruna",  "Sweden", 67.8558f,  20.2253f, NAN},
  {"Greeley", "USA",    40.4233f, -104.7091f, NAN},
  {"Pikes Peak", "USA", 38.8405f, -105.0443f, 4302},
  {"Colorado Springs", "USA", 38.8339f, -104.8214f, NAN},
};
const int PRESET_COUNT = sizeof(PRESETS)/sizeof(PRESETS[0]);
void placesMenu() {
  page=PLACES; heading("Saved places");
  for(int i=0;i<PRESET_COUNT && i<4;i++) {
    String label=String(PRESETS[i].name)+", "+PRESETS[i].country;
    button(12,42+i*40,296,34,label,true,2);
  }
  button(12,202,296,30,"Back",true,1);
}
void wifiList() {
  page=WIFI_LIST; heading("Wi-Fi networks");
  int start=networkPage*4;
  for(int i=0;i<4;i++) {
    int ix=start+i;
    if(ix<networkCount) button(10,42+i*37,300,32,trunc(networks[ix].ssid,28),true,1);
  }
  button(10,193,88,30,"PREV",true,1);
  button(104,193,110,30,"RESCAN",true,1);
  button(220,193,90,30,"NEXT",true,1);
  footer(networkCount?String(networkCount)+" networks found":wifiScanMessage);
}
void citySearch() {
  page=CITY_SEARCH; heading("Choose city");
  textAt(13,49,"Search any city worldwide",MUTED,1);
  button(12,80,296,44,"Enter city name");
  button(12,143,296,40,"Back");
  footer("Search by city, then select a result");
}
void cityResults() {
  page=CITY_RESULTS; heading("Choose a result");
  for(int i=0;i<resultCount;i++) {
    String label=searchResults[i].name;
    if(searchResults[i].admin.length()) label+=", "+searchResults[i].admin;
    label+=", "+searchResults[i].country;
    button(10,42+i*40,300,36,trunc(label,43),true,1);
  }
  button(10,202,300,30,"Back to search",true,1);
  footer(resultCount?"Tap the matching location":"No matches; try another spelling");
}

String keyRows[2][3] = {
  {"QWERTYUIOP","ASDFGHJKL","ZXCVBNM.-"},
  {"1234567890","@#$%&*()-","_+/:;!?.,"}
};
void keyboard() {
  page=KEYBOARD; heading(editTitle);
  lcd.fillRoundRect(8,40,304,32,4,PANEL);
  String shown=editBuffer;
  if(editPurpose==WIFI_PASS && !showWifiPassword) {
    shown="";
    for(size_t i=0;i<editBuffer.length();i++) shown+='*';
  }
  if(shown.length()>38) shown=shown.substring(shown.length()-38);
  // Wi-Fi password visibility toggle sits above the keyboard at right.
  // Reserve the rightmost 60px of the input area for the toggle.
  if(editPurpose==WIFI_PASS) {
    if(shown.length()>37) shown=shown.substring(shown.length()-37);
    textAt(13,51,shown,WHITE,1);
    button(250,42,60,28,showWifiPassword?"HIDE":"SHOW",true,1);
  } else textAt(13,51,shown,WHITE,1);
  for(int row=0;row<3;row++) {
    String keys=keyRows[keyboardMode][row];
    int count=keys.length();
    int w=300/count;
    for(int i=0;i<count;i++) {
      String k=keys.substring(i,i+1);
      if(!shiftKeys && keyboardMode==0) k.toLowerCase();
      button(10+i*w,80+row*36,w-2,32,k,true,1);
    }
  }
  button(10,190,47,36,keyboardMode?"ABC":"123",true,1);
  button(60,190,44,36,"CAP",true,1);
  button(107,190,72,36,"SPACE",true,1);
  button(182,190,44,36,"DEL",true,1);
  button(229,190,43,36,"OK",true,1);
  button(275,190,35,36,"X",true,1);
}

void wifiStatusPage() {
  page=WIFI_STATUS;
  heading("Wi-Fi connection");
  textAt(12,45,trunc(pendingSSID,46),AQUA,1);
  if(wifiConnectionOK) {
    textAt(12,74,"CONNECTED",GREEN,2);
    textAt(12,111,"IP: "+WiFi.localIP().toString(),WHITE,1);
    textAt(12,132,"Signal: "+String(WiFi.RSSI())+" dBm",MUTED,1);
    button(12,179,296,43,"DONE");
    footer("Wi-Fi saved. Weather will update.");
  } else {
    textAt(12,72,"CONNECTION FAILED",RED,2);
    textAt(12,109,trunc(wifiConnectionDetail,47),WHITE,1);
    button(12,145,142,36,"EDIT PASS",true,1);
    button(165,145,143,36,"RETRY",true,1);
    button(12,192,296,34,"NETWORKS",true,1);
    footer("Password not saved. Try again.");
  }
}

void saveSettings() {
  prefs.begin("weather",false);
  prefs.putString("ssid",wifiName);
  prefs.putString("password",wifiPass);
  prefs.putString("city",location.name);
  prefs.putString("country",location.country);
  prefs.putFloat("latitude",location.lat);
  prefs.putFloat("longitude",location.lon);
  prefs.putBool("fahrenheit",displayFahrenheit);
  prefs.putFloat("elev",location.elev);
  prefs.putUChar("cyc",(uint8_t)cycleChoice);
  prefs.end();
}
void loadSettings() {
  prefs.begin("weather",true);
  wifiName=prefs.getString("ssid","");
  wifiPass=prefs.getString("password","");
  location.name=prefs.getString("city","Tokyo");
  location.country=prefs.getString("country","Japan");
  location.lat=prefs.getFloat("latitude",35.6762f);
  location.lon=prefs.getFloat("longitude",139.6503f);
  displayFahrenheit=prefs.getBool("fahrenheit",true);
  location.elev=prefs.getFloat("elev",NAN);
  cycleChoice=prefs.getUChar("cyc",0);
  if(cycleChoice<0 || cycleChoice>=CYCLE_CHOICE_COUNT) cycleChoice=0;
  prefs.end();
}

String urlEncode(const String &in) {
  const char *hex="0123456789ABCDEF"; String out;
  for(size_t i=0;i<in.length();i++) {
    unsigned char c=(unsigned char)in[i];
    if(isalnum(c)||c=='-'||c=='_'||c=='.'||c=='~') out+=(char)c;
    else {out+='%'; out+=hex[c>>4]; out+=hex[c&15];}
  }
  return out;
}

// Early prototype: TLS server certificates are not yet verified.
// Do not use on an untrusted Wi-Fi network until CA validation is added.
bool getJson(const String &url, JsonDocument &doc) {
  // This board has no PSRAM: drop the stored picture if RAM is too tight for the TLS
  // handshake. The loop downloads it again right afterwards.
  if(camBuf && ESP.getMaxAllocHeap()<60000) {
    free(camBuf); camBuf=nullptr; bgValid=false; bgSite=nullptr; lastCamAttempt=0;
  }
  WiFiClientSecure client;
  client.setInsecure(); // Prototype only; validate TLS before deployment.
  HTTPClient http;
  http.setTimeout(15000);
  http.useHTTP10(true); // Request unchunked body for reliable ESP32 parsing.
  apiErrorDetail = "";
  Serial.println("API URL: " + url);
  if (!http.begin(client, url)) {
    apiErrorDetail = "HTTP initialization failed";
    Serial.println(apiErrorDetail);
    return false;
  }
  http.addHeader("Accept", "application/json");
  int code = http.GET();
  Serial.printf("API HTTP status: %d, content length: %d\n", code, http.getSize());
  if (code != HTTP_CODE_OK) {
    apiErrorDetail = "HTTP " + String(code);
    if (code < 0) apiErrorDetail += ": " + http.errorToString(code);
    String response = http.getString();
    Serial.println(apiErrorDetail);
    Serial.println("Response preview: " + response.substring(0, 300));
    http.end();
    return false;
  }
  // Buffer the complete body before parsing. Previous stream parsing could
  // produce InvalidInput when the stream was empty or transfer-encoded.
  String response = http.getString();
  http.end();
  Serial.printf("API response bytes: %u\n", (unsigned)response.length());
  if (response.isEmpty()) {
    apiErrorDetail = "Empty API response";
    Serial.println(apiErrorDetail);
    return false;
  }
  DeserializationError err = deserializeJson(doc, response);
  if (err) {
    apiErrorDetail = "JSON: " + String(err.c_str());
    Serial.println(apiErrorDetail);
    Serial.println("Response preview: " + response.substring(0, 300));
    return false;
  }
  return true;
}

bool attemptWifi(const String &name,const String &pass) {
  if(name.isEmpty()) {wifiConnectionDetail="No Wi-Fi network selected";return false;}
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(150);
  WiFi.setAutoReconnect(true);
  WiFi.begin(name.c_str(),pass.c_str());
  for(int i=0;i<60 && WiFi.status()!=WL_CONNECTED;i++) delay(200);
  if(WiFi.status()==WL_CONNECTED) {
    configTime(0,0,"pool.ntp.org","time.nist.gov");
    Serial.println("NTP synchronization requested (UTC)");
    lastWeatherAttempt=0;
    refreshRequested=true;
    wifiConnectionDetail="Connected";
    Serial.printf("Wi-Fi connected, IP: %s\n",WiFi.localIP().toString().c_str());
    return true;
  }
  wl_status_t code=WiFi.status();
  if(code==WL_NO_SSID_AVAIL) wifiConnectionDetail="Network not found (SSID)";
  else if(code==WL_CONNECT_FAILED) wifiConnectionDetail="Authentication or connection rejected";
  else if(code==WL_DISCONNECTED) wifiConnectionDetail="Timed out; check password / signal";
  else wifiConnectionDetail="Status "+String((int)code)+"; check credentials";
  Serial.println("Wi-Fi failed: "+wifiConnectionDetail);
  return false;
}
void connectWifi() {
  if(wifiName.isEmpty()) {statusText="Set up Wi-Fi in Settings";return;}
  statusText="Connecting to Wi-Fi...";
  if(attemptWifi(wifiName,wifiPass)) statusText="Connected: "+wifiName;
  else statusText="Wi-Fi failed: "+wifiConnectionDetail;
  Serial.println(statusText);
}
void connectSelectedWifi() {
  heading("Connecting to Wi-Fi");
  textAt(12,60,trunc(pendingSSID,46),AQUA,1);
  textAt(12,100,"Please wait...",WHITE,2);
  wifiConnectionOK=attemptWifi(pendingSSID,editBuffer);
  if(wifiConnectionOK) {
    wifiName=pendingSSID;
    wifiPass=editBuffer;
    saveSettings();
    statusText="Connected: "+wifiName;
  } else {
    statusText="Wi-Fi failed: "+wifiConnectionDetail;
  }
  wifiStatusPage();
}

void scanWifi() {
  heading("Scanning Wi-Fi...");
  textAt(12,65,"Searching 2.4 GHz...",WHITE,2);
  Serial.println("[WiFi] Starting scan");
  // Old connection attempts can interfere with scans after moving.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false); // do NOT erase saved credentials
  WiFi.mode(WIFI_STA);
  delay(350);
  WiFi.scanDelete();
  int n=WiFi.scanNetworks(false, true, false, 350, 0);
  Serial.printf("[WiFi] scanNetworks returned: %d\\n",n);
  if(n < 0) {
    // Recover from a busy/stale radio after an unsuccessful scan.
    WiFi.scanDelete();
    WiFi.mode(WIFI_OFF);
    delay(400);
    WiFi.mode(WIFI_STA);
    delay(400);
    n=WiFi.scanNetworks(false, true, false, 400, 0);
    Serial.printf("[WiFi] retry returned: %d\\n",n);
  }
  networkCount=0;
  if(n>0) {
    for(int i=0;i<n && networkCount<20;i++) {
      String name=WiFi.SSID(i);
      if(name.isEmpty()) continue;
      bool duplicate=false;
      for(int j=0;j<networkCount;j++) if(networks[j].ssid==name) duplicate=true;
      if(duplicate) continue;
      networks[networkCount].ssid=name;
      networks[networkCount].rssi=WiFi.RSSI(i);
      Serial.printf("[WiFi] found: %s (%d dBm)\\n",name.c_str(),networks[networkCount].rssi);
      networkCount++;
    }
  }
  if(n==-2) wifiScanMessage="Scan failed (-2); RESCAN";
  else if(n==-1) wifiScanMessage="Scan busy (-1); RESCAN";
  else if(n==0) wifiScanMessage="No 2.4GHz networks found";
  else if(networkCount==0) wifiScanMessage="Only hidden SSIDs found";
  else wifiScanMessage=String(networkCount)+" networks";
  Serial.println("[WiFi] "+wifiScanMessage);
  WiFi.scanDelete();
  networkPage=0;
  wifiList();
}
void searchCity(const String &q) {
  heading("Searching...");
  if(WiFi.status()!=WL_CONNECTED) {statusText="Connect Wi-Fi first"; citySearch(); footer(statusText); return;}
  JsonDocument doc;
  String url="https://geocoding-api.open-meteo.com/v1/search?name="+urlEncode(q)+"&count=4&language=en&format=json";
  if(!getJson(url,doc)) {statusText="City search failed"; citySearch(); footer(statusText); return;}
  resultCount=0;
  JsonArray results=doc["results"].as<JsonArray>();
  for(JsonObject item:results) {
    if(resultCount>=4) break;
    SearchResult &r=searchResults[resultCount++];
    r.name=item["name"].as<String>();
    r.country=item["country"].as<String>();
    r.admin=item["admin1"].as<String>();
    r.lat=item["latitude"].as<float>();
    r.lon=item["longitude"].as<float>();
  }
  cityResults();
}
void updateWeather() {
  if(WiFi.status()!=WL_CONNECTED) {statusText="Offline - Wi-Fi unavailable"; if(page==HOME) footer(statusText); return;}
  statusText="Updating weather..."; if(page==HOME) footer(statusText);
  String url="https://api.open-meteo.com/v1/forecast?latitude="+String(location.lat,5)+
    "&longitude="+String(location.lon,5)+
    "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m"+
    String("&temperature_unit=")+(displayFahrenheit?"fahrenheit":"celsius")+
    String("&wind_speed_unit=")+(displayFahrenheit?"mph":"kmh")+
    "&timezone=auto"+
    (isnan(location.elev)?String(""):String("&elevation=")+String(location.elev,0));
  JsonDocument doc;
  if(!getJson(url,doc)) {
    statusText="Weather: "+apiErrorDetail;
    if(page==HOME) footer(statusText);
    return;
  }
  JsonObject cur=doc["current"].as<JsonObject>();
  if(cur.isNull()||cur["temperature_2m"].isNull()) {
    statusText="Weather JSON missing readings";
    Serial.println(statusText);
    if(page==HOME) footer(statusText);
    return;
  }
  temperature=cur["temperature_2m"].as<float>();
  feels=cur["apparent_temperature"].as<float>();
  humidity=cur["relative_humidity_2m"].as<int>();
  wind=cur["wind_speed_10m"].as<float>();
  weatherCode=cur["weather_code"].as<int>();
  utcOffset=doc["utc_offset_seconds"] | 0;
  timeConfigured=true;
  weatherValid=true;
  weatherUpdatedAt=cur["time"].as<String>();
  if(weatherUpdatedAt.length()>11) weatherUpdatedAt=weatherUpdatedAt.substring(11,16);
  statusText="Weather updated "+weatherUpdatedAt;
  Serial.printf("Weather %.1f, UTC offset %d\n",temperature,utcOffset);
  if(page==HOME) home();
}

// Download the camera picture into a small RAM buffer. It is decoded to the screen by
// paintBackground(), so nothing but the JPEG itself is kept.
// ---- Large pictures: decode while downloading, nothing is stored ----
// Uses the JPEG decoder inside TJpg_Decoder directly, feeding it from the network.
static WiFiClient *camStream=nullptr;
static unsigned long camStreamLast=0;
size_t camIn(JDEC *jd,uint8_t *buf,size_t len) {
  uint8_t skip[64];
  size_t got=0;
  while(got<len) {
    int avail=camStream->available();
    if(avail<=0) {
      if(!camStream->connected() || millis()-camStreamLast>8000) break;
      delay(2); continue;
    }
    size_t take=len-got;
    if((size_t)avail<take) take=avail;
    if(buf) take=camStream->readBytes(buf+got,take);
    else { if(take>sizeof(skip)) take=sizeof(skip); take=camStream->readBytes(skip,take); }
    if(!take) break;
    got+=take; camStreamLast=millis();
  }
  return got;
}
int camOut(JDEC *jd,void *bmp,JRECT *r) {
  // Stop once the decoder is below the visible picture area (saves download time).
  if((int)r->top+camOffY>=240) return 0;
  lcdOutput(r->left,r->top,r->right+1-r->left,r->bottom+1-r->top,(uint16_t*)bmp);
  return 1;
}
bool camBadFormat=false;
// Decode a JPEG from any source (network or SD file) straight to the screen.
bool decodeJpegTo(const CamSite *cam,size_t (*in)(JDEC*,uint8_t*,size_t),int (*out)(JDEC*,void*,JRECT*),bool toScreen) {
  static JDEC jd;
  camBadFormat=false;
  void *pool=malloc(TJPGD_WORKSPACE_SIZE);
  if(!pool) {camDetail="out of memory"; return false;}
  JRESULT rc=jd_prepare(&jd,in,pool,TJPGD_WORKSPACE_SIZE,nullptr);
  if(rc!=JDR_OK) {
    free(pool);
    camBadFormat=(rc==JDR_FMT1||rc==JDR_FMT2||rc==JDR_FMT3);
    camDetail="bad or progressive JPEG ("+String((int)rc)+")"; return false;
  }
  uint8_t shift=0;   // decoder scale: 0=1/1, 1=1/2, 2=1/4, 3=1/8
  if(cam->fill) {
    for(uint8_t sh=1; sh<=3; sh++)
      if((jd.width>>sh)>=320 && (jd.height>>sh)>=240) shift=sh;
  } else {
    while(shift<3 && ((jd.width>>shift)>320 || (jd.height>>shift)>240)) shift++;
  }
  int iw=jd.width>>shift, ih=jd.height>>shift;
  // A picture shorter than the screen sits at the bottom, so the info box is all picture;
  // the leftover bar is at the top, behind the place name.
  camOffX=(320-iw)/2; camOffY=(ih<240)?(240-ih):(240-ih)/2;
  if(toScreen) {bgSite=cam; pictureOnScreen=true; beginBox();}  // from here on the screen is being overwritten
  else if(!rawBegin(cam,jd.width>>shift,jd.height>>shift)) {free(pool); camDetail="out of memory"; return false;}
  rc=jd_decomp(&jd,out,shift);
  if(!toScreen) rawEnd();
  free(pool);
  if(rc!=JDR_OK && rc!=JDR_INTR) {camDetail="decode error "+String((int)rc); return false;}
  camDetail="ok";
  return true;
}

bool decodeJpeg(const CamSite *cam,size_t (*in)(JDEC*,uint8_t*,size_t)) { return decodeJpegTo(cam,in,camOut,true); }

bool fetchCameraStream(const CamSite *cam) {
  if(camBuf) {free(camBuf); camBuf=nullptr;}
  bgValid=false; bgSite=nullptr;
  WiFiClient plain;
  WiFiClientSecure secure;
  secure.setInsecure();
  HTTPClient http;
  http.setTimeout(10000);
  http.useHTTP10(true);
  bool https=String(cam->url).startsWith("https");
  if(!(https ? http.begin(secure,cam->url) : http.begin(plain,cam->url))) {camDetail="HTTP init failed"; return false;}
  int code=http.GET();
  if(code!=HTTP_CODE_OK) {camDetail="HTTP "+String(code); http.end(); return false;}
  camStream=http.getStreamPtr();
  if(!camStream) {camDetail="empty reply from camera"; http.end(); return false;}
  camStreamLast=millis();
  bool ok=decodeJpeg(cam,camIn);
  http.end(); camStream=nullptr;
  return ok;
}

// ---- microSD cache: the last good picture of each camera is kept on the card ----
static File camFile;
size_t camFileIn(JDEC *jd,uint8_t *buf,size_t len) {
  if(buf) return camFile.read(buf,len);
  camFile.seek(camFile.position()+len);
  return len;
}
void camPath(const CamSite *cam,char *out,size_t n,bool tmp) {
  snprintf(out,n,"/cam%d%s",(int)(cam-CAM_SITES),tmp?".tmp":".jpg");
}
// ---- Ready-to-show pictures ----
// Each downloaded JPEG is decoded once, in the background, into a 320x240 file
// (/camN.rw3, raw 16-bit pixels, already cropped to fit). Showing the picture is then
// just reading that file onto the screen, which takes a fraction of a second.
const size_t RAW_BYTES=320UL*240*2;
static File rawFile;
static uint16_t rawStripe[16*320];   // the rows of one decoder block row
static uint16_t blackRow[320];       // stays zero: black fill
static int rawY0=0, rawH=0, rawNext=0;
static uint16_t rawFirst[320], rawLast[320];   // edge rows, copied into letterbox bars
static bool rawHaveRow=false;
void rawPath(const CamSite *cam,char *out,size_t n,bool tmp) {
  snprintf(out,n,"/cam%d.%s",(int)(cam-CAM_SITES),tmp?"rt3":"rw3");
}
void rawFlush() {
  for(int r=0;r<rawH;r++) {
    int y=rawY0+r;
    if(y<0 || y>=240 || y<rawNext) continue;
    const uint16_t *row=rawStripe+r*320;
    if(!rawHaveRow) { memcpy(rawFirst,row,640); rawHaveRow=true; }
    // bar above a picture that does not fill the screen: extend the picture's top edge
    while(rawNext<y) { rawFile.write((uint8_t*)rawFirst,640); rawNext++; }
    rawFile.write((uint8_t*)row,640);
    memcpy(rawLast,row,640);
    rawNext=y+1;
  }
  rawH=0;
}
// Decoder output: collect blocks into a stripe, write the stripe to the file when complete.
int rawOut(JDEC *jd,void *bmp,JRECT *r) {
  int w=r->right+1-r->left, h=r->bottom+1-r->top;
  int cx=r->left+camOffX, cy=r->top+camOffY;
  if(cy>=240) return 0;
  if(h>16) h=16;
  if(rawH==0 || cy!=rawY0) {
    rawFlush();
    rawY0=cy; rawH=h;
    memset(rawStripe,0,(size_t)h*640);
  }
  const uint16_t *src=(const uint16_t*)bmp;
  for(int rr=0;rr<h;rr++)
    for(int cc=0;cc<w;cc++) {
      int x=cx+cc;
      if(x>=0 && x<320) rawStripe[rr*320+x]=src[rr*w+cc];
    }
  return 1;
}
// "Cover" conversion: scale the picture so it fills the whole 320x240 screen (cropping the
// overflow evenly), so every place looks the same behind the panels. The decoder hands
// over blocks; they are collected into a stripe, and output rows are sampled from it.
static uint16_t *coverStripe=nullptr;
static uint16_t coverLine[320];
static int coverSW=0, coverTop=-1, coverH=0;
static int32_t coverInv=65536, coverSX0=0, coverSY0=0;   // 16.16 fixed point
bool rawBegin(const CamSite *cam,int sw,int sh) {
  coverTop=-1; coverH=0;
  if(!cam->fill) return true;
  coverSW=sw;
  int32_t a=((int32_t)sw<<16)/320, b=((int32_t)sh<<16)/240;
  coverInv=a<b?a:b;                          // source pixels per output pixel
  coverSX0=(((int32_t)sw<<16)-320*coverInv)/2;
  coverSY0=(((int32_t)sh<<16)-240*coverInv)/2;
  coverStripe=(uint16_t*)malloc((size_t)16*sw*2);
  return coverStripe!=nullptr;
}
void coverEmit(int r0,int h) {
  while(rawNext<240) {
    int sy=(int)((coverSY0+(int32_t)rawNext*coverInv)>>16);
    if(sy>=r0+h) break;                      // that row is in a later stripe
    if(sy<r0) sy=r0;
    const uint16_t *src=coverStripe+(size_t)(sy-r0)*coverSW;
    for(int x=0;x<320;x++) {
      int sx=(int)((coverSX0+(int32_t)x*coverInv)>>16);
      if(sx>=coverSW) sx=coverSW-1;
      coverLine[x]=src[sx];
    }
    rawFile.write((uint8_t*)coverLine,640);
    memcpy(rawLast,coverLine,640); rawHaveRow=true;
    rawNext++;
  }
}
int rawOutCover(JDEC *jd,void *bmp,JRECT *r) {
  int w=r->right+1-r->left, h=r->bottom+1-r->top;
  if(h>16) h=16;
  if(coverTop<0 || r->top!=coverTop) {
    if(coverTop>=0) coverEmit(coverTop,coverH);
    coverTop=r->top; coverH=h;
  }
  const uint16_t *src=(const uint16_t*)bmp;
  for(int rr=0;rr<h;rr++)
    memcpy(coverStripe+(size_t)rr*coverSW+r->left,src+rr*w,(size_t)w*2);
  return 1;
}
void rawEnd() {
  if(coverStripe) {
    if(coverTop>=0) coverEmit(coverTop,coverH);
    free(coverStripe); coverStripe=nullptr;
  }
}
bool convertToRaw(const CamSite *cam,const char *jpg,const char *rawTmp) {
  camFile=SD.open(jpg,FILE_READ);
  if(!camFile) {camDetail="SD read failed"; return false;}
  SD.remove(rawTmp);
  rawFile=SD.open(rawTmp,FILE_WRITE);
  if(!rawFile) {camFile.close(); camDetail="SD write failed"; return false;}
  rawH=0; rawNext=0; rawY0=0; rawHaveRow=false;
  bool ok=decodeJpegTo(cam,camFileIn,cam->fill?rawOutCover:rawOut,false);
  camFile.close();
  if(ok) {
    rawFlush();
    // bar below the picture: extend its bottom edge
    while(rawNext<240) { rawFile.write((uint8_t*)(rawHaveRow?rawLast:blackRow),640); rawNext++; }
  }
  size_t sz=rawFile.position();
  rawFile.close();
  if(!ok || sz!=RAW_BYTES) {
    if(ok) camDetail="convert failed";
    SD.remove(rawTmp);
    return false;
  }
  return true;
}
// Show the saved picture for this camera. Returns false if there is none.
bool drawCached(const CamSite *cam) {
  if(!sdOK) return false;
  char path[24]; rawPath(cam,path,sizeof(path),false);
  if(!SD.exists(path)) {camDetail="no saved picture"; return false;}
  File f=SD.open(path,FILE_READ);
  if(!f) {camDetail="cannot open saved picture"; return false;}
  if(f.size()!=RAW_BYTES) {Serial.printf("saved picture wrong size %u, deleted\n",(unsigned)f.size()); f.close(); SD.remove(path); camDetail="bad saved picture"; return false;}
  static uint16_t rows[320*6];
  static uint16_t line[320];
  bgSite=cam; pictureOnScreen=true;
  if(boxBg) {memset(boxBg,0,320*BOX_H); boxPic=true;}
  for(int y=0;y<240;y+=6) {
    if(f.read((uint8_t*)rows,sizeof(rows))!=sizeof(rows)) {f.close(); camDetail="SD read failed"; return false;}
    if(y<BOX_Y || !boxBg) { blit(0,y,320,6,rows); continue; }
    for(int r=0;r<6;r++) {                 // info box rows: darken and keep a copy
      const uint16_t *src=rows+r*320;
      uint8_t *st=boxBg+(y+r-BOX_Y)*320;
      for(int x=0;x<320;x++) {
        uint8_t v=to332(src[x],x,y+r);
        st[x]=v;
        line[x]=shade(from332(v));
      }
      blit(0,y+r,320,1,line);
    }
  }
  f.close();
  camDetail="ok";
  return true;
}
// Download to a temporary file; it only replaces the saved picture once complete.
bool downloadToSD(const CamSite *cam,const char *tmp) {
  WiFiClient plain;
  WiFiClientSecure secure;
  secure.setInsecure();
  HTTPClient http;
  http.setTimeout(10000);
  http.useHTTP10(true);
  bool https=String(cam->url).startsWith("https");
  if(!(https ? http.begin(secure,cam->url) : http.begin(plain,cam->url))) {camDetail="HTTP init failed"; return false;}
  int code=http.GET();
  if(code!=HTTP_CODE_OK) {camDetail="HTTP "+String(code); http.end(); return false;}
  int expected=http.getSize();
  if(expected==0) {camDetail="empty reply from camera"; http.end(); return false;}
  if(expected>3000000) {camDetail="picture too big"; http.end(); return false;}
  SD.remove(tmp);
  File f=SD.open(tmp,FILE_WRITE);
  if(!f) {camDetail="SD write failed"; http.end(); return false;}
  WiFiClient *stream=http.getStreamPtr();   // null if the camera already closed the connection with no data
  if(!stream) {camDetail="empty reply from camera"; f.close(); SD.remove(tmp); http.end(); return false;}
  static uint8_t chunk[1024];
  size_t n=0;
  bool ok=true;
  unsigned long last=millis();
  while(millis()-last<8000) {
    int avail=stream->available();
    if(avail>0) {
      size_t take=avail<(int)sizeof(chunk)?(size_t)avail:sizeof(chunk);
      take=stream->readBytes(chunk,take);
      if(take && f.write(chunk,take)!=take) {ok=false; break;}
      n+=take; last=millis();
      if(expected>0 && (int)n>=expected) break;
      if(n>3000000) {ok=false; break;}
    } else if(!stream->connected()) break;
    else delay(2);
  }
  f.close(); http.end();
  if(!ok) {camDetail="SD write failed"; SD.remove(tmp); return false;}
  if(expected>0 && (int)n!=expected) {camDetail="incomplete download"; SD.remove(tmp); return false;}
  bool good=false;
  File g=SD.open(tmp,FILE_READ);
  if(g && n>=1000) {
    uint8_t head[2]={0,0}, tail[64];
    g.read(head,2);
    g.seek(n-sizeof(tail));
    size_t t=g.read(tail,sizeof(tail));
    bool eoi=false;   // a complete JPEG contains the end marker FF D9 near its end
    for(size_t i=0;i+1<t;i++) if(tail[i]==0xFF && tail[i+1]==0xD9) eoi=true;
    good=(head[0]==0xFF && head[1]==0xD8 && eoi);
  }
  if(g) g.close();
  if(!good) {camDetail="not a complete JPEG"; SD.remove(tmp); return false;}
  return true;
}
bool fetchCameraSD(const CamSite *cam) {
  char jpg[24],rtmp[24],rfin[24];
  camPath(cam,jpg,sizeof(jpg),true);
  rawPath(cam,rtmp,sizeof(rtmp),true);
  rawPath(cam,rfin,sizeof(rfin),false);
  if(!downloadToSD(cam,jpg)) return false;   // the saved picture stays in place
  bool ok=convertToRaw(cam,jpg,rtmp);        // the old picture is still on screen meanwhile
  SD.remove(jpg);
  if(!ok) return false;
  SD.remove(rfin);
  if(!SD.rename(rtmp,rfin)) {camDetail="SD rename failed"; return false;}
  if(camBuf) {free(camBuf); camBuf=nullptr;}
  bgValid=false;
  return drawCached(cam);
}

bool fetchCamera() {
  const CamSite *cam=currentCam();
  if(!cam) {camDetail="no camera for this city"; return false;}
  if(sdOK) return fetchCameraSD(cam);
  if(!cam->small) return fetchCameraStream(cam);
  // Free the old picture first so two pictures never need RAM at the same time.
  if(camBuf) {free(camBuf); camBuf=nullptr;}
  bgValid=false; bgSite=nullptr;
  WiFiClient plain;
  WiFiClientSecure secure;
  secure.setInsecure();  // same posture as the weather calls: public data only
  HTTPClient http;
  http.setTimeout(10000);
  http.useHTTP10(true);
  bool https=String(cam->url).startsWith("https");
  if(!(https ? http.begin(secure,cam->url) : http.begin(plain,cam->url))) {
    camDetail="HTTP init failed"; return false;
  }
  int code=http.GET();
  if(code!=HTTP_CODE_OK) {camDetail="HTTP "+String(code); http.end(); return false;}
  int expected=http.getSize();
  if(expected>(int)CAM_MAX_BYTES) {http.end(); return fetchCameraStream(cam);}  // too big to hold: stream it
  size_t cap=expected>0?(size_t)expected:CAM_MAX_BYTES;
  uint8_t *buf=(uint8_t*)malloc(cap);
  if(!buf) {camDetail="out of memory"; http.end(); return false;}
  WiFiClient *stream=http.getStreamPtr();
  if(!stream) {free(buf); camDetail="empty reply from camera"; http.end(); return false;}
  size_t n=0;
  unsigned long last=millis();
  while(n<cap && millis()-last<8000) {
    int avail=stream->available();
    if(avail>0) {
      size_t take=cap-n;
      if((size_t)avail<take) take=avail;
      n+=stream->readBytes(buf+n,take);
      last=millis();
      if(expected>0 && (int)n>=expected) break;
    } else if(!stream->connected()) break;
    else delay(5);
  }
  http.end();
  if(n<1000 || buf[0]!=0xFF || buf[1]!=0xD8) {free(buf); camDetail="not a JPEG"; return false;}
  bool eoi=false;  // a complete JPEG ends with the marker FF D9
  for(size_t i=(n>16?n-16:0); i+1<n; i++) if(buf[i]==0xFF && buf[i+1]==0xD9) eoi=true;
  if(!eoi) {free(buf); camDetail="incomplete download"; return false;}
  uint16_t w=0,h=0;
  if(TJpgDec.getJpgSize(&w,&h,buf,n)!=JDR_OK) {free(buf); camDetail="bad or progressive JPEG"; return false;}
  uint8_t scale=1;
  if(cam->fill) {
    // Largest shrink that still covers the whole 320x240 screen; the overflow is cropped.
    for(uint8_t sc=2; sc<=8; sc*=2)
      if(w/sc>=320 && h/sc>=240) scale=sc;
  } else {
    while(scale<8 && (w/scale>320 || h/scale>240)) scale*=2;
  }
  int iw=w/scale, ih=h/scale;
  if(!cam->fill && (iw>320||ih>240)) {free(buf); camDetail="image too big"; return false;}
  camOffX=(320-iw)/2; camOffY=(240-ih)/2;
  camScale=scale; camBuf=buf; camLen=n;
  bgSite=cam; bgValid=true; camDetail="ok";
  Serial.printf("Camera %s %ux%u, scale 1/%u, %u bytes\n",cam->name,w,h,scale,(unsigned)n);
  return true;
}

// XPT2046 touch chip, read by bit-banging its pins (the board's two SPI buses are taken
// by the screen and the SD card). Same command sequence and averaging as the common
// XPT2046_Touchscreen library, so the raw numbers and calibration are the same.
uint16_t touchXfer(uint16_t v,int bits) {
  uint16_t r=0;
  for(int b=bits-1;b>=0;b--) {
    digitalWrite(TOUCH_MOSI,(v>>b)&1);
    digitalWrite(TOUCH_SCK,HIGH); delayMicroseconds(1);
    r=(r<<1)|(digitalRead(TOUCH_MISO)?1:0);
    digitalWrite(TOUCH_SCK,LOW); delayMicroseconds(1);
  }
  return r;
}
int16_t bestTwoAvg(int16_t x,int16_t y,int16_t z) {
  int16_t da=abs(x-y), db=abs(x-z), dc=abs(z-y);
  if(da<=db && da<=dc) return (x+y)>>1;
  if(db<=da && db<=dc) return (x+z)>>1;
  return (y+z)>>1;
}
bool touchPoll(int16_t &x,int16_t &y,int &zOut) {
  digitalWrite(TOUCH_CS,LOW);
  touchXfer(0xB1,8);
  int16_t z1=touchXfer(0xC1,16)>>3;
  int z=z1+4095;
  int16_t z2=touchXfer(0x91,16)>>3;
  z-=z2;
  int16_t d[6]={0,0,0,0,0,0};
  if(z>=300) {
    touchXfer(0x91,16);                 // first reading is noisy: discard
    d[0]=touchXfer(0xD1,16)>>3;
    d[1]=touchXfer(0x91,16)>>3;
    d[2]=touchXfer(0xD1,16)>>3;
    d[3]=touchXfer(0x91,16)>>3;
  }
  d[4]=touchXfer(0xD0,16)>>3;
  d[5]=touchXfer(0,16)>>3;
  digitalWrite(TOUCH_CS,HIGH);
  zOut=z;
  if(z<300) return false;
  x=bestTwoAvg(d[0],d[2],d[4]);
  y=bestTwoAvg(d[1],d[3],d[5]);
  return true;
}
// Resistive touch with a short hold-off, so one press never counts as several taps.
bool readTouch(int &x,int &y) {
  static unsigned long lastSeen=0;
  static int lastX=0,lastY=0;
  int16_t rx=0,ry=0; int z=0;
  if(touchPoll(rx,ry,z)) {
#ifdef TOUCH_DEBUG
    Serial.printf("touch raw x=%d y=%d z=%d\n",rx,ry,z);
#endif
    lastX=constrain(map(rx,TOUCH_X_MIN,TOUCH_X_MAX,0,319),0,319);
    lastY=constrain(map(ry,TOUCH_Y_MIN,TOUCH_Y_MAX,0,239),0,239);
    lastSeen=millis();
  }
  if(lastSeen!=0 && millis()-lastSeen<80) {x=lastX; y=lastY; return true;}
  return false;
}
void beginKeyboard(EditPurpose purpose,const String &title,const String &initial="") {
  editPurpose=purpose; editTitle=title; editBuffer=initial; keyboardMode=0; shiftKeys=true; showWifiPassword=false; keyboard();
}
void handleKeyboard(int x,int y) {
  if(editPurpose==WIFI_PASS && y>=40 && y<75 && x>=248) {
    showWifiPassword=!showWifiPassword;
    keyboard();
    return;
  }
  if(y>=80 && y<188) {
    int row=(y-80)/36;
    if(row<0||row>2) return;
    String keys=keyRows[keyboardMode][row];
    int w=300/keys.length();
    int idx=(x-10)/w;
    if(x<10 || idx<0 || idx>=(int)keys.length()) return;
    String k=keys.substring(idx,idx+1);
    if(!shiftKeys && keyboardMode==0) k.toLowerCase();
    if(editBuffer.length()<60) editBuffer+=k;
    keyboard(); return;
  }
  if(y<190||y>226) return;
  if(x<57) {keyboardMode=1-keyboardMode; keyboard(); return;}
  if(x<104) {shiftKeys=!shiftKeys; keyboard(); return;}
  if(x<179) {if(editBuffer.length()<60) editBuffer+=' '; keyboard(); return;}
  if(x<226) {if(editBuffer.length()) editBuffer.remove(editBuffer.length()-1); keyboard(); return;}
  if(x<272) {
    if(editPurpose==WIFI_PASS) {
      connectSelectedWifi();
    } else {
      if(editBuffer.length()>=2) searchCity(editBuffer);
      else citySearch();
    }
    return;
  }
  if(editPurpose==WIFI_PASS) wifiList(); else citySearch();
}
// Which saved place is showing now (-1 if it is a searched city).
int currentPresetIndex() {
  for(int i=0;i<PRESET_COUNT;i++)
    if(location.name==PRESETS[i].name) return i;
  return -1;
}
void usePreset(int i) {
  location.name=PRESETS[i].name;
  location.country=PRESETS[i].country;
  location.lat=PRESETS[i].lat;
  location.lon=PRESETS[i].lon;
  location.elev=PRESETS[i].elev;
  lastCycle=millis();
  weatherValid=false; timeConfigured=false;
  saveSettings(); lastCamAttempt=0; home(); refreshRequested=true;
}
void handleTap(int x,int y) {
  if(page==HOME) {
    if(x>=268 && y<=38) settings();
    else if(y>=212 && x>=244) {lastWeatherAttempt=millis(); updateWeather();}
  } else if(page==SETTINGS) {
    if(y>=40&&y<72) scanWifi();
    else if(y>=74&&y<106) citySearch();
    else if(y>=108&&y<140) placesMenu();
    else if(y>=142&&y<174) {cycleChoice=(cycleChoice+1)%CYCLE_CHOICE_COUNT; lastCycle=millis(); saveSettings(); settings();}
    else if(y>=176&&y<208) {displayFahrenheit=!displayFahrenheit;saveSettings();settings(); refreshRequested=true;}
    else if(y>=210) home();
  } else if(page==PLACES) {
    if(y>=202) settings();
    else if(y>=42) {
      int i=(y-42)/40;
      if(i<PRESET_COUNT && i<4) usePreset(i);
    }
  } else if(page==WIFI_LIST) {
    if(y>=42&&y<190) {
      int i=(y-42)/37;
      int ix=networkPage*4+i;
      if(i<4 && ix<networkCount) {
        pendingSSID=networks[ix].ssid;
        beginKeyboard(WIFI_PASS,"Wi-Fi password");
      }
    } else if(y>=193&&y<=225) {
      if(x<100) {if(networkPage>0) networkPage--;wifiList();}
      else if(x<218) scanWifi();
      else {if((networkPage+1)*4<networkCount) networkPage++; wifiList();}
    }
  } else if(page==CITY_SEARCH) {
    if(y>=80&&y<124) beginKeyboard(CITY_QUERY,"Search city");
    else if(y>=143&&y<183) settings();
  } else if(page==CITY_RESULTS) {
    if(y>=42&&y<202) {
      int i=(y-42)/40;
      if(i<resultCount) {
        location.name=searchResults[i].name;
        location.country=searchResults[i].country;
        location.lat=searchResults[i].lat;
        location.lon=searchResults[i].lon;
        location.elev=NAN;
        weatherValid=false; timeConfigured=false;
        saveSettings(); lastCamAttempt=0; home(); refreshRequested=true;
      }
    } else if(y>=202) citySearch();
  } else if(page==KEYBOARD) handleKeyboard(x,y);
  else if(page==WIFI_STATUS) {
    if(wifiConnectionOK) {
      if(y>=179) {home();refreshRequested=true;}
    } else {
      if(y>=145 && y<183) {
        if(x<159) beginKeyboard(WIFI_PASS,"Wi-Fi password",editBuffer);
        else connectSelectedWifi();
      } else if(y>=192) scanWifi();
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LCD_BL,OUTPUT); digitalWrite(LCD_BL,HIGH);
  lcdSPI.begin(LCD_SCK,LCD_MISO,LCD_MOSI,LCD_CS);
#ifdef LCD_ST7789
  lcd.init(240,320); lcd.setSPISpeed(20000000); lcd.setRotation(1);
#else
  lcd.begin(20000000); lcd.setRotation(1);
#endif
  lcd.invertDisplay(LCD_INVERT);
  initBackground();
  pinMode(TOUCH_CS,OUTPUT); digitalWrite(TOUCH_CS,HIGH);
  pinMode(TOUCH_SCK,OUTPUT); digitalWrite(TOUCH_SCK,LOW);
  pinMode(TOUCH_MOSI,OUTPUT);
  pinMode(TOUCH_MISO,INPUT);
  sdSPI.begin(SD_SCK,SD_MISO,SD_MOSI,SD_CS);
  sdOK=SD.begin(SD_CS,sdSPI,20000000) && SD.cardType()!=CARD_NONE;
  Serial.println(sdOK?"SD card: ready":"SD card: not found (pictures will be streamed)");
  loadSettings();
  home();
  WiFi.mode(WIFI_STA);
  if(wifiName.length()) connectWifi();
  else {statusText="Tap * for Wi-Fi setup";home();}
  if(WiFi.status()==WL_CONNECTED) {updateWeather();lastWeatherAttempt=millis();refreshRequested=false;}
}
void loop() {
  int x,y;
  bool pressed=readTouch(x,y);
  if(pressed && !touching) handleTap(x,y);
  touching=pressed;
  unsigned long now=millis();
  if(page==HOME && now-lastClockPaint>=1000) {
    lastClockPaint=now;
    // Adjust theme at city sunrise/sunset time boundaries.
    bool wasDark=darkCity;
    setCityTheme();
    if(wasDark!=darkCity) home();
    else drawClockOnly();
    static bool ntpLogged=false;
    if(!ntpLogged && time(nullptr)>1700000000) {
      ntpLogged=true;
      Serial.println("NTP clock synchronized");
    }
  }
  if(WiFi.status()!=WL_CONNECTED && wifiName.length() && now-lastWiFiTry>30000) {
    lastWiFiTry=now;
    // Do not interrupt user while typing Wi-Fi credentials or searching.
    if(page==HOME) {connectWifi();home();}
  }
  // Auto-cycle: only on the home screen and while online, so typing is never interrupted.
  if(page!=HOME) lastCycle=now;
  else if(autoCycle() && WiFi.status()==WL_CONNECTED && now-lastCycle>=cycleMs()) {
    lastCycle=now;
    usePreset((currentPresetIndex()+1)%PRESET_COUNT);  // -1 (searched city) -> first place
  }
  if(WiFi.status()==WL_CONNECTED && (refreshRequested || now-lastWeatherAttempt>900000UL)) {
    refreshRequested=false;lastWeatherAttempt=millis();updateWeather();
  }
  if(page==HOME && camEnabled() && WiFi.status()==WL_CONNECTED &&
     (lastCamAttempt==0 || now-lastCamAttempt>=CAM_INTERVAL_MS)) {
    lastCamAttempt=millis(); if(!lastCamAttempt) lastCamAttempt=1;
    Serial.printf("[%lu] camera fetch start\n",millis()/1000);
    bool camOK=fetchCamera();
    Serial.printf("[%lu] camera fetch %s (%s)\n",millis()/1000,camOK?"ok":"FAILED",camDetail.c_str());
    if(camOK) home();
    else {statusText="Cam: "+camDetail; footer(statusText);}
  }
  delay(35);
}
