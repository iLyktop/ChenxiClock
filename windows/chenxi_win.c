#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <locationapi.h>
#include <winhttp.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "cities_data.h"

/* Menu IDs */
#define IDM_FULLSCREEN    1001
#define IDM_POWERSAVE     1002
#define IDM_TOPMOST       1003
#define IDM_FMT24         1004
#define IDM_SECONDS       1005
#define IDM_SHOW_WEATHER  1006
#define IDM_REFRESH_WX    1007
#define IDM_THEME_PAPER   1010
#define IDM_THEME_CELADON 1011
#define IDM_THEME_DUSK    1012
#define IDM_THEME_OLED    1013
#define IDM_AUTO_DUSK     1014
#define IDM_AUTO_OLED     1015
#define IDM_POMO_25       1020
#define IDM_POMO_45       1021
#define IDM_POMO_15       1022
#define IDM_POMO_5B       1023
#define IDM_POMO_PAUSE    1024
#define IDM_POMO_STOP     1025
#define IDM_CITY_GPS      1099
#define IDM_CITY_AUTO     1100
#define IDM_CITY_PICKER   1101
#define IDM_OPEN_SITE     1030
#define IDM_OPEN_IPSB     1032
#define IDM_EXIT          1031

#define TIMER_CLOCK       1
#define TIMER_WEATHER     2
#define TIMER_GPS_PROMPT  3
#define WM_APP_WX_UPDATE  (WM_APP + 1)
#define WM_APP_GEO_DONE   (WM_APP + 2)

#define REG_SUBKEY L"Software\\iLykTop\\ChenxiClock"

typedef struct {
    COLORREF bg;
    COLORREF primary;
    COLORREF secondary;
    COLORREF muted;
    COLORREF accent;
    COLORREF track;
} ThemeColors;


/* App state */
static HWND g_hwnd = NULL;
static BOOL g_fullscreen = FALSE;
static BOOL g_powerSave = FALSE;
static BOOL g_topMost = FALSE;
static BOOL g_use24h = TRUE;
static BOOL g_showSeconds = TRUE;
static BOOL g_showWeather = TRUE;
static int  g_themeIdx = 2;       /* 0=paper, 1=celadon, 2=dusk, 3=oled */
static int  g_autoNight = 0;      /* 0=manual, 1=auto(paper/dusk), 2=auto(paper/oled) */
static BOOL g_autoIp = TRUE;      /* legacy compat */
static int  g_locMode = 0;        /* 0=Auto IP, 1=Manual, 2=Precise System Location */
static BOOL g_gpsPrompted = FALSE;
static wchar_t g_gpsName[64] = L"";
static double g_gpsLat = 0.0;
static double g_gpsLon = 0.0;
static wchar_t g_manualName[64] = L"北京市";
static double g_manualLat = 39.9042;
static double g_manualLon = 116.4074;

static WINDOWPLACEMENT g_prevPlacement = { .length = sizeof(WINDOWPLACEMENT) };
static DWORD g_prevStyle = 0;

/* Pomodoro state */
static BOOL g_pomoActive = FALSE;
static BOOL g_pomoRunning = FALSE;
static BOOL g_pomoIsBreak = FALSE;
static ULONGLONG g_pomoEndTick = 0;
static ULONGLONG g_pomoRemMs = 0;

/* Weather & IP geo state (protected by critical section) */
static CRITICAL_SECTION g_wxLock;
static wchar_t g_weatherText[160] = L"";
static wchar_t g_locStatusText[64] = L"";
static LONG g_wxReqSeq = 0;

/* Anti-burn-in pixel drift for pure-black OLED mode */
static int g_lastDriftMin = -1;
static int g_driftX = 0;
static int g_driftY = 0;

/* Cached clickable rects */
static RECT g_creditRect = {0, 0, 0, 0};
static RECT g_weatherRect = {0, 0, 0, 0};

/* =====================================================================
   Registry Persistence (Clean, zero stray files)
   ===================================================================== */
static BOOL RegReadWStr(HKEY hKey, const wchar_t* valName, wchar_t* outBuf, size_t cap) {
    if (!outBuf || cap == 0) return FALSE;
    DWORD type = 0;
    DWORD sz = (DWORD)((cap - 1) * sizeof(wchar_t));
    if (RegQueryValueExW(hKey, valName, NULL, &type, (LPBYTE)outBuf, &sz) == ERROR_SUCCESS && type == REG_SZ) {
        size_t chars = sz / sizeof(wchar_t);
        if (chars >= cap) chars = cap - 1;
        outBuf[chars] = L'\0';
        outBuf[cap - 1] = L'\0';
        return TRUE;
    }
    return FALSE;
}

static BOOL IsCorruptedWeatherCache(const wchar_t* s) {
    for (const wchar_t* p = s; *p; p++) {
        wchar_t c = *p;
        if (c < 0x20 || (c >= 0x7F && c <= 0x9F) || c == 0x00A8) {
            return TRUE;
        }
    }
    return FALSE;
}

static void LoadPrefs(void) {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_SUBKEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD val, sz = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"themeIdx", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS && val <= 3) g_themeIdx = (int)val;
        sz = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"autoNight", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS && val <= 2) g_autoNight = (int)val;
        sz = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"use24h", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS) g_use24h = (BOOL)val;
        sz = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"showSeconds", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS) g_showSeconds = (BOOL)val;
        sz = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"showWeather", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS) g_showWeather = (BOOL)val;
        sz = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"autoIp", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS) {
            g_autoIp = (val != 0);
            g_locMode = g_autoIp ? 0 : 1;
        }
        sz = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"locMode", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS) {
            if (val <= 2) g_locMode = (int)val;
        }
        sz = sizeof(DWORD);
        if (RegQueryValueExW(hKey, L"gpsPrompted", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS) {
            g_gpsPrompted = (val != 0);
        }
        wchar_t gpsNameBuf[64] = L"";
        if (RegReadWStr(hKey, L"gpsName", gpsNameBuf, 64)) {
            wcsncpy(g_gpsName, gpsNameBuf, 63);
            g_gpsName[63] = L'\0';
        }
        wchar_t numBuf[48];
        if (RegReadWStr(hKey, L"gpsLat", numBuf, 48)) {
            g_gpsLat = wcstod(numBuf, NULL);
        }
        if (RegReadWStr(hKey, L"gpsLon", numBuf, 48)) {
            g_gpsLon = wcstod(numBuf, NULL);
        }
        RegReadWStr(hKey, L"manualName", g_manualName, 64);
        if (RegReadWStr(hKey, L"manualLat", numBuf, 48)) {
            g_manualLat = wcstod(numBuf, NULL);
        }
        if (RegReadWStr(hKey, L"manualLon", numBuf, 48)) {
            g_manualLon = wcstod(numBuf, NULL);
        }
        if (RegReadWStr(hKey, L"cachedWeather", g_weatherText, 160)) {
            if (IsCorruptedWeatherCache(g_weatherText)) {
                g_weatherText[0] = L'\0';
            }
        }
        RegCloseKey(hKey);
    }
}

