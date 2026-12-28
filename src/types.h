#pragma once
// Types used in function signatures. They live in a header because the Arduino/PlatformIO
// build inserts function prototypes near the top of the sketch, before sketch-level types.
struct CamSite { const char *name; float lat, lon, radius; const char *url; const char *alt; };
struct Preset { const char *name; const char *country; float lat, lon, elev; };
enum Page { HOME, SETTINGS, WIFI_LIST, CITY_SEARCH, CITY_RESULTS, KEYBOARD, WIFI_STATUS, PLACES, FAV_PAGE, SKI_PAGE, BROWSE, CLOCK_PAGE, DISPLAY_PAGE, OTHER_PAGE };
enum EditPurpose { WIFI_PASS, CITY_QUERY, CAM_URL, ZIP_CODE };
struct PlaceCam { String id; int cam = -1; bool missing = false; };   // cam: index into camSites, -1 = no camera
struct BgSlot { uint16_t *pix; int site; unsigned long used; };
// Weather shown on the clock face (can come from a different place than the home screen).
struct WxData {
  bool valid = false;
  bool fahrenheit = true;
  float temp = 0;
  int code = -1;
  int utcOffset = 0;      // seconds, for that place
  int sunriseMin = -1;    // local minutes after midnight, -1 = unknown
  int sunsetMin = -1;
  String place;
};
