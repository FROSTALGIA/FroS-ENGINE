#pragma once
#ifdef _WIN32
#include <Windows.h>
#include <string>
#include <algorithm>
#include <cstdio>

class SplashScreen {
public:
    static void Show(int w = 640, int h = 300) {
        if (g_hwnd) return;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = WndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(23, 28, 31));
        wc.lpszClassName = L"FroSSplashClass";
        RegisterClassExW(&wc);

        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        int x = (sw - w) / 2;
        int y = (sh - h) / 2;

        g_hwnd = CreateWindowExW(WS_EX_TOPMOST, L"FroSSplashClass", L"FroS Engine",
            WS_POPUP | WS_VISIBLE, x, y, w, h, nullptr, nullptr, wc.hInstance, nullptr);
        g_startTick = GetTickCount64();
        ShowWindow(g_hwnd, SW_SHOW);
        UpdateWindow(g_hwnd);
        Pump();
    }

    static void SetProgress(float p, const wchar_t* status = nullptr) {
        g_progress = std::clamp(p, 0.0f, 1.0f);
        if (status) g_status = status;
        if (g_hwnd) {
            InvalidateRect(g_hwnd, nullptr, FALSE);
            UpdateWindow(g_hwnd);
        }
        Pump();
    }

    static void Pump() {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    static void EnsureVisibleFor(int ms) {
        if (!g_hwnd) return;
        while ((int)(GetTickCount64() - g_startTick) < ms) {
            Pump();
            Sleep(10);
        }
    }

    static void Close() {
        if (g_hwnd) {
            DestroyWindow(g_hwnd);
            g_hwnd = nullptr;
            Pump();
        }
    }

private:
    static HWND g_hwnd;
    static ULONGLONG g_startTick;
    static float g_progress;
    static std::wstring g_status;

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_PAINT) {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            int w = rc.right, h = rc.bottom;

            HBRUSH bg = CreateSolidBrush(RGB(23, 28, 31));
            FillRect(hdc, &rc, bg);
            DeleteObject(bg);

            HPEN border = CreatePen(PS_SOLID, 1, RGB(40, 48, 52));
            HGDIOBJ oldPen = SelectObject(hdc, border);
            HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, 0, 0, w, h);
            SelectObject(hdc, oldPen); SelectObject(hdc, oldBrush);
            DeleteObject(border);

            SetBkMode(hdc, TRANSPARENT);

            HFONT titleFont = CreateFontW(40, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            HFONT smallFont = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

            HGDIOBJ oldFont = SelectObject(hdc, titleFont);
            SetTextColor(hdc, RGB(63, 140, 135));
            RECT trc = { 0, h / 5, w, h / 2 };
            DrawTextW(hdc, L"FroS:ENGINE", -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            // Progress bar
            int barX = 20, barY = h - 66, barW = w - 40, barH = 14;
            RECT track = { barX, barY, barX + barW, barY + barH };
            HBRUSH trackBrush = CreateSolidBrush(RGB(12, 16, 18));
            FillRect(hdc, &track, trackBrush);
            DeleteObject(trackBrush);

            int fillW = (int)((barW - 4) * g_progress);
            if (fillW > 0) {
                RECT fill = { barX + 2, barY + 2, barX + 2 + fillW, barY + barH - 2 };
                HBRUSH fillBrush = CreateSolidBrush(RGB(63, 140, 135));
                FillRect(hdc, &fill, fillBrush);
                DeleteObject(fillBrush);
            }
            HPEN barPen = CreatePen(PS_SOLID, 1, RGB(45, 58, 62));
            oldPen = SelectObject(hdc, barPen);
            oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, barX, barY, barX + barW, barY + barH);
            SelectObject(hdc, oldPen); SelectObject(hdc, oldBrush);
            DeleteObject(barPen);

            SelectObject(hdc, smallFont);
            SetTextColor(hdc, RGB(200, 210, 215));
            RECT lrc = { 20, h - 44, w / 2 + 100, h - 16 };
            DrawTextW(hdc, g_status.c_str(), -1, &lrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            RECT rrc = { w / 2, h - 44, w - 20, h - 16 };
            DrawTextW(hdc, L"FroS:ENGINE 0.1.1.1-beta", -1, &rrc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, oldFont);
            DeleteObject(titleFont);
            DeleteObject(smallFont);
            EndPaint(hwnd, &ps);
            return 0;
        }
        if (msg == WM_DESTROY) return 0;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

inline HWND SplashScreen::g_hwnd = nullptr;
inline ULONGLONG SplashScreen::g_startTick = 0;
inline float SplashScreen::g_progress = 0.0f;
inline std::wstring SplashScreen::g_status = L"Starting...";
#else
class SplashScreen {
public:
    static void Show(int = 640, int = 300) {}
    static void SetProgress(float, const wchar_t* = nullptr) {}
    static void Pump() {}
    static void EnsureVisibleFor(int) {}
    static void Close() {}
};
#endif