static void SavePrefs(void) {
    wchar_t gpsNameSnap[64] = L"";
    double gpsLatSnap = 0.0, gpsLonSnap = 0.0;
    wchar_t weatherSnap[160] = L"";

    EnterCriticalSection(&g_wxLock);
    wcsncpy(gpsNameSnap, g_gpsName, 63); gpsNameSnap[63] = L'\0';
    gpsLatSnap = g_gpsLat;
    gpsLonSnap = g_gpsLon;
    wcsncpy(weatherSnap, g_weatherText, 159); weatherSnap[159] = L'\0';
    LeaveCriticalSection(&g_wxLock);

    HKEY hKey;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_SUBKEY, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS) {
        DWORD val;
        val = (DWORD)g_themeIdx;    RegSetValueExW(hKey, L"themeIdx", 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        val = (DWORD)g_autoNight;   RegSetValueExW(hKey, L"autoNight", 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        val = (DWORD)g_use24h;      RegSetValueExW(hKey, L"use24h", 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        val = (DWORD)g_showSeconds; RegSetValueExW(hKey, L"showSeconds", 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        val = (DWORD)g_showWeather; RegSetValueExW(hKey, L"showWeather", 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        val = (DWORD)(g_locMode == 0 ? 1 : 0); RegSetValueExW(hKey, L"autoIp", 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        val = (DWORD)g_locMode; RegSetValueExW(hKey, L"locMode", 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        val = (DWORD)(g_gpsPrompted ? 1 : 0); RegSetValueExW(hKey, L"gpsPrompted", 0, REG_DWORD, (const BYTE*)&val, sizeof(val));
        if (gpsNameSnap[0]) {
            RegSetValueExW(hKey, L"gpsName", 0, REG_SZ, (const BYTE*)gpsNameSnap, (DWORD)((wcslen(gpsNameSnap) + 1) * sizeof(wchar_t)));
        }
        if (gpsLatSnap != 0.0 || gpsLonSnap != 0.0) {
            wchar_t gLatS[48], gLonS[48];
            swprintf(gLatS, 48, L"%.5f", gpsLatSnap);
            swprintf(gLonS, 48, L"%.5f", gpsLonSnap);
            RegSetValueExW(hKey, L"gpsLat", 0, REG_SZ, (const BYTE*)gLatS, (DWORD)((wcslen(gLatS) + 1) * sizeof(wchar_t)));
            RegSetValueExW(hKey, L"gpsLon", 0, REG_SZ, (const BYTE*)gLonS, (DWORD)((wcslen(gLonS) + 1) * sizeof(wchar_t)));
        }
        RegSetValueExW(hKey, L"manualName", 0, REG_SZ, (const BYTE*)g_manualName, (DWORD)((wcslen(g_manualName) + 1) * sizeof(wchar_t)));
        wchar_t latS[48], lonS[48];
        swprintf(latS, 48, L"%.5f", g_manualLat);
        swprintf(lonS, 48, L"%.5f", g_manualLon);
        RegSetValueExW(hKey, L"manualLat", 0, REG_SZ, (const BYTE*)latS, (DWORD)((wcslen(latS) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hKey, L"manualLon", 0, REG_SZ, (const BYTE*)lonS, (DWORD)((wcslen(lonS) + 1) * sizeof(wchar_t)));
        if (weatherSnap[0]) {
            RegSetValueExW(hKey, L"cachedWeather", 0, REG_SZ, (const BYTE*)weatherSnap,
                           (DWORD)((wcslen(weatherSnap) + 1) * sizeof(wchar_t)));
        }
        RegCloseKey(hKey);
    }
}

/* =====================================================================
   Minimal WinHTTP GET + Lightweight JSON Value Extractors
   ===================================================================== */
static BOOL WinHttpGetUtf8(const wchar_t* host, const wchar_t* path, char* outBuf, size_t outCap) {
    BOOL ok = FALSE;
    outBuf[0] = '\0';
    HINTERNET hSession = WinHttpOpen(L"ChenxiClockWin/2.4.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        hSession = WinHttpOpen(L"ChenxiClockWin/2.4.2", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSession) return FALSE;
    WinHttpSetTimeouts(hSession, 5000, 5000, 5000, 6000);

    HINTERNET hConn = WinHttpConnect(hSession, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConn) {
        HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", path, NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (hReq) {
            if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hReq, NULL)) {
                DWORD status = 0, ssz = sizeof(status);
                WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &ssz, WINHTTP_NO_HEADER_INDEX);
                if (status == 200) {
                    size_t total = 0;
                    DWORD avail = 0;
                    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0 && total + 1 < outCap) {
                        DWORD toRead = avail;
                        if (toRead > (DWORD)(outCap - 1 - total)) toRead = (DWORD)(outCap - 1 - total);
                        DWORD read = 0;
                        if (!WinHttpReadData(hReq, outBuf + total, toRead, &read) || read == 0) break;
                        total += read;
                    }
                    outBuf[total] = '\0';
                    ok = (total > 2);
                }
            }
            WinHttpCloseHandle(hReq);
        }
        WinHttpCloseHandle(hConn);
    }
    WinHttpCloseHandle(hSession);
    return ok;
}

static const char* JsonFindKey(const char* src, const char* key) {
    char pat[64];
    int patLen = snprintf(pat, sizeof(pat), "\"%s\"", key);
    if (patLen <= 0 || (size_t)patLen >= sizeof(pat)) return NULL;
    const char* p = src;
    while ((p = strstr(p, pat)) != NULL) {
        const char* after = p + patLen;
        while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
        if (*after == ':') {
            after++;
            while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
            return after;
        }
        p += 1;
    }
    return NULL;
}

static BOOL JsonGetNumberAfter(const char* src, const char* key, double* outVal) {
    const char* p = JsonFindKey(src, key);
    if (!p) return FALSE;
    while (*p == '"' || *p == '[' || *p == ' ' || *p == '\t') p++;
    char* end = NULL;
    double v = strtod(p, &end);
    if (end == p) return FALSE;
    *outVal = v;
    return TRUE;
}

static int HexDigitVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static BOOL ParseHex4(const char* p, unsigned int* outVal) {
    unsigned int v = 0;
    for (int i = 0; i < 4; i++) {
        int d = HexDigitVal(p[i]);
        if (d < 0) return FALSE;
        v = (v << 4) | (unsigned int)d;
    }
    *outVal = v;
    return TRUE;
}

static size_t EncodeUtf8Codepoint(unsigned int cp, char* out, size_t rem) {
    if (cp <= 0x7F) {
        if (rem < 1) return 0;
        out[0] = (char)cp;
        return 1;
    } else if (cp <= 0x7FF) {
        if (rem < 2) return 0;
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    } else if (cp <= 0xFFFF) {
        if (rem < 3) return 0;
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    } else if (cp <= 0x10FFFF) {
        if (rem < 4) return 0;
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        return 4;
    }
    return 0;
}

static BOOL JsonGetString(const char* src, const char* key, char* outBuf, size_t cap) {
    if (!outBuf || cap == 0) return FALSE;
    outBuf[0] = '\0';
    const char* p = JsonFindKey(src, key);
    if (!p || *p != '"') return FALSE;
    p++;
    size_t n = 0;
    while (*p && *p != '"' && n + 1 < cap) {
        if (*p == '\\' && p[1]) {
            p++;
            char esc = *p++;
            if (esc == 'u') {
                unsigned int cp = 0;
                if (ParseHex4(p, &cp)) {
                    p += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                        unsigned int low = 0;
                        if (ParseHex4(p + 2, &low) && low >= 0xDC00 && low <= 0xDFFF) {
                            p += 6;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                    }
                    size_t wrote = EncodeUtf8Codepoint(cp, outBuf + n, cap - 1 - n);
                    if (wrote == 0) break;
                    n += wrote;
                }
            } else if (esc == 'n') {
                outBuf[n++] = '\n';
            } else if (esc == 'r') {
                outBuf[n++] = '\r';
            } else if (esc == 't') {
                outBuf[n++] = '\t';
            } else if (esc == 'b') {
                outBuf[n++] = '\b';
            } else if (esc == 'f') {
                outBuf[n++] = '\f';
            } else {
                outBuf[n++] = esc;
            }
        } else {
            outBuf[n++] = *p++;
        }
    }
    outBuf[n] = '\0';
    return (n > 0);
}

static const wchar_t* WmoToChinese(int code) {
    if (code == 0) return L"晴朗";
    if (code == 1) return L"晴间少云";
    if (code == 2) return L"多云";
    if (code == 3) return L"阴";
    if (code == 45 || code == 48) return L"雾";
    if (code >= 51 && code <= 57) return L"毛毛雨";
    if (code >= 61 && code <= 67) return L"雨";
    if (code >= 71 && code <= 77) return L"雪";
    if (code >= 80 && code <= 82) return L"阵雨";
    if (code >= 85 && code <= 86) return L"阵雪";
    if (code >= 95) return L"雷阵雨";
    return L"多云";
}

typedef struct {
    LONG seq;
    int locMode;
    wchar_t name[64];
    double lat;
    double lon;
} WeatherJob;

static BOOL WinLocationGetCoords(double* outLat, double* outLon) {
    BOOL ok = FALSE;
    HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ILocation* pLoc = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_Location, NULL, CLSCTX_INPROC_SERVER, &IID_ILocation, (void**)&pLoc)) && pLoc) {
        IID reportTypes[1] = { IID_ILatLongReport };
        ILocation_RequestPermissions(pLoc, NULL, reportTypes, 1, FALSE);
        LOCATION_REPORT_STATUS status = REPORT_INITIALIZING;
        for (int tries = 0; tries < 12; tries++) {
            if (FAILED(ILocation_GetReportStatus(pLoc, &IID_ILatLongReport, &status))) break;
            if (status != REPORT_INITIALIZING) break;
            Sleep(250);
        }
        ILocationReport* pRep = NULL;
        if (SUCCEEDED(ILocation_GetReport(pLoc, &IID_ILatLongReport, &pRep)) && pRep) {
            ILatLongReport* pLL = NULL;
            if (SUCCEEDED(pRep->lpVtbl->QueryInterface(pRep, &IID_ILatLongReport, (void**)&pLL)) && pLL) {
                DOUBLE la = 0, lo = 0;
                if (SUCCEEDED(ILatLongReport_GetLatitude(pLL, &la)) && SUCCEEDED(ILatLongReport_GetLongitude(pLL, &lo)) &&
                    !isnan(la) && !isnan(lo) && (la != 0.0 || lo != 0.0)) {
                    *outLat = la;
                    *outLon = lo;
                    ok = TRUE;
                }
                pLL->lpVtbl->Release(pLL);
            }
            pRep->lpVtbl->Release(pRep);
        }
        pLoc->lpVtbl->Release(pLoc);
    }
    if (SUCCEEDED(hrInit)) CoUninitialize();
    return ok;
}

static void ReverseGeocodeWin(double lat, double lon, wchar_t* outName, size_t cap) {
    outName[0] = L'\0';
    wchar_t path[256];
    swprintf(path, 256, L"/data/reverse-geocode-client?latitude=%.4f&longitude=%.4f&localityLanguage=zh", lat, lon);
    char buf[8192];
    if (WinHttpGetUtf8(L"api.bigdatacloud.net", path, buf, sizeof(buf))) {
        char locA[96] = "", cityA[96] = "";
        JsonGetString(buf, "locality", locA, sizeof(locA));
        JsonGetString(buf, "city", cityA, sizeof(cityA));
        const char* pick = locA[0] ? locA : cityA;
        if (pick[0]) MultiByteToWideChar(CP_UTF8, 0, pick, -1, outName, (int)cap);
    }
}

static DWORD WINAPI WeatherWorkerThread(LPVOID param) {
    WeatherJob* job = (WeatherJob*)param;
    LONG mySeq = job->seq;
    int effMode = job->locMode;
    wchar_t manualN[64];
    wcsncpy(manualN, job->name, 63);
    manualN[63] = L'\0';
    double manualLa = job->lat;
    double manualLo = job->lon;
    free(job);

    char buf[16384];
    wchar_t cityW[64] = L"";
    double lat = 39.9042, lon = 116.4074;
    BOOL gotCoords = FALSE;

    if (effMode == 2) {
        double gla = 0, glo = 0;
        if (WinLocationGetCoords(&gla, &glo)) {
            lat = gla;
            lon = glo;
            ReverseGeocodeWin(gla, glo, cityW, 64);
            if (!cityW[0]) wcscpy(cityW, L"精准定位");
            EnterCriticalSection(&g_wxLock);
            g_gpsLat = gla;
            g_gpsLon = glo;
            wcsncpy(g_gpsName, cityW, 63);
            g_gpsName[63] = L'\0';
            LeaveCriticalSection(&g_wxLock);
            gotCoords = TRUE;
        } else {
            double cachedLat = 0.0, cachedLon = 0.0;
            wchar_t cachedName[64] = L"";
            EnterCriticalSection(&g_wxLock);
            cachedLat = g_gpsLat;
            cachedLon = g_gpsLon;
            wcsncpy(cachedName, g_gpsName, 63);
            cachedName[63] = L'\0';
            LeaveCriticalSection(&g_wxLock);
            if (cachedLat != 0.0 || cachedLon != 0.0) {
                lat = cachedLat;
                lon = cachedLon;
                wcscpy(cityW, cachedName[0] ? cachedName : L"精准定位");
                gotCoords = TRUE;
            } else {
                effMode = 0; /* Fallback gracefully to Auto IP */
            }
        }
    }

    if (effMode == 0) {
        /* 1. api.ip.sb/geoip -> 2. ipwho.is -> 3. get.geojs.io */
        const wchar_t* hosts[3] = { L"api.ip.sb", L"ipwho.is", L"get.geojs.io" };
        const wchar_t* paths[3] = { L"/geoip", L"/", L"/v1/ip/geo.json" };
        for (int i = 0; i < 3 && !gotCoords; i++) {
            if (WinHttpGetUtf8(hosts[i], paths[i], buf, sizeof(buf))) {
                double la = 0, lo = 0;
                if (JsonGetNumberAfter(buf, "latitude", &la) && JsonGetNumberAfter(buf, "longitude", &lo)) {
                    lat = la;
                    lon = lo;
                    char cname[96] = "";
                    if (!JsonGetString(buf, "city", cname, sizeof(cname))) {
                        if (!JsonGetString(buf, "region", cname, sizeof(cname))) {
                            JsonGetString(buf, "country", cname, sizeof(cname));
                        }
                    }
                    if (cname[0]) {
                        MultiByteToWideChar(CP_UTF8, 0, cname, -1, cityW, 64);
                    } else {
                        wcscpy(cityW, L"当前位置");
                    }
                    gotCoords = TRUE;
                }
            }
        }
        if (!gotCoords) {
            wcscpy(cityW, g_cityDb[0].city);
            lat = g_cityDb[0].lat;
            lon = g_cityDb[0].lon;
        }
    } else if (effMode == 1) {
        wcsncpy(cityW, manualN, 63);
        cityW[63] = L'\0';
        lat = manualLa;
        lon = manualLo;
        gotCoords = TRUE;
    }

    /* Fetch Open-Meteo forecast */
    wchar_t wxPath[256];
    swprintf(wxPath, 256,
        L"/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code&daily=temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=1",
        lat, lon);

    BOOL wxOk = FALSE;
    wchar_t resultW[160] = L"";
    if (WinHttpGetUtf8(L"api.open-meteo.com", wxPath, buf, sizeof(buf))) {
        const char* curSec = JsonFindKey(buf, "current");
        const char* daySec = JsonFindKey(buf, "daily");
        double temp = 0, wcode = 2, tmin = 0, tmax = 0;
        if (curSec && JsonGetNumberAfter(curSec, "temperature_2m", &temp)) {
            JsonGetNumberAfter(curSec, "weather_code", &wcode);
            const wchar_t* cond = WmoToChinese((int)(wcode + 0.5));
            BOOL hasRange = (daySec && JsonGetNumberAfter(daySec, "temperature_2m_min", &tmin) &&
                             JsonGetNumberAfter(daySec, "temperature_2m_max", &tmax));
            wchar_t prefW[80];
            if (effMode == 2) {
                if (wcscmp(cityW, L"精准定位") == 0) wcscpy(prefW, L"精准定位");
                else swprintf(prefW, 80, L"精准 · %ls", cityW);
            } else if (effMode == 0) {
                swprintf(prefW, 80, L"自动 · %ls", cityW);
            } else {
                wcsncpy(prefW, cityW, 79);
                prefW[79] = L'\0';
            }
            if (hasRange) {
                swprintf(resultW, 160, L"%ls · %ls %d°C  %d°/%d°",
                         prefW, cond, (int)llround(temp), (int)llround(tmin), (int)llround(tmax));
            } else {
                swprintf(resultW, 160, L"%ls · %ls %d°C", prefW, cond, (int)llround(temp));
            }
            wxOk = TRUE;
        }
    }

    HWND hwndTarget = NULL;
    EnterCriticalSection(&g_wxLock);
    if (mySeq == g_wxReqSeq) {
        if (wxOk) {
            wcsncpy(g_weatherText, resultW, 159);
            g_weatherText[159] = L'\0';
        } else if (!g_weatherText[0]) {
            swprintf(g_weatherText, 160, L"%ls · 离线", cityW);
        }
        g_locStatusText[0] = L'\0';
    }
    hwndTarget = g_hwnd;
    LeaveCriticalSection(&g_wxLock);

    if (hwndTarget) PostMessageW(hwndTarget, WM_APP_WX_UPDATE, wxOk ? 1 : 0, 0);
    return 0;
}

static void TriggerWeatherRefreshEx(BOOL showHint) {
    if (!g_showWeather) return;
    LONG seq = InterlockedIncrement(&g_wxReqSeq);
    if (showHint) {
        EnterCriticalSection(&g_wxLock);
        wcscpy(g_locStatusText, g_locMode == 2 ? L"正在获取精准位置…" : (g_locMode == 0 ? L"正在更新位置…" : L"正在更新天气…"));
        LeaveCriticalSection(&g_wxLock);
        if (g_hwnd) InvalidateRect(g_hwnd, NULL, FALSE);
    }

    WeatherJob* job = (WeatherJob*)malloc(sizeof(WeatherJob));
    if (!job) return;
    job->seq = seq;
    job->locMode = g_locMode;
    wcsncpy(job->name, g_manualName, 63);
    job->name[63] = L'\0';
    job->lat = g_manualLat;
    job->lon = g_manualLon;
    HANDLE h = CreateThread(NULL, 0, WeatherWorkerThread, job, 0, NULL);
    if (h) CloseHandle(h);
    else free(job);
}

static void TriggerWeatherRefresh(void) {
    TriggerWeatherRefreshEx(TRUE);
}

/* =====================================================================
   Themes, Fullscreen, Pomodoro & Menu
   ===================================================================== */
static int ResolveTheme(int hour24) {
    if (g_powerSave) return 3;
    if (g_autoNight == 1) return (hour24 >= 6 && hour24 < 19) ? 0 : 2;
    if (g_autoNight == 2) return (hour24 >= 6 && hour24 < 19) ? 0 : 3;
    return g_themeIdx;
}

static ThemeColors GetThemeColors(int t) {
    ThemeColors c;
    if (t == 0) {
        c.bg = RGB(244, 241, 234); c.primary = RGB(29, 27, 24);
        c.secondary = RGB(92, 86, 77); c.muted = RGB(138, 131, 120);
        c.accent = RGB(196, 93, 54); c.track = RGB(222, 218, 210);
    } else if (t == 1) {
        c.bg = RGB(238, 243, 241); c.primary = RGB(23, 36, 34);
        c.secondary = RGB(78, 97, 93); c.muted = RGB(124, 143, 139);
        c.accent = RGB(44, 111, 102); c.track = RGB(214, 224, 220);
    } else if (t == 2) {
        c.bg = RGB(20, 19, 17); c.primary = RGB(239, 234, 224);
        c.secondary = RGB(181, 174, 162); c.muted = RGB(125, 119, 109);
        c.accent = RGB(219, 137, 80); c.track = RGB(48, 45, 40);
    } else {
        c.bg = RGB(0, 0, 0); c.primary = RGB(226, 221, 211);
        c.secondary = RGB(140, 134, 124); c.muted = RGB(92, 88, 82);
        c.accent = RGB(212, 134, 79); c.track = RGB(36, 34, 32);
    }
    return c;
}

static void ToggleFullscreen(HWND hwnd) {
    if (!g_fullscreen) {
        g_prevStyle = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
        GetWindowPlacement(hwnd, &g_prevPlacement);
        MONITORINFO mi = { .cbSize = sizeof(mi) };
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLongPtrW(hwnd, GWL_STYLE, (g_prevStyle & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
            SetWindowPos(hwnd, g_topMost ? HWND_TOPMOST : HWND_TOP,
                         mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            g_fullscreen = TRUE;
        }
    } else {
        SetWindowLongPtrW(hwnd, GWL_STYLE, g_prevStyle);
        SetWindowPlacement(hwnd, &g_prevPlacement);
        SetWindowPos(hwnd, g_topMost ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_fullscreen = FALSE;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void ApplyTopMost(HWND hwnd) {
    SetWindowPos(hwnd, g_topMost ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void TogglePowerSave(void) {
    if (g_powerSave) {
        g_powerSave = FALSE;
    } else if (g_autoNight == 0 && g_themeIdx == 3) {
        g_themeIdx = 2;
        SavePrefs();
    } else {
        g_powerSave = TRUE;
    }
}

static void StartPomodoro(int minutes, BOOL isBreak) {
    g_pomoIsBreak = isBreak;
    g_pomoRemMs = (ULONGLONG)minutes * 60ULL * 1000ULL;
    g_pomoEndTick = GetTickCount64() + g_pomoRemMs;
    g_pomoActive = TRUE;
    g_pomoRunning = TRUE;
}

static void TogglePomodoroPause(void) {
    if (!g_pomoActive) return;
    if (g_pomoRunning) {
        ULONGLONG now = GetTickCount64();
        g_pomoRemMs = (g_pomoEndTick > now) ? (g_pomoEndTick - now) : 0;
        g_pomoRunning = FALSE;
    } else {
        g_pomoEndTick = GetTickCount64() + g_pomoRemMs;
        g_pomoRunning = TRUE;
    }
}


/* =====================================================================
   v2.3.0 Native Win32 Region Picker Dialog (Hybrid Search + 3-Level Combo)
   ===================================================================== */
#define IDC_CP_GPS      2000
#define IDC_CP_AUTO     2001
#define IDC_CP_SEARCH   2002
#define IDC_CP_SEARCHBT 2003
#define IDC_CP_LIST     2004
#define IDC_CP_COUNTRY  2005
#define IDC_CP_ADMIN    2006
#define IDC_CP_CITY     2007
#define IDC_CP_OK       2008
#define IDC_CP_CANCEL   2009

typedef struct {
    wchar_t name[64];
    wchar_t sub[96];
    double lat;
    double lon;
    BOOL online;
} SearchMatch;

#define MAX_SEARCH_MATCHES 24
static HWND g_cpWnd = NULL;
static HFONT g_cpFont = NULL;
static SearchMatch g_cpMatches[MAX_SEARCH_MATCHES];
static int g_cpMatchCount = 0;
static LONG g_cpSearchSeq = 0;

static void UrlEncodeUtf8(const wchar_t* wide, char* out, size_t cap) {
    char u8[256] = "";
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, u8, sizeof(u8), NULL, NULL);
    size_t o = 0;
    for (size_t i = 0; u8[i] && o + 4 < cap; i++) {
        unsigned char c = (unsigned char)u8[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            o += (size_t)snprintf(out + o, cap - o, "%%%02X", c);
        }
    }
    out[o] = '\0';
}

static BOOL WcsContainsI(const wchar_t* hay, const wchar_t* needle) {
    if (!needle || !needle[0]) return TRUE;
    wchar_t h[128], n[128];
    wcsncpy(h, hay, 127); h[127] = L'\0';
    wcsncpy(n, needle, 127); n[127] = L'\0';
    CharLowerW(h);
    CharLowerW(n);
    return wcsstr(h, n) != NULL;
}

static void CpFillListBox(HWND hDlg) {
    HWND hList = GetDlgItem(hDlg, IDC_CP_LIST);
    SendMessageW(hList, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < g_cpMatchCount; i++) {
        wchar_t row[200];
        swprintf(row, 200, L"%ls  (%ls · %ls)", g_cpMatches[i].name, g_cpMatches[i].sub,
                 g_cpMatches[i].online ? L"在线" : L"内置");
        SendMessageW(hList, LB_ADDSTRING, 0, (LPARAM)row);
    }
}

static void CpRunLocalSearch(HWND hDlg) {
    wchar_t q[96] = L"";
    GetWindowTextW(GetDlgItem(hDlg, IDC_CP_SEARCH), q, 96);
    g_cpMatchCount = 0;
    if (!q[0]) {
        CpFillListBox(hDlg);
        return;
    }
    for (int i = 0; i < CITY_DB_COUNT && g_cpMatchCount < 12; i++) {
        if (WcsContainsI(g_cityDb[i].city, q) || WcsContainsI(g_cityDb[i].admin, q) || WcsContainsI(g_cityDb[i].country, q)) {
            SearchMatch* m = &g_cpMatches[g_cpMatchCount++];
            wcsncpy(m->name, g_cityDb[i].city, 63); m->name[63] = L'\0';
            swprintf(m->sub, 96, L"%ls · %ls", g_cityDb[i].country, g_cityDb[i].admin);
            m->lat = g_cityDb[i].lat;
            m->lon = g_cityDb[i].lon;
            m->online = FALSE;
        }
    }
    CpFillListBox(hDlg);
}

typedef struct {
    HWND hDlg;
    LONG seq;
    wchar_t query[96];
} GeoJob;

typedef struct {
    LONG seq;
    int count;
    SearchMatch items[8];
} GeoResult;

static DWORD WINAPI GeoSearchWorker(LPVOID param) {
    GeoJob* job = (GeoJob*)param;
    GeoResult* res = (GeoResult*)calloc(1, sizeof(GeoResult));
    if (!res) { free(job); return 0; }
    res->seq = job->seq;

    char enc[384] = "";
    UrlEncodeUtf8(job->query, enc, sizeof(enc));
    wchar_t encW[384] = L"";
    MultiByteToWideChar(CP_UTF8, 0, enc, -1, encW, 384);

    wchar_t path[512];
    swprintf(path, 512, L"/v1/search?name=%ls&count=6&language=zh&format=json", encW);

    char buf[16384];
    if (WinHttpGetUtf8(L"geocoding-api.open-meteo.com", path, buf, sizeof(buf))) {
        const char* p = JsonFindKey(buf, "results");
        if (p && *p == '[') {
            p++;
            while (*p && res->count < 6) {
                while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',') p++;
                if (*p == ']' || *p != '{') break;
                const char* obj = p;
                const char* end = strchr(obj, '}');
                if (!end) break;
                size_t len = (size_t)(end - obj + 1);
                if (len < 2048) {
                    char slice[2048];
                    memcpy(slice, obj, len);
                    slice[len] = '\0';
                    char nameA[96] = "", countryA[96] = "", adminA[96] = "";
                    double la = 0, lo = 0;
                    if (JsonGetString(slice, "name", nameA, sizeof(nameA)) &&
                        JsonGetNumberAfter(slice, "latitude", &la) &&
                        JsonGetNumberAfter(slice, "longitude", &lo)) {
                        JsonGetString(slice, "country", countryA, sizeof(countryA));
                        JsonGetString(slice, "admin1", adminA, sizeof(adminA));
                        SearchMatch* m = &res->items[res->count++];
                        MultiByteToWideChar(CP_UTF8, 0, nameA, -1, m->name, 64);
                        wchar_t coW[48] = L"", adW[48] = L"";
                        if (countryA[0]) MultiByteToWideChar(CP_UTF8, 0, countryA, -1, coW, 48);
                        if (adminA[0]) MultiByteToWideChar(CP_UTF8, 0, adminA, -1, adW, 48);
                        if (coW[0] && adW[0] && wcscmp(adW, m->name) != 0) swprintf(m->sub, 96, L"%ls · %ls", coW, adW);
                        else if (coW[0]) wcsncpy(m->sub, coW, 95);
                        else wcscpy(m->sub, L"全球地区");
                        m->lat = la;
                        m->lon = lo;
                        m->online = TRUE;
                    }
                }
                p = end + 1;
            }
        }
    }

    if (IsWindow(job->hDlg)) {
        PostMessageW(job->hDlg, WM_APP_GEO_DONE, 0, (LPARAM)res);
    } else {
        free(res);
    }
    free(job);
    return 0;
}

static void CpTriggerOnlineSearch(HWND hDlg) {
    CpRunLocalSearch(hDlg);
    wchar_t q[96] = L"";
    GetWindowTextW(GetDlgItem(hDlg, IDC_CP_SEARCH), q, 96);
    if (wcslen(q) < 1) return;
    GeoJob* job = (GeoJob*)calloc(1, sizeof(GeoJob));
    if (!job) return;
    job->hDlg = hDlg;
    job->seq = InterlockedIncrement(&g_cpSearchSeq);
    wcsncpy(job->query, q, 95);
    HANDLE h = CreateThread(NULL, 0, GeoSearchWorker, job, 0, NULL);
    if (h) CloseHandle(h);
    else free(job);
}

static void CpSyncCities(HWND hDlg) {
    HWND hCo = GetDlgItem(hDlg, IDC_CP_COUNTRY);
    HWND hAd = GetDlgItem(hDlg, IDC_CP_ADMIN);
    HWND hCi = GetDlgItem(hDlg, IDC_CP_CITY);
    wchar_t co[64] = L"", ad[64] = L"";
    int coIdx = (int)SendMessageW(hCo, CB_GETCURSEL, 0, 0);
    int adIdx = (int)SendMessageW(hAd, CB_GETCURSEL, 0, 0);
    if (coIdx >= 0) SendMessageW(hCo, CB_GETLBTEXT, coIdx, (LPARAM)co);
    if (adIdx >= 0) SendMessageW(hAd, CB_GETLBTEXT, adIdx, (LPARAM)ad);
    SendMessageW(hCi, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < CITY_DB_COUNT; i++) {
        if (wcscmp(g_cityDb[i].country, co) == 0 && wcscmp(g_cityDb[i].admin, ad) == 0) {
            LRESULT idx = SendMessageW(hCi, CB_ADDSTRING, 0, (LPARAM)g_cityDb[i].city);
            SendMessageW(hCi, CB_SETITEMDATA, (WPARAM)idx, (LPARAM)i);
        }
    }
    SendMessageW(hCi, CB_SETCURSEL, 0, 0);
}

static void CpSyncAdmins(HWND hDlg) {
    HWND hCo = GetDlgItem(hDlg, IDC_CP_COUNTRY);
    HWND hAd = GetDlgItem(hDlg, IDC_CP_ADMIN);
    wchar_t co[64] = L"";
    int coIdx = (int)SendMessageW(hCo, CB_GETCURSEL, 0, 0);
    if (coIdx >= 0) SendMessageW(hCo, CB_GETLBTEXT, coIdx, (LPARAM)co);
    SendMessageW(hAd, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < CITY_DB_COUNT; i++) {
        if (wcscmp(g_cityDb[i].country, co) == 0) {
            if (SendMessageW(hAd, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)g_cityDb[i].admin) == CB_ERR) {
                SendMessageW(hAd, CB_ADDSTRING, 0, (LPARAM)g_cityDb[i].admin);
            }
        }
    }
    SendMessageW(hAd, CB_SETCURSEL, 0, 0);
    CpSyncCities(hDlg);
}

static void CpInitCombos(HWND hDlg) {
    HWND hCo = GetDlgItem(hDlg, IDC_CP_COUNTRY);
    HWND hAd = GetDlgItem(hDlg, IDC_CP_ADMIN);
    HWND hCi = GetDlgItem(hDlg, IDC_CP_CITY);
    SendMessageW(hCo, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < CITY_DB_COUNT; i++) {
        if (SendMessageW(hCo, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)g_cityDb[i].country) == CB_ERR) {
            SendMessageW(hCo, CB_ADDSTRING, 0, (LPARAM)g_cityDb[i].country);
        }
    }
    int foundIdx = 0;
    for (int i = 0; i < CITY_DB_COUNT; i++) {
        if (wcscmp(g_cityDb[i].city, g_manualName) == 0) { foundIdx = i; break; }
    }
    LRESULT coPos = SendMessageW(hCo, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)g_cityDb[foundIdx].country);
    SendMessageW(hCo, CB_SETCURSEL, coPos >= 0 ? (WPARAM)coPos : 0, 0);
    CpSyncAdmins(hDlg);
    LRESULT adPos = SendMessageW(hAd, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)g_cityDb[foundIdx].admin);
    if (adPos >= 0) { SendMessageW(hAd, CB_SETCURSEL, (WPARAM)adPos, 0); CpSyncCities(hDlg); }
    LRESULT ciPos = SendMessageW(hCi, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)g_cityDb[foundIdx].city);
    if (ciPos >= 0) SendMessageW(hCi, CB_SETCURSEL, (WPARAM)ciPos, 0);
}

static void ApplyManualCityWin(const wchar_t* name, double lat, double lon) {
    g_autoIp = FALSE;
    g_locMode = 1;
    wcsncpy(g_manualName, name, 63);
    g_manualName[63] = L'\0';
    g_manualLat = lat;
    g_manualLon = lon;
    SavePrefs();
    TriggerWeatherRefresh();
    if (g_hwnd) InvalidateRect(g_hwnd, NULL, FALSE);
}

static void CpConfirmSelection(HWND hwnd) {
    int lbSel = (int)SendMessageW(GetDlgItem(hwnd, IDC_CP_LIST), LB_GETCURSEL, 0, 0);
    if (lbSel >= 0 && lbSel < g_cpMatchCount) {
        ApplyManualCityWin(g_cpMatches[lbSel].name, g_cpMatches[lbSel].lat, g_cpMatches[lbSel].lon);
    } else {
        HWND hCi = GetDlgItem(hwnd, IDC_CP_CITY);
        int ciSel = (int)SendMessageW(hCi, CB_GETCURSEL, 0, 0);
        if (ciSel >= 0) {
            int dbIdx = (int)SendMessageW(hCi, CB_GETITEMDATA, (WPARAM)ciSel, 0);
            if (dbIdx >= 0 && dbIdx < CITY_DB_COUNT) {
                ApplyManualCityWin(g_cityDb[dbIdx].city, g_cityDb[dbIdx].lat, g_cityDb[dbIdx].lon);
            }
        }
    }
    DestroyWindow(hwnd);
}

static void ClampPopupToMonitor(HWND parent, int w, int h, int* outX, int* outY) {
    RECT pr;
    GetWindowRect(parent, &pr);
    int x = pr.left + ((pr.right - pr.left) - w) / 2;
    int y = pr.top + ((pr.bottom - pr.top) - h) / 2;
    MONITORINFO mi = { .cbSize = sizeof(mi) };
    if (GetMonitorInfoW(MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST), &mi)) {
        if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
        if (y + h > mi.rcWork.bottom) y = mi.rcWork.bottom - h;
        if (x < mi.rcWork.left) x = mi.rcWork.left;
        if (y < mi.rcWork.top) y = mi.rcWork.top;
    }
    *outX = x;
    *outY = y;
}

