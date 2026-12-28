#include <windows.h>
#include <psapi.h>
#include <vector>
#include <string>
#include <sstream>
#include <fstream>
#include <iomanip>

#pragma comment(lib, "psapi.lib")

// =========================================================================
// FALL-DEBUG MH2 COMEBACK HUB v2 (FallDebug_MH2_HUD.asi + MH2comeback.ini)
// Gaya UI: Dark Neon Cyberpunk + Floating Toggle & Tab Navigation
// =========================================================================

struct Feature {
    std::string iniKey;
    std::string overrideKey;
    std::string name;
    std::string tag;
    std::string aob;
    std::vector<unsigned char> patchBytes;
    std::vector<unsigned char> origBytes;
    uintptr_t address;
    bool enabled;
    bool found;
};

std::vector<Feature> g_Features = {
    {
        "GodMode", "CustomGodModeAoB",
        "God Mode & No Fall", "COMBAT",
        "D8 66 ?? D9 5E ?? 8B 4E ??",
        { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 },
        {}, 0, true, false
    },
    {
        "UnlimitedAmmo", "CustomAmmoAoB",
        "Unlimited Ammo & No Reload", "WEAPON",
        "FF 4E ?? 8B 46 ?? 85 C0",
        { 0x90, 0x90, 0x90 },
        {}, 0, true, false
    },
    {
        "InfiniteStamina", "CustomStaminaAoB",
        "Infinite Stamina & Breath", "MOVEMENT",
        "D9 9E ?? ?? ?? ?? D9 86 ?? ?? ?? ?? D8 1D",
        { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 },
        {}, 0, true, false
    },
    {
        "OneHitKill", "CustomOneHitAoB",
        "One-Hit Kill Execution", "COMBAT",
        "D9 5F ?? D9 87 ?? ?? ?? ?? D8 1D",
        { 0xD9, 0xEE, 0xD9, 0x5F },
        {}, 0, true, false
    },
    {
        "ShadowInvisibility", "CustomStealthAoB",
        "Shadow Invisibility (Stealth)", "STEALTH",
        "89 86 ?? ?? ?? ?? 8B 4E ?? 85 C9 74",
        { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 },
        {}, 0, true, false
    }
};

bool g_MenuOpen = true;
bool g_EnableLog = true;
bool g_EnableTouch = true;
int g_ScanDelayMs = 3000;
int g_MenuX = 18;
int g_MenuY = 56;
int g_ToggleKey = VK_INSERT;
int g_SelectedIdx = 0;
int g_ActiveTab = 0;
std::string g_LogFileName = "mh2_aob_log.txt";

HFONT g_FontTitle = nullptr;
HFONT g_FontNormal = nullptr;
HFONT g_FontSmall = nullptr;
WNDPROC g_OrigWndProc = nullptr;
HWND g_GameHwnd = nullptr;

std::string GetIniPath() {
    char buf[MAX_PATH] = { 0 };
    GetFullPathNameA("MH2comeback.ini", MAX_PATH, buf, nullptr);
    return std::string(buf);
}

void LoadComebackIni() {
    std::string iniPath = GetIniPath();
    g_MenuOpen = GetPrivateProfileIntA("General", "ShowMenuOnStart", 1, iniPath.c_str()) != 0;
    g_EnableLog = GetPrivateProfileIntA("General", "EnableAutoLog", 1, iniPath.c_str()) != 0;
    g_ScanDelayMs = GetPrivateProfileIntA("General", "ScanDelayMs", 3000, iniPath.c_str());

    char logBuf[128] = { 0 };
    GetPrivateProfileStringA("General", "LogFileName", "mh2_aob_log.txt", logBuf, sizeof(logBuf), iniPath.c_str());
    g_LogFileName = logBuf;

    g_MenuX = GetPrivateProfileIntA("UI", "MenuPosX", 18, iniPath.c_str());
    g_MenuY = GetPrivateProfileIntA("UI", "MenuPosY", 56, iniPath.c_str());
    g_EnableTouch = GetPrivateProfileIntA("UI", "EnableTouchInput", 1, iniPath.c_str()) != 0;
    g_ToggleKey = GetPrivateProfileIntA("UI", "ToggleKey", VK_INSERT, iniPath.c_str());

    bool autoBoot = GetPrivateProfileIntA("General", "AutoActivateOnBoot", 1, iniPath.c_str()) != 0;

    for (auto& feat : g_Features) {
        int val = GetPrivateProfileIntA("Features", feat.iniKey.c_str(), 1, iniPath.c_str());
        feat.enabled = autoBoot && (val != 0);

        char aobBuf[256] = { 0 };
        GetPrivateProfileStringA("AoB_Overrides", feat.overrideKey.c_str(), "", aobBuf, sizeof(aobBuf), iniPath.c_str());
        if (strlen(aobBuf) > 5) {
            feat.aob = aobBuf;
        }
    }
}

