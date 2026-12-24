#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>

/* Menu IDs */
#define IDM_FULLSCREEN    1001
#define IDM_POWERSAVE     1002
#define IDM_TOPMOST       1003
#define IDM_FMT24         1004
#define IDM_SECONDS       1005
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
#define IDM_OPEN_SITE     1030
#define IDM_EXIT          1031

#define TIMER_CLOCK 1

typedef struct {
    COLORREF bg;
    COLORREF primary;
    COLORREF secondary;
    COLORREF muted;
    COLORREF accent;
    COLORREF track;
} ThemeColors;

/* App state */
static BOOL g_fullscreen = FALSE;
static BOOL g_powerSave = FALSE;
static BOOL g_topMost = FALSE;
static BOOL g_use24h = TRUE;
static BOOL g_showSeconds = TRUE;
static int  g_themeIdx = 2;       /* 0=paper, 1=celadon, 2=dusk, 3=oled */
static int  g_autoNight = 0;      /* 0=manual, 1=auto(paper/dusk), 2=auto(paper/oled) */

static WINDOWPLACEMENT g_prevPlacement = { sizeof(WINDOWPLACEMENT) };
static DWORD g_prevStyle = 0;

/* Pomodoro state (milliseconds via GetTickCount64) */
static BOOL g_pomoActive = FALSE;
static BOOL g_pomoRunning = FALSE;
static BOOL g_pomoIsBreak = FALSE;
static ULONGLONG g_pomoEndTick = 0;
static ULONGLONG g_pomoRemMs = 0;

/* Anti-burn-in pixel drift for pure-black OLED mode */
static int g_lastDriftMin = -1;
static int g_driftX = 0;
static int g_driftY = 0;

/* Cached clickable credit rect */
static RECT g_creditRect = {0, 0, 0, 0};

static int ResolveTheme(int hour24) {
    if (g_powerSave) return 3;
    if (g_autoNight == 1) return (hour24 >= 6 && hour24 < 19) ? 0 : 2;
    if (g_autoNight == 2) return (hour24 >= 6 && hour24 < 19) ? 0 : 3;
    return g_themeIdx;
}

static ThemeColors GetThemeColors(int t) {
    ThemeColors c;
    if (t == 0) { /* 宣纸晨光 */
        c.bg = RGB(244, 241, 234);
        c.primary = RGB(29, 27, 24);
        c.secondary = RGB(92, 86, 77);
        c.muted = RGB(138, 131, 120);
        c.accent = RGB(196, 93, 54);
        c.track = RGB(222, 218, 210);
    } else if (t == 1) { /* 青瓷晴岚 */
        c.bg = RGB(238, 243, 241);
        c.primary = RGB(23, 36, 34);
        c.secondary = RGB(78, 97, 93);
        c.muted = RGB(124, 143, 139);
        c.accent = RGB(44, 111, 102);
        c.track = RGB(214, 224, 220);
    } else if (t == 2) { /* 暮色琥珀 */
        c.bg = RGB(20, 19, 17);
        c.primary = RGB(239, 234, 224);
        c.secondary = RGB(181, 174, 162);
        c.muted = RGB(125, 119, 109);
        c.accent = RGB(219, 137, 80);
        c.track = RGB(48, 45, 40);
    } else { /* 纯黑省电 OLED */
        c.bg = RGB(0, 0, 0);
        c.primary = RGB(226, 221, 211);
        c.secondary = RGB(140, 134, 124);
        c.muted = RGB(92, 88, 82);
        c.accent = RGB(212, 134, 79);
        c.track = RGB(36, 34, 32);
    }
    return c;
}