static LRESULT CALLBACK CityPickerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_cpFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
            HWND h;
            h = CreateWindowW(L"BUTTON", g_locMode == 2 ? L"✓ 精准定位（系统区县坐标）" : L"精准定位（系统区县坐标）",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 16, 14, 210, 34, hwnd, (HMENU)IDC_CP_GPS, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"BUTTON", g_locMode == 0 ? L"✓ 自动定位（IP 归属地）" : L"自动定位（IP 归属地）",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 234, 14, 210, 34, hwnd, (HMENU)IDC_CP_AUTO, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"STATIC", L"全球城市 / 区县搜索（支持中英文，双击结果立即生效）：",
                              WS_CHILD | WS_VISIBLE, 16, 58, 428, 20, hwnd, NULL, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 16, 82, 330, 28, hwnd, (HMENU)IDC_CP_SEARCH, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"BUTTON", L"联网搜索",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 354, 81, 90, 30, hwnd, (HMENU)IDC_CP_SEARCHBT, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY, 16, 118, 428, 126, hwnd, (HMENU)IDC_CP_LIST, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"STATIC", L"或通过三级联动选择（国家/地区 → 省/州 → 城市）：",
                              WS_CHILD | WS_VISIBLE, 16, 254, 428, 20, hwnd, NULL, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                              16, 280, 136, 220, hwnd, (HMENU)IDC_CP_COUNTRY, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                              160, 280, 136, 220, hwnd, (HMENU)IDC_CP_ADMIN, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                              304, 280, 140, 220, hwnd, (HMENU)IDC_CP_CITY, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"BUTTON", L"确认选择",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 240, 330, 100, 34, hwnd, (HMENU)IDC_CP_OK, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            h = CreateWindowW(L"BUTTON", L"取消",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 348, 330, 96, 34, hwnd, (HMENU)IDC_CP_CANCEL, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_cpFont, TRUE);

            CpInitCombos(hwnd);
            return 0;
        }
        case WM_APP_GEO_DONE: {
            GeoResult* res = (GeoResult*)lParam;
            if (res) {
                if (res->seq == g_cpSearchSeq) {
                    for (int i = 0; i < res->count && g_cpMatchCount < MAX_SEARCH_MATCHES; i++) {
                        BOOL dup = FALSE;
                        for (int m = 0; m < g_cpMatchCount; m++) {
                            if (wcscmp(g_cpMatches[m].name, res->items[i].name) == 0 ||
                                (fabs(g_cpMatches[m].lat - res->items[i].lat) < 0.15 &&
                                 fabs(g_cpMatches[m].lon - res->items[i].lon) < 0.15)) {
                                dup = TRUE; break;
                            }
                        }
                        if (!dup) g_cpMatches[g_cpMatchCount++] = res->items[i];
                    }
                    CpFillListBox(hwnd);
                }
                free(res);
            }
            return 0;
        }
        case WM_COMMAND: {
            WORD id = LOWORD(wParam);
            WORD code = HIWORD(wParam);
            if (id == IDC_CP_GPS) {
                g_gpsPrompted = TRUE;
                g_locMode = 2;
                g_autoIp = FALSE;
                SavePrefs();
                TriggerWeatherRefresh();
                DestroyWindow(hwnd);
                return 0;
            } else if (id == IDC_CP_AUTO) {
                g_locMode = 0;
                g_autoIp = TRUE;
                SavePrefs();
                TriggerWeatherRefresh();
                DestroyWindow(hwnd);
                return 0;
            } else if (id == IDC_CP_SEARCH && code == EN_CHANGE) {
                InterlockedIncrement(&g_cpSearchSeq);
                CpRunLocalSearch(hwnd);
                return 0;
            } else if (id == IDC_CP_SEARCHBT) {
                CpTriggerOnlineSearch(hwnd);
                return 0;
            } else if (id == IDC_CP_LIST && code == LBN_DBLCLK) {
                int sel = (int)SendMessageW(GetDlgItem(hwnd, IDC_CP_LIST), LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < g_cpMatchCount) {
                    ApplyManualCityWin(g_cpMatches[sel].name, g_cpMatches[sel].lat, g_cpMatches[sel].lon);
                    DestroyWindow(hwnd);
                }
                return 0;
            } else if (id == IDC_CP_COUNTRY && code == CBN_SELCHANGE) {
                CpSyncAdmins(hwnd);
                return 0;
            } else if (id == IDC_CP_ADMIN && code == CBN_SELCHANGE) {
                CpSyncCities(hwnd);
                return 0;
            } else if (id == IDOK) {
                if (GetFocus() == GetDlgItem(hwnd, IDC_CP_SEARCH)) {
                    CpTriggerOnlineSearch(hwnd);
                } else {
                    CpConfirmSelection(hwnd);
                }
                return 0;
            } else if (id == IDC_CP_OK) {
                CpConfirmSelection(hwnd);
                return 0;
            } else if (id == IDC_CP_CANCEL || id == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (g_cpFont) { DeleteObject(g_cpFont); g_cpFont = NULL; }
            g_cpWnd = NULL;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void OpenCityPickerWindow(HWND parent) {
    if (g_cpWnd && IsWindow(g_cpWnd)) {
        SetForegroundWindow(g_cpWnd);
        return;
    }
    static BOOL registered = FALSE;
    if (!registered) {
        WNDCLASSEXW wc = { .cbSize = sizeof(WNDCLASSEXW) };
        wc.lpfnWndProc = CityPickerProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"ChenxiCityPickerClass";
        RegisterClassExW(&wc);
        registered = TRUE;
    }
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | (g_topMost ? WS_EX_TOPMOST : 0);
    RECT adj = { 0, 0, 460, 380 };
    AdjustWindowRectEx(&adj, style, FALSE, exStyle);
    int w = adj.right - adj.left;
    int h = adj.bottom - adj.top;
    int x = 0, y = 0;
    ClampPopupToMonitor(parent, w, h, &x, &y);
    g_cpWnd = CreateWindowExW(
        exStyle,
        L"ChenxiCityPickerClass",
        L"选择天气地区 · 晨夕时钟 v2.4.2",
        style,
        x, y, w, h,
        parent, NULL, GetModuleHandleW(NULL), NULL
    );
}


/* =====================================================================
   v2.4.0 Soft Pre-Permission GPS Prompt Window
   ===================================================================== */
#define IDC_GPS_DECLINE 2101
#define IDC_GPS_CONT    2102
static HWND g_gpsPromptWnd = NULL;
static HFONT g_gpsFont = NULL;

static LRESULT CALLBACK GpsPromptProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_gpsFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
            HWND h;
            h = CreateWindowW(L"STATIC",
                L"开启系统精准定位后，晨夕时钟会直接将经纬度坐标传给天气接口，精准同步你所在区县的实时天气（仅用于请求天气，不上传也不保存轨迹）。\n\n选择「不了，谢谢」将继续使用 IP 自动定位。",
                WS_CHILD | WS_VISIBLE, 20, 18, 370, 92, hwnd, NULL, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_gpsFont, TRUE);

            h = CreateWindowW(L"BUTTON", L"不了，谢谢",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 188, 122, 100, 34, hwnd, (HMENU)IDC_GPS_DECLINE, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_gpsFont, TRUE);

            h = CreateWindowW(L"BUTTON", L"继续",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 298, 122, 92, 34, hwnd, (HMENU)IDC_GPS_CONT, NULL, NULL);
            SendMessageW(h, WM_SETFONT, (WPARAM)g_gpsFont, TRUE);
            return 0;
        }
        case WM_COMMAND: {
            WORD id = LOWORD(wParam);
            if (id == IDC_GPS_DECLINE || id == IDCANCEL) {
                g_gpsPrompted = TRUE;
                SavePrefs();
                DestroyWindow(hwnd);
                return 0;
            } else if (id == IDC_GPS_CONT || id == IDOK) {
                g_gpsPrompted = TRUE;
                g_locMode = 2;
                g_autoIp = FALSE;
                SavePrefs();
                DestroyWindow(hwnd);
                TriggerWeatherRefresh();
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            g_gpsPrompted = TRUE;
            SavePrefs();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (g_gpsFont) { DeleteObject(g_gpsFont); g_gpsFont = NULL; }
            g_gpsPromptWnd = NULL;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void OpenGpsPromptWindow(HWND parent) {
    if (g_gpsPromptWnd && IsWindow(g_gpsPromptWnd)) return;
    static BOOL reg = FALSE;
    if (!reg) {
        WNDCLASSEXW wc = { .cbSize = sizeof(WNDCLASSEXW) };
        wc.lpfnWndProc = GpsPromptProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"ChenxiGpsPromptClass";
        RegisterClassExW(&wc);
        reg = TRUE;
    }
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | (g_topMost ? WS_EX_TOPMOST : 0);
    RECT adj = { 0, 0, 410, 172 };
    AdjustWindowRectEx(&adj, style, FALSE, exStyle);
    int w = adj.right - adj.left;
    int h = adj.bottom - adj.top;
    int x = 0, y = 0;
    ClampPopupToMonitor(parent, w, h, &x, &y);
    g_gpsPromptWnd = CreateWindowExW(
        exStyle,
        L"ChenxiGpsPromptClass",
        L"使用更精准的位置同步天气",
        style,
        x, y, w, h,
        parent, NULL, GetModuleHandleW(NULL), NULL
    );
}

static void ShowContextMenuAt(HWND hwnd, int x, int y) {
    HMENU hMenu = CreatePopupMenu();
    HMENU hTheme = CreatePopupMenu();
    HMENU hPomo = CreatePopupMenu();
    HMENU hCity = CreatePopupMenu();

    AppendMenuW(hMenu, MF_STRING | (g_fullscreen ? MF_CHECKED : 0), IDM_FULLSCREEN, L"一键全屏 (F11 / 双击)");
    AppendMenuW(hMenu, MF_STRING | ((g_powerSave || (g_autoNight == 0 && g_themeIdx == 3)) ? MF_CHECKED : 0), IDM_POWERSAVE, L"纯黑省电模式 (P)");
    AppendMenuW(hMenu, MF_STRING | (g_topMost ? MF_CHECKED : 0), IDM_TOPMOST, L"窗口置顶 (T)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    /* Pomodoro submenu */
    if (g_pomoActive) {
        AppendMenuW(hPomo, MF_STRING, IDM_POMO_PAUSE, g_pomoRunning ? L"暂停番茄钟" : L"继续番茄钟");
        AppendMenuW(hPomo, MF_STRING, IDM_POMO_STOP, L"关闭番茄钟");
        AppendMenuW(hPomo, MF_SEPARATOR, 0, NULL);
    }
    AppendMenuW(hPomo, MF_STRING, IDM_POMO_25, L"专注 25 分钟（标准）");
    AppendMenuW(hPomo, MF_STRING, IDM_POMO_45, L"专注 45 分钟（深度）");
    AppendMenuW(hPomo, MF_STRING, IDM_POMO_15, L"短专注 15 分钟");
    AppendMenuW(hPomo, MF_STRING, IDM_POMO_5B, L"休息 5 分钟");
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hPomo, L"番茄钟");

    /* Theme submenu */
    AppendMenuW(hTheme, MF_STRING | ((g_autoNight == 0 && g_themeIdx == 0 && !g_powerSave) ? MF_CHECKED : 0), IDM_THEME_PAPER, L"宣纸晨光");
    AppendMenuW(hTheme, MF_STRING | ((g_autoNight == 0 && g_themeIdx == 1 && !g_powerSave) ? MF_CHECKED : 0), IDM_THEME_CELADON, L"青瓷晴岚");
    AppendMenuW(hTheme, MF_STRING | ((g_autoNight == 0 && g_themeIdx == 2 && !g_powerSave) ? MF_CHECKED : 0), IDM_THEME_DUSK, L"暮色琥珀");
    AppendMenuW(hTheme, MF_STRING | ((g_autoNight == 0 && g_themeIdx == 3) || g_powerSave ? MF_CHECKED : 0), IDM_THEME_OLED, L"纯黑省电 (OLED)");
    AppendMenuW(hTheme, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hTheme, MF_STRING | (g_autoNight == 1 ? MF_CHECKED : 0), IDM_AUTO_DUSK, L"自适应自动夜间（夜暮色）");
    AppendMenuW(hTheme, MF_STRING | (g_autoNight == 2 ? MF_CHECKED : 0), IDM_AUTO_OLED, L"自适应自动夜间（夜纯黑）");
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hTheme, L"主题与自动夜间");

    /* Weather Region submenu (Auto IP default + 3-level picker & global search dialog) */
    AppendMenuW(hCity, MF_STRING | (g_locMode == 2 ? MF_CHECKED : 0), IDM_CITY_GPS, L"精准定位（系统区县坐标）");
    AppendMenuW(hCity, MF_STRING | (g_locMode == 0 ? MF_CHECKED : 0), IDM_CITY_AUTO, L"自动定位（IP 归属地）");
    wchar_t pickLbl[128];
    if (g_locMode == 1) swprintf(pickLbl, 128, L"选择地区 / 全球搜索…（当前：%ls）", g_manualName);
    else wcscpy(pickLbl, L"选择地区 / 全球搜索…");
    AppendMenuW(hCity, MF_STRING | (g_locMode == 1 ? MF_CHECKED : 0), IDM_CITY_PICKER, pickLbl);
    AppendMenuW(hCity, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hCity, MF_STRING, IDM_REFRESH_WX, L"立即刷新位置与天气");
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hCity, L"天气地区");

    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING | (g_use24h ? MF_CHECKED : 0), IDM_FMT24, L"24 小时制");
    AppendMenuW(hMenu, MF_STRING | (g_showSeconds ? MF_CHECKED : 0), IDM_SECONDS, L"显示秒数与进度条");
    AppendMenuW(hMenu, MF_STRING | (g_showWeather ? MF_CHECKED : 0), IDM_SHOW_WEATHER, L"显示实时天气");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_OPEN_SITE, L"关于 · www.iLyk.top");
    AppendMenuW(hMenu, MF_STRING, IDM_OPEN_IPSB, L"IP 定位数据来源：IP.SB");
    AppendMenuW(hMenu, MF_STRING, IDM_EXIT, L"退出");

    SetForegroundWindow(hwnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, x, y, 0, hwnd, NULL);
    DestroyMenu(hMenu);
}