void WriteLog(const std::string& msg) {
    if (!g_EnableLog) return;
    std::ofstream logFile(g_LogFileName, std::ios::app);
    if (logFile.is_open()) {
        logFile << msg << std::endl;
    }
}

std::string ToHex(uintptr_t val) {
    std::stringstream ss;
    ss << "0x" << std::uppercase << std::hex << val;
    return ss.str();
}

uintptr_t ScanAoB(const std::string& aobPattern) {
    std::vector<int> bytes;
    std::stringstream ss(aobPattern);
    std::string word;

    while (ss >> word) {
        if (word == "?" || word == "??") {
            bytes.push_back(-1);
        } else {
            bytes.push_back(std::stoi(word, nullptr, 16));
        }
    }

    MODULEINFO modInfo = { 0 };
    HMODULE hMod = GetModuleHandleA(NULL);
    if (!GetModuleInformation(GetCurrentProcess(), hMod, &modInfo, sizeof(MODULEINFO))) {
        return 0;
    }

    uintptr_t base = (uintptr_t)modInfo.lpBaseOfDll;
    uintptr_t size = (uintptr_t)modInfo.SizeOfImage;
    size_t len = bytes.size();

    for (uintptr_t i = 0; i < size - len; i++) {
        bool found = true;
        for (size_t j = 0; j < len; j++) {
            if (bytes[j] != -1 && bytes[j] != *(unsigned char*)(base + i + j)) {
                found = false;
                break;
            }
        }
        if (found) return base + i;
    }
    return 0;
}

bool ApplyMemoryPatch(Feature& feat, bool enable) {
    if (!feat.found || feat.address == 0) return false;
    DWORD oldProtect;
    size_t sz = feat.patchBytes.size();
    if (VirtualProtect((LPVOID)feat.address, sz, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        if (feat.origBytes.empty()) {
            feat.origBytes.resize(sz);
            memcpy(feat.origBytes.data(), (LPVOID)feat.address, sz);
        }
        if (enable) {
            memcpy((LPVOID)feat.address, feat.patchBytes.data(), sz);
        } else {
            memcpy((LPVOID)feat.address, feat.origBytes.data(), sz);
        }
        VirtualProtect((LPVOID)feat.address, sz, oldProtect, &oldProtect);
        feat.enabled = enable;
        return true;
    }
    return false;
}

void DrawRect(HDC hdc, int x, int y, int w, int h, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    RECT r = { x, y, x + w, y + h };
    FillRect(hdc, &r, brush);
    DeleteObject(brush);
}

void DrawBorder(HDC hdc, int x, int y, int w, int h, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, x, y, x + w, y + h);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}

void DrawNeonText(HDC hdc, HFONT font, const std::string& text, int x, int y, COLORREF color) {
    HGDIOBJ oldFont = SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    TextOutA(hdc, x, y, text.c_str(), (int)text.length());
    SelectObject(hdc, oldFont);
}