static void ToggleFullscreen(HWND hwnd) {
    if (!g_fullscreen) {
        g_prevStyle = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
        GetWindowPlacement(hwnd, &g_prevPlacement);
        MONITORINFO mi = { sizeof(mi) };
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

static void ShowContextMenuAt(HWND hwnd, int x, int y) {
    HMENU hMenu = CreatePopupMenu();
    HMENU hTheme = CreatePopupMenu();
    HMENU hPomo = CreatePopupMenu();

    AppendMenuW(hMenu, MF_STRING | (g_fullscreen ? MF_CHECKED : 0), IDM_FULLSCREEN, L"一键全屏 (F11 / 双击)");
    AppendMenuW(hMenu, MF_STRING | (g_powerSave ? MF_CHECKED : 0), IDM_POWERSAVE, L"纯黑省电模式 (P)");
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

    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING | (g_use24h ? MF_CHECKED : 0), IDM_FMT24, L"24 小时制");
    AppendMenuW(hMenu, MF_STRING | (g_showSeconds ? MF_CHECKED : 0), IDM_SECONDS, L"显示秒数与进度条");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_OPEN_SITE, L"关于 · www.iLyk.top");
    AppendMenuW(hMenu, MF_STRING, IDM_EXIT, L"退出");

    SetForegroundWindow(hwnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, x, y, 0, hwnd, NULL);
    DestroyMenu(hMenu);
}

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

    /* Drift slightly each minute in pure black OLED mode */
    if (isPureBlack && st.wMinute != g_lastDriftMin) {
        g_lastDriftMin = st.wMinute;
        g_driftX = (rand() % 21) - 10;
        g_driftY = (rand() % 17) - 8;
    } else if (!isPureBlack) {
        g_driftX = 0;
        g_driftY = 0;
    }

    /* Fill background */
    HBRUSH bgBrush = CreateSolidBrush(col.bg);
    FillRect(memDC, &rc, bgBrush);
    DeleteObject(bgBrush);
    SetBkMode(memDC, TRANSPARENT);

    /* Compute responsive sizes */
    int mainFontH = (int)(h * 0.34);
    int maxByW = (int)(w * (g_showSeconds ? 0.25 : 0.30));
    if (mainFontH > maxByW) mainFontH = maxByW;
    if (mainFontH < 48) mainFontH = 48;

    int secFontH = (int)(mainFontH * 0.34);
    if (secFontH < 20) secFontH = 20;

    int dateFontH = (int)(mainFontH * 0.14);
    if (dateFontH < 16) dateFontH = 16;
    if (dateFontH > 34) dateFontH = 34;

    int smallFontH = 15;

    HFONT fMain = CreateFontW(-mainFontH, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI Light");
    HFONT fSec = CreateFontW(-secFontH, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HFONT fDate = CreateFontW(-dateFontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    HFONT fSmall = CreateFontW(-smallFontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");

    int cx = w / 2 + g_driftX;
    int cy = h / 2 + g_driftY;

    /* Format time */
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

    /* Measure time block */
    SelectObject(memDC, fMain);
    SIZE szHM = {0, 0};
    GetTextExtentPoint32W(memDC, hmBuf, (int)wcslen(hmBuf), &szHM);

    SelectObject(memDC, fSec);
    SIZE szSec = {0, 0};
    if (g_showSeconds) GetTextExtentPoint32W(memDC, secBuf, (int)wcslen(secBuf), &szSec);

    int gap = g_showSeconds ? (int)(secFontH * 0.30) : 0;
    int totalTimeW = szHM.cx + gap + szSec.cx;
    int timeLeft = cx - totalTimeW / 2;
    int timeTop = cy - szHM.cy / 2 - (int)(h * 0.02);

    /* Draw Date + Weekday above clock */
    static const wchar_t* wkNames[7] = { L"星期日", L"星期一", L"星期二", L"星期三", L"星期四", L"星期五", L"星期六" };
    wchar_t dateBuf[64];
    swprintf(dateBuf, 64, L"%04d 年 %02d 月 %02d 日   %s", st.wYear, st.wMonth, st.wDay, wkNames[st.wDayOfWeek % 7]);
    SelectObject(memDC, fDate);
    SetTextColor(memDC, col.secondary);
    RECT rDate = { 0, timeTop - dateFontH - 18, w, timeTop - 6 };
    DrawTextW(memDC, dateBuf, -1, &rDate, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);

    /* Draw HH:MM */
    SelectObject(memDC, fMain);
    SetTextColor(memDC, col.primary);
    TextOutW(memDC, timeLeft, timeTop, hmBuf, (int)wcslen(hmBuf));

    /* Draw seconds & AM/PM */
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

    /* Draw 60-second hairline progress bar */
    int barTop = timeTop + szHM.cy + 14;
    if (g_showSeconds) {
        int barW = (int)(totalTimeW * 0.78);
        if (barW < 180) barW = 180;
        if (barW > w - 80) barW = w - 80;
        int barLeft = cx - barW / 2;
        RECT rTrack = { barLeft, barTop, barLeft + barW, barTop + 3 };
        HBRUSH trBr = CreateSolidBrush(col.track);
        FillRect(memDC, &rTrack, trBr);
        DeleteObject(trBr);

        int fillW = (int)(barW * ((st.wSecond + st.wMilliseconds / 1000.0) / 60.0));
        RECT rFill = { barLeft, barTop, barLeft + fillW, barTop + 3 };
        HBRUSH acBr = CreateSolidBrush(col.accent);
        FillRect(memDC, &rFill, acBr);
        DeleteObject(acBr);
        barTop += 24;
    }

    /* Draw Pomodoro countdown if active */
    if (g_pomoActive) {
        ULONGLONG rem = g_pomoRemMs;
        if (g_pomoRunning) {
            ULONGLONG now = GetTickCount64();
            rem = (g_pomoEndTick > now) ? (g_pomoEndTick - now) : 0;
        }
        ULONGLONG totalSec = (rem + 999) / 1000;
        wchar_t pomoBuf[64];
        swprintf(pomoBuf, 64, L"%s %02llu:%02llu%s",
                 g_pomoIsBreak ? L"休息" : L"专注",
                 totalSec / 60, totalSec % 60,
                 g_pomoRunning ? L"" : L" · 已暂停");
        SelectObject(memDC, fDate);
        SetTextColor(memDC, col.accent);
        RECT rPomo = { 0, barTop, w, barTop + dateFontH + 14 };
        DrawTextW(memDC, pomoBuf, -1, &rPomo, DT_CENTER | DT_TOP | DT_SINGLELINE);
    }

    /* Subtle top-right shortcut hint (hidden in pure black fullscreen) */
    if (!(isPureBlack && g_fullscreen)) {
        SelectObject(memDC, fSmall);
        SetTextColor(memDC, col.muted);
        RECT rHint = { 18, 12, w - 18, 36 };
        DrawTextW(memDC, L"右键菜单  ·  F11 全屏  ·  P 纯黑省电", -1, &rHint, DT_RIGHT | DT_TOP | DT_SINGLELINE);
    }

    /* Subtle clickable website credit (hidden in pure black OLED mode) */
    if (!isPureBlack) {
        const wchar_t* creditText = L"由iLyk.top 开发制作 · www.iLyk.top";
        SelectObject(memDC, fSmall);
        SetTextColor(memDC, col.muted);
        SIZE szCred = {0, 0};
        GetTextExtentPoint32W(memDC, creditText, (int)wcslen(creditText), &szCred);
        int credX = (w - szCred.cx) / 2;
        int credY = h - szCred.cy - 18;
        g_creditRect.left = credX - 8;
        g_creditRect.top = credY - 4;
        g_creditRect.right = credX + szCred.cx + 8;
        g_creditRect.bottom = credY + szCred.cy + 4;
        TextOutW(memDC, credX, credY, creditText, (int)wcslen(creditText));
    } else {
        SetRectEmpty(&g_creditRect);
    }

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);

    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
    DeleteObject(fMain);
    DeleteObject(fSec);
    DeleteObject(fDate);
    DeleteObject(fSmall);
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
            SetTimer(hwnd, TIMER_CLOCK, 200, NULL);
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_CLOCK) {
                CheckPomodoroFinished(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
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

        case WM_LBUTTONDBLCLK:
            ToggleFullscreen(hwnd);
            return 0;

        case WM_LBUTTONUP: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            if (PtInRect(&g_creditRect, pt)) {
                ShellExecuteW(hwnd, L"open", L"https://www.iLyk.top", NULL, NULL, SW_SHOWNORMAL);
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
                g_powerSave = !g_powerSave;
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (wParam == 'T') {
                g_topMost = !g_topMost;
                ApplyTopMost(hwnd);
            } else if (wParam == VK_SPACE && g_pomoActive) {
                TogglePomodoroPause();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IDM_FULLSCREEN:    ToggleFullscreen(hwnd); break;
                case IDM_POWERSAVE:     g_powerSave = !g_powerSave; break;
                case IDM_TOPMOST:       g_topMost = !g_topMost; ApplyTopMost(hwnd); break;
                case IDM_FMT24:         g_use24h = !g_use24h; break;
                case IDM_SECONDS:       g_showSeconds = !g_showSeconds; break;
                case IDM_THEME_PAPER:   g_autoNight = 0; g_powerSave = FALSE; g_themeIdx = 0; break;
                case IDM_THEME_CELADON: g_autoNight = 0; g_powerSave = FALSE; g_themeIdx = 1; break;
                case IDM_THEME_DUSK:    g_autoNight = 0; g_powerSave = FALSE; g_themeIdx = 2; break;
                case IDM_THEME_OLED:    g_autoNight = 0; g_powerSave = TRUE;  g_themeIdx = 3; break;
                case IDM_AUTO_DUSK:     g_autoNight = 1; g_powerSave = FALSE; break;
                case IDM_AUTO_OLED:     g_autoNight = 2; g_powerSave = FALSE; break;
                case IDM_POMO_25:       StartPomodoro(25, FALSE); break;
                case IDM_POMO_45:       StartPomodoro(45, FALSE); break;
                case IDM_POMO_15:       StartPomodoro(15, FALSE); break;
                case IDM_POMO_5B:       StartPomodoro(5, TRUE); break;
                case IDM_POMO_PAUSE:    TogglePomodoroPause(); break;
                case IDM_POMO_STOP:     g_pomoActive = FALSE; g_pomoRunning = FALSE; break;
                case IDM_OPEN_SITE:     ShellExecuteW(hwnd, L"open", L"https://www.iLyk.top", NULL, NULL, SW_SHOWNORMAL); break;
                case IDM_EXIT:          DestroyWindow(hwnd); break;
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;

        case WM_DESTROY:
            KillTimer(hwnd, TIMER_CLOCK);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrev, LPWSTR lpCmd, int nShowCmd) {
    (void)hPrev; (void)lpCmd;
    SetProcessDPIAware();
    srand((unsigned int)GetTickCount64());

    WNDCLASSEXW wc = { sizeof(WNDCLASSEXW) };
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
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