/* =====================================================================
   Double-Buffered Renderer
   ===================================================================== */
static void RenderClock(HWND hwnd, HDC hdc) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

    SYSTEMTIME st;
    GetLocalTime(&st);

    int activeTheme = ResolveTheme(st.wHour);
    ThemeColors col = GetThemeColors(activeTheme);
    BOOL isPureBlack = (activeTheme == 3);

    if (isPureBlack && st.wMinute != g_lastDriftMin) {
        g_lastDriftMin = st.wMinute;
        g_driftX = (rand() % 21) - 10;
        g_driftY = (rand() % 17) - 8;
    } else if (!isPureBlack) {
        g_driftX = 0;
        g_driftY = 0;
    }

    HBRUSH bgBrush = CreateSolidBrush(col.bg);
    FillRect(memDC, &rc, bgBrush);
    DeleteObject(bgBrush);
    SetBkMode(memDC, TRANSPARENT);

    int mainFontH = (int)(h * 0.34);
    int maxByW = (int)(w * (g_showSeconds ? 0.25 : 0.30));
    if (mainFontH > maxByW) mainFontH = maxByW;
    if (mainFontH < 48) mainFontH = 48;

    int secFontH = (int)(mainFontH * 0.34);
    if (secFontH < 20) secFontH = 20;

    int dateFontH = (int)(mainFontH * 0.14);
    if (dateFontH < 16) dateFontH = 16;
    if (dateFontH > 32) dateFontH = 32;

    int wxFontH = (int)(dateFontH * 0.90);
    if (wxFontH < 15) wxFontH = 15;
    if (wxFontH > 24) wxFontH = 24;

    int smallFontH = 14;
    int tinyFontH = 12;

    HFONT fMain = CreateFontW(-mainFontH, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI Light");
    HFONT fSec = CreateFontW(-secFontH, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HFONT fDate = CreateFontW(-dateFontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    HFONT fWx = CreateFontW(-wxFontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    HFONT fSmall = CreateFontW(-smallFontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    HFONT fTiny = CreateFontW(-tinyFontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");

    int cx = w / 2 + g_driftX;
    int cy = h / 2 + g_driftY;

    int dispHour = st.wHour;
    const wchar_t* period = L"";
    if (!g_use24h) {
        period = (st.wHour >= 12) ? L"PM" : L"AM";
        dispHour = st.wHour % 12;
        if (dispHour == 0) dispHour = 12;
    }
    wchar_t hmBuf[16];
    swprintf(hmBuf, 16, L"%02d:%02d", dispHour, st.wMinute);
    wchar_t secBuf[8];
    swprintf(secBuf, 8, L"%02d", st.wSecond);

    HFONT oldFont = (HFONT)SelectObject(memDC, fMain);
    SIZE szHM = {0, 0};
    GetTextExtentPoint32W(memDC, hmBuf, (int)wcslen(hmBuf), &szHM);

    SelectObject(memDC, fSec);
    SIZE szSec = {0, 0};
    SIZE szPeriod = {0, 0};
    if (g_showSeconds) GetTextExtentPoint32W(memDC, secBuf, (int)wcslen(secBuf), &szSec);
    if (!g_use24h) GetTextExtentPoint32W(memDC, period, (int)wcslen(period), &szPeriod);

    int sideW = 0;
    if (g_showSeconds && szSec.cx > sideW) sideW = szSec.cx;
    if (!g_use24h && szPeriod.cx > sideW) sideW = szPeriod.cx;
    int gap = (g_showSeconds || !g_use24h) ? (int)(secFontH * 0.30) : 0;
    int totalTimeW = szHM.cx + gap + sideW;
    int timeLeft = cx - totalTimeW / 2;
    int timeTop = cy - szHM.cy / 2 - (int)(h * 0.04);

    /* Date + Weekday */
    static const wchar_t* wkNames[7] = { L"星期日", L"星期一", L"星期二", L"星期三", L"星期四", L"星期五", L"星期六" };
    wchar_t dateBuf[64];
    swprintf(dateBuf, 64, L"%04d 年 %02d 月 %02d 日   %ls", st.wYear, st.wMonth, st.wDay, wkNames[st.wDayOfWeek % 7]);
    SelectObject(memDC, fDate);
    SetTextColor(memDC, col.secondary);
    RECT rDate = { 0, timeTop - dateFontH - 18, w, timeTop - 6 };
    DrawTextW(memDC, dateBuf, -1, &rDate, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);

    /* HH:MM */
    SelectObject(memDC, fMain);
    SetTextColor(memDC, col.primary);
    TextOutW(memDC, timeLeft, timeTop, hmBuf, (int)wcslen(hmBuf));

    /* Seconds & AM/PM */
    if (g_showSeconds || !g_use24h) {
        SelectObject(memDC, fSec);
        int sx = timeLeft + szHM.cx + gap;
        if (!g_use24h) {
            SetTextColor(memDC, col.accent);
            TextOutW(memDC, sx, timeTop + (int)(szHM.cy * 0.25), period, (int)wcslen(period));
        }
        if (g_showSeconds) {
            SetTextColor(memDC, col.secondary);
            TextOutW(memDC, sx, timeTop + szHM.cy - szSec.cy - (int)(szHM.cy * 0.14), secBuf, (int)wcslen(secBuf));
        }
    }

    int curY = timeTop + szHM.cy + 14;

    /* 60-second hairline progress bar */
    if (g_showSeconds) {
        int barW = (int)(totalTimeW * 0.78);
        if (barW < 180) barW = 180;
        if (barW > w - 80) barW = w - 80;
        int barLeft = cx - barW / 2;
        RECT rTrack = { barLeft, curY, barLeft + barW, curY + 3 };
        HBRUSH trBr = CreateSolidBrush(col.track);
        FillRect(memDC, &rTrack, trBr);
        DeleteObject(trBr);

        int fillW = (int)(barW * ((st.wSecond + st.wMilliseconds / 1000.0) / 60.0));
        RECT rFill = { barLeft, curY, barLeft + fillW, curY + 3 };
        HBRUSH acBr = CreateSolidBrush(col.accent);
        FillRect(memDC, &rFill, acBr);
        DeleteObject(acBr);
        curY += 22;
    }

    /* Pomodoro countdown */
    if (g_pomoActive) {
        ULONGLONG rem = g_pomoRemMs;
        if (g_pomoRunning) {
            ULONGLONG now = GetTickCount64();
            rem = (g_pomoEndTick > now) ? (g_pomoEndTick - now) : 0;
        }
        ULONGLONG totalSec = (rem + 999) / 1000;
        wchar_t pomoBuf[64];
        swprintf(pomoBuf, 64, L"%ls %02llu:%02llu%ls",
                 g_pomoIsBreak ? L"休息" : L"专注",
                 totalSec / 60, totalSec % 60,
                 g_pomoRunning ? L"" : L" · 已暂停");
        SelectObject(memDC, fDate);
        SetTextColor(memDC, col.accent);
        RECT rPomo = { 0, curY, w, curY + dateFontH + 8 };
        DrawTextW(memDC, pomoBuf, -1, &rPomo, DT_CENTER | DT_TOP | DT_SINGLELINE);
        curY += dateFontH + 14;
    }

    /* Weather line + subtle updating status */
    SetRectEmpty(&g_weatherRect);
    if (g_showWeather) {
        wchar_t wxSnap[160], stSnap[64];
        EnterCriticalSection(&g_wxLock);
        wcsncpy(wxSnap, g_weatherText, 159); wxSnap[159] = L'\0';
        wcsncpy(stSnap, g_locStatusText, 63); stSnap[63] = L'\0';
        LeaveCriticalSection(&g_wxLock);

        if (wxSnap[0]) {
            SelectObject(memDC, fWx);
            SetTextColor(memDC, col.secondary);
            SIZE szWx = {0, 0};
            GetTextExtentPoint32W(memDC, wxSnap, (int)wcslen(wxSnap), &szWx);
            int wxX = cx - szWx.cx / 2;
            TextOutW(memDC, wxX, curY, wxSnap, (int)wcslen(wxSnap));
            g_weatherRect.left = wxX - 10;
            g_weatherRect.top = curY - 4;
            g_weatherRect.right = wxX + szWx.cx + 10;
            g_weatherRect.bottom = curY + szWx.cy + 4;
            curY += szWx.cy + 6;
        }
        if (stSnap[0]) {
            SelectObject(memDC, fTiny);
            SetTextColor(memDC, col.muted);
            RECT rSt = { 0, curY, w, curY + tinyFontH + 6 };
            DrawTextW(memDC, stSnap, -1, &rSt, DT_CENTER | DT_TOP | DT_SINGLELINE);
        }
    }

    /* Top-right shortcut hint */
    if (!(isPureBlack && g_fullscreen)) {
        SelectObject(memDC, fSmall);
        SetTextColor(memDC, col.muted);
        RECT rHint = { 18, 12, w - 18, 36 };
        DrawTextW(memDC, L"右键菜单  ·  F11 全屏  ·  P 纯黑省电", -1, &rHint, DT_RIGHT | DT_TOP | DT_SINGLELINE);
    }

    /* Subtle clickable credit (hidden in pure black OLED mode) */
    if (!isPureBlack) {
        const wchar_t* creditText = L"由iLyk.top 开发制作 · www.iLyk.top";
        SelectObject(memDC, fSmall);
        SetTextColor(memDC, col.muted);
        SIZE szCred = {0, 0};
        GetTextExtentPoint32W(memDC, creditText, (int)wcslen(creditText), &szCred);
        int credX = (w - szCred.cx) / 2;
        int credY = h - szCred.cy - 16;
        g_creditRect.left = credX - 8;
        g_creditRect.top = credY - 4;
        g_creditRect.right = credX + szCred.cx + 8;
        g_creditRect.bottom = credY + szCred.cy + 4;
        TextOutW(memDC, credX, credY, creditText, (int)wcslen(creditText));
    } else {
        SetRectEmpty(&g_creditRect);
    }

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);

    SelectObject(memDC, oldFont);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
    DeleteObject(fMain);
    DeleteObject(fSec);
    DeleteObject(fDate);
    DeleteObject(fWx);
    DeleteObject(fSmall);
    DeleteObject(fTiny);
}

static void CheckPomodoroFinished(HWND hwnd) {
    if (!g_pomoActive || !g_pomoRunning) return;
    ULONGLONG now = GetTickCount64();
    if (now >= g_pomoEndTick) {
        g_pomoRunning = FALSE;
        g_pomoRemMs = 0;
        MessageBeep(MB_ICONINFORMATION);
        if (!g_pomoIsBreak) {
            int r = MessageBoxW(hwnd, L"本轮专注已完成！要开始 5 分钟休息吗？", L"晨夕时钟 · 番茄钟完成", MB_YESNO | MB_ICONINFORMATION);
            if (r == IDYES) StartPomodoro(5, TRUE);
            else g_pomoActive = FALSE;
        } else {
            int r = MessageBoxW(hwnd, L"休息结束！要开始下一轮 25 分钟专注吗？", L"晨夕时钟 · 休息结束", MB_YESNO | MB_ICONINFORMATION);
            if (r == IDYES) StartPomodoro(25, FALSE);
            else g_pomoActive = FALSE;
        }
        InvalidateRect(hwnd, NULL, FALSE);
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = hwnd;
            SetTimer(hwnd, TIMER_CLOCK, 200, NULL);
            SetTimer(hwnd, TIMER_WEATHER, 5 * 60 * 1000, NULL);
            if (!g_gpsPrompted && g_locMode == 0) SetTimer(hwnd, TIMER_GPS_PROMPT, 700, NULL);
            TriggerWeatherRefresh();
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_CLOCK) {
                CheckPomodoroFinished(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (wParam == TIMER_WEATHER) {
                TriggerWeatherRefreshEx(FALSE);
            } else if (wParam == TIMER_GPS_PROMPT) {
                KillTimer(hwnd, TIMER_GPS_PROMPT);
                if (!g_gpsPrompted && g_locMode == 0) OpenGpsPromptWindow(hwnd);
            }
            return 0;

        case WM_APP_WX_UPDATE:
            if (wParam != 0) SavePrefs();
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RenderClock(hwnd, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt;
                if (GetCursorPos(&pt) && ScreenToClient(hwnd, &pt)) {
                    if (PtInRect(&g_weatherRect, pt) || PtInRect(&g_creditRect, pt)) {
                        SetCursor(LoadCursorW(NULL, IDC_HAND));
                        return TRUE;
                    }
                }
            }
            break;
        }

        case WM_LBUTTONDBLCLK:
            ToggleFullscreen(hwnd);
            return 0;

        case WM_LBUTTONUP: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            if (PtInRect(&g_creditRect, pt)) {
                ShellExecuteW(hwnd, L"open", L"https://www.iLyk.top", NULL, NULL, SW_SHOWNORMAL);
            } else if (PtInRect(&g_weatherRect, pt)) {
                TriggerWeatherRefresh();
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            ClientToScreen(hwnd, &pt);
            ShowContextMenuAt(hwnd, pt.x, pt.y);
            return 0;
        }

        case WM_KEYDOWN:
            if (wParam == VK_F11 || wParam == 'F') {
                ToggleFullscreen(hwnd);
            } else if (wParam == VK_ESCAPE && g_fullscreen) {
                ToggleFullscreen(hwnd);
            } else if (wParam == 'P') {
                TogglePowerSave();
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (wParam == 'T') {
                g_topMost = !g_topMost;
                ApplyTopMost(hwnd);
            } else if (wParam == VK_SPACE && g_pomoActive) {
                TogglePomodoroPause();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_COMMAND: {
            WORD id = LOWORD(wParam);
            if (id == IDM_CITY_GPS) {
                g_gpsPrompted = TRUE;
                g_locMode = 2;
                g_autoIp = FALSE;
                SavePrefs();
                TriggerWeatherRefresh();
            } else if (id == IDM_CITY_AUTO) {
                g_locMode = 0;
                g_autoIp = TRUE;
                SavePrefs();
                TriggerWeatherRefresh();
            } else if (id == IDM_CITY_PICKER) {
                OpenCityPickerWindow(hwnd);
            } else switch (id) {
                case IDM_FULLSCREEN:    ToggleFullscreen(hwnd); break;
                case IDM_POWERSAVE:     TogglePowerSave(); break;
                case IDM_TOPMOST:       g_topMost = !g_topMost; ApplyTopMost(hwnd); break;
                case IDM_FMT24:         g_use24h = !g_use24h; SavePrefs(); break;
                case IDM_SECONDS:       g_showSeconds = !g_showSeconds; SavePrefs(); break;
                case IDM_SHOW_WEATHER:  g_showWeather = !g_showWeather; SavePrefs(); if (g_showWeather) TriggerWeatherRefresh(); break;
                case IDM_REFRESH_WX:    TriggerWeatherRefresh(); break;
                case IDM_THEME_PAPER:   g_autoNight = 0; g_powerSave = FALSE; g_themeIdx = 0; SavePrefs(); break;
                case IDM_THEME_CELADON: g_autoNight = 0; g_powerSave = FALSE; g_themeIdx = 1; SavePrefs(); break;
                case IDM_THEME_DUSK:    g_autoNight = 0; g_powerSave = FALSE; g_themeIdx = 2; SavePrefs(); break;
                case IDM_THEME_OLED:    g_autoNight = 0; g_powerSave = FALSE; g_themeIdx = 3; SavePrefs(); break;
                case IDM_AUTO_DUSK:     g_autoNight = 1; g_powerSave = FALSE; SavePrefs(); break;
                case IDM_AUTO_OLED:     g_autoNight = 2; g_powerSave = FALSE; SavePrefs(); break;
                case IDM_POMO_25:       StartPomodoro(25, FALSE); break;
                case IDM_POMO_45:       StartPomodoro(45, FALSE); break;
                case IDM_POMO_15:       StartPomodoro(15, FALSE); break;
                case IDM_POMO_5B:       StartPomodoro(5, TRUE); break;
                case IDM_POMO_PAUSE:    TogglePomodoroPause(); break;
                case IDM_POMO_STOP:     g_pomoActive = FALSE; g_pomoRunning = FALSE; break;
                case IDM_OPEN_SITE:     ShellExecuteW(hwnd, L"open", L"https://www.iLyk.top", NULL, NULL, SW_SHOWNORMAL); break;
                case IDM_OPEN_IPSB:     ShellExecuteW(hwnd, L"open", L"https://ip.sb", NULL, NULL, SW_SHOWNORMAL); break;
                case IDM_EXIT:          DestroyWindow(hwnd); break;
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_DESTROY:
            KillTimer(hwnd, TIMER_CLOCK);
            KillTimer(hwnd, TIMER_WEATHER);
            KillTimer(hwnd, TIMER_GPS_PROMPT);
            SavePrefs();
            EnterCriticalSection(&g_wxLock);
            g_hwnd = NULL;
            LeaveCriticalSection(&g_wxLock);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrev, LPWSTR lpCmd, int nShowCmd) {
    (void)hPrev; (void)lpCmd;
    SetProcessDPIAware();
    srand((unsigned int)GetTickCount64());
    InitializeCriticalSection(&g_wxLock);
    LoadPrefs();

    WNDCLASSEXW wc = { .cbSize = sizeof(WNDCLASSEXW) };
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"ChenxiClockWindowClass";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        0, L"ChenxiClockWindowClass",
        L"晨夕时钟 · www.iLyk.top",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 960, 580,
        NULL, NULL, hInstance, NULL
    );
    if (!hwnd) return 1;

    ShowWindow(hwnd, nShowCmd);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if ((g_cpWnd && IsWindow(g_cpWnd) && IsDialogMessageW(g_cpWnd, &msg)) ||
            (g_gpsPromptWnd && IsWindow(g_gpsPromptWnd) && IsDialogMessageW(g_gpsPromptWnd, &msg))) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