void RenderFallDebugOverlay(HWND hwnd) {
    HDC hdc = GetDC(hwnd);
    if (!hdc) return;

    if (!g_FontTitle) {
        g_FontTitle = CreateFontA(18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Consolas");
        g_FontNormal = CreateFontA(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Consolas");
        g_FontSmall = CreateFontA(13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Consolas");
    }

    int pillX = g_MenuX;
    int pillY = g_MenuY - 38;
    if (pillY < 8) pillY = 8;

    DrawRect(hdc, pillX, pillY, 185, 30, RGB(12, 16, 24));
    DrawBorder(hdc, pillX, pillY, 185, 30, RGB(0, 255, 170));
    DrawNeonText(hdc, g_FontNormal, g_MenuOpen ? "[FD] HIDE COMEBACK" : "[FD] OPEN COMEBACK", pillX + 8, pillY + 7, RGB(0, 255, 170));

    if (g_MenuOpen) {
        int px = g_MenuX, py = g_MenuY, pw = 350, ph = 310;

        DrawRect(hdc, px, py, pw, ph, RGB(10, 13, 20));
        DrawBorder(hdc, px, py, pw, ph, RGB(0, 255, 170));

        DrawRect(hdc, px + 1, py + 1, pw - 2, 34, RGB(18, 24, 36));
        DrawNeonText(hdc, g_FontTitle, "FALL-DEBUG // MH2 COMEBACK v2", px + 12, py + 9, RGB(0, 255, 170));

        const char* tabs[3] = { "[ ALL MODS ]", "[ COMBAT ]", "[ AOB ADDR ]" };
        for (int t = 0; t < 3; t++) {
            int tx = px + 10 + (t * 112);
            int ty = py + 42;
            bool isTab = (g_ActiveTab == t);
            DrawRect(hdc, tx, ty, 106, 24, isTab ? RGB(0, 85, 65) : RGB(20, 26, 38));
            DrawBorder(hdc, tx, ty, 106, 24, isTab ? RGB(0, 255, 170) : RGB(55, 70, 95));
            DrawNeonText(hdc, g_FontSmall, tabs[t], tx + 10, ty + 5, isTab ? RGB(255, 255, 255) : RGB(150, 170, 195));
        }

        int startY = py + 76;
        for (size_t i = 0; i < g_Features.size(); i++) {
            Feature& f = g_Features[i];
            if (g_ActiveTab == 1 && f.tag != "COMBAT" && f.tag != "STEALTH") continue;

            int itemY = startY + (int)i * 38;
            bool isSel = (g_SelectedIdx == (int)i);

            DrawRect(hdc, px + 10, itemY, pw - 20, 32, isSel ? RGB(24, 34, 52) : RGB(15, 20, 30));
            DrawBorder(hdc, px + 10, itemY, pw - 20, 32, isSel ? RGB(0, 220, 255) : RGB(38, 48, 68));

            std::string label = (isSel ? "> " : "  ") + f.name;
            DrawNeonText(hdc, g_FontNormal, label, px + 16, itemY + 8, RGB(230, 240, 255));

            std::string statusText;
            COLORREF statusCol;
            if (g_ActiveTab == 2) {
                statusText = f.found ? ToHex(f.address) : "SCAN_MISS";
                statusCol = f.found ? RGB(0, 220, 255) : RGB(255, 85, 85);
            } else {
                if (!f.found) {
                    statusText = "[MISS]";
                    statusCol = RGB(255, 85, 85);
                } else if (f.enabled) {
                    statusText = "[ON]";
                    statusCol = RGB(0, 255, 150);
                } else {
                    statusText = "[OFF]";
                    statusCol = RGB(160, 160, 175);
                }
            }
            DrawNeonText(hdc, g_FontNormal, statusText, px + pw - 86, itemY + 8, statusCol);
        }

        DrawRect(hdc, px + 1, py + ph - 32, pw - 2, 31, RGB(16, 21, 32));
        DrawNeonText(hdc, g_FontSmall, "CONFIG: MH2comeback.ini | TAP / INS", px + 12, py + ph - 23, RGB(130, 155, 180));
    }

    ReleaseDC(hwnd, hdc);
}

LRESULT CALLBACK HookedWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (g_EnableTouch && uMsg == WM_LBUTTONDOWN) {
        int mx = LOWORD(lParam);
        int my = HIWORD(lParam);

        int pillX = g_MenuX;
        int pillY = g_MenuY - 38;
        if (pillY < 8) pillY = 8;

        if (mx >= pillX && mx <= pillX + 185 && my >= pillY && my <= pillY + 30) {
            g_MenuOpen = !g_MenuOpen;
            return 0;
        }

        if (g_MenuOpen) {
            int px = g_MenuX, py = g_MenuY;
            for (int t = 0; t < 3; t++) {
                int tx = px + 10 + (t * 112);
                int ty = py + 42;
                if (mx >= tx && mx <= tx + 106 && my >= ty && my <= ty + 24) {
                    g_ActiveTab = t;
                    return 0;
                }
            }

            int startY = py + 76;
            for (size_t i = 0; i < g_Features.size(); i++) {
                int itemY = startY + (int)i * 38;
                if (mx >= px + 10 && mx <= px + 340 && my >= itemY && my <= itemY + 32) {
                    g_SelectedIdx = (int)i;
                    ApplyMemoryPatch(g_Features[i], !g_Features[i].enabled);
                    return 0;
                }
            }
        }
    }
    return CallWindowProcA(g_OrigWndProc, hwnd, uMsg, wParam, lParam);
}

DWORD WINAPI MainThread(LPVOID lpParam) {
    LoadComebackIni();

    if (g_EnableLog) {
        std::ofstream clearLog(g_LogFileName, std::ios::trunc);
        clearLog.close();
    }

    WriteLog("[FALL-DEBUG MH2 COMEBACK] Membaca MH2comeback.ini & memulai AoB Scanner...");
    Sleep(g_ScanDelayMs);

    for (auto& feat : g_Features) {
        uintptr_t addr = ScanAoB(feat.aob);
        if (addr != 0) {
            feat.address = addr;
            feat.found = true;
            if (feat.enabled) {
                ApplyMemoryPatch(feat, true);
            }
            WriteLog("[OK] " + feat.name + " -> " + ToHex(addr) + (feat.enabled ? " (AUTO-ON)" : " (READY-OFF)"));
        } else {
            feat.found = false;
            feat.enabled = false;
            WriteLog("[MISS] " + feat.name + " (AoB tidak cocok)");
        }
    }

    while (!g_GameHwnd) {
        g_GameHwnd = FindWindowA(NULL, "Manhunt 2");
        if (!g_GameHwnd) g_GameHwnd = GetForegroundWindow();
        Sleep(500);
    }

    if (g_GameHwnd) {
        g_OrigWndProc = (WNDPROC)SetWindowLongPtrA(g_GameHwnd, GWLP_WNDPROC, (LONG_PTR)HookedWndProc);
    }

    while (true) {
        if (GetAsyncKeyState(g_ToggleKey) & 1) {
            g_MenuOpen = !g_MenuOpen;
        }
        if (g_MenuOpen) {
            if (GetAsyncKeyState(VK_UP) & 1) {
                g_SelectedIdx = (g_SelectedIdx - 1 + (int)g_Features.size()) % (int)g_Features.size();
            }
            if (GetAsyncKeyState(VK_DOWN) & 1) {
                g_SelectedIdx = (g_SelectedIdx + 1) % (int)g_Features.size();
            }
            if (GetAsyncKeyState(VK_RETURN) & 1) {
                ApplyMemoryPatch(g_Features[g_SelectedIdx], !g_Features[g_SelectedIdx].enabled);
            }
        }

        if (g_GameHwnd && IsWindow(g_GameHwnd)) {
            RenderFallDebugOverlay(g_GameHwnd);
        }
        Sleep(30);
    }

    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        CreateThread(nullptr, 0, MainThread, hModule, 0, nullptr);
    }
    return TRUE;
}
