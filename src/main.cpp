#include <windows.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <string.h>
#include <wctype.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "config.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "urlmon.lib")

static const wchar_t* ROCKSTAR_INSTALLER_NAME = L"RockstarLauncher_installer.exe";

enum GamePlatform {
    GAME_UNKNOWN = 0,
    GAME_STEAM,
    GAME_EPIC,
    GAME_ROCKSTAR
};

struct GameInstall {
    GamePlatform platform = GAME_UNKNOWN;
    std::wstring dir;
    std::wstring exe;
};

static std::wstring toWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    return w;
}

static std::string toNarrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr);
    return s;
}

static std::wstring toLowerW(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

static bool fileExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static unsigned long long fileSize(const std::wstring& p) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fad)) return 0;
    ULARGE_INTEGER li;
    li.LowPart = fad.nFileSizeLow;
    li.HighPart = fad.nFileSizeHigh;
    return li.QuadPart;
}

static std::wstring knownFolder(int csidl) {
    wchar_t buf[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, csidl, nullptr, 0, buf))) return buf;
    return L"";
}

// Log de debug: %LOCALAPPDATA%\FiveMLauncher\launcher.log
static void logLine(const std::string& msg) {
    std::wstring dir = knownFolder(CSIDL_LOCAL_APPDATA);
    if (dir.empty()) return;
    dir += L"\\FiveMLauncher";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring path = dir + L"\\launcher.log";
    if (fileSize(path) > 512 * 1024) DeleteFileW(path.c_str());

    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    char head[64];
    int n = sprintf_s(head, sizeof(head), "[%04d-%02d-%02d %02d:%02d:%02d] ",
                      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    DWORD written = 0;
    if (n > 0) WriteFile(h, head, (DWORD)n, &written, nullptr);
    WriteFile(h, msg.data(), (DWORD)msg.size(), &written, nullptr);
    WriteFile(h, "\r\n", 2, &written, nullptr);
    CloseHandle(h);
}

static std::wstring normalizePath(std::wstring p) {
    while (!p.empty() && (p.front() == L'"' || p.front() == L' ' || p.front() == L'\t')) p.erase(p.begin());
    while (!p.empty() && (p.back() == L'"' || p.back() == L' ' || p.back() == L'\t' ||
                          p.back() == L'\r' || p.back() == L'\n')) p.pop_back();
    for (auto& c : p) if (c == L'/') c = L'\\';
    while (p.size() > 1 && p.back() == L'\\') p.pop_back();
    return p;
}

static std::wstring dirName(const std::wstring& p) {
    size_t pos = p.find_last_of(L'\\');
    return (pos == std::wstring::npos) ? p : p.substr(0, pos);
}

static bool endsWithNoCase(const std::wstring& s, const wchar_t* suffix) {
    size_t n = wcslen(suffix);
    if (s.size() < n) return false;
    return _wcsicmp(s.c_str() + s.size() - n, suffix) == 0;
}

static std::string readFileText(const std::wstring& path) {
    std::string out;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    char buf[8192];
    DWORD n = 0;
    while (ReadFile(h, buf, sizeof(buf), &n, nullptr) && n > 0) out.append(buf, n);
    CloseHandle(h);
    return out;
}

static std::wstring readRegString(HKEY root, const wchar_t* subkey, const wchar_t* value) {
    HKEY h;
    wchar_t buf[2048];
    DWORD sz = sizeof(buf);
    DWORD type = 0;
    std::wstring out;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &h) == ERROR_SUCCESS) {
        if (RegQueryValueExW(h, value, nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ)) {
            out = buf;
        }
        RegCloseKey(h);
    }
    return out;
}

static bool isProcessRunning(const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, name) == 0) { found = true; break; }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

static void killProcessByName(const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, name) == 0) {
                HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                if (h) {
                    TerminateProcess(h, 0);
                    CloseHandle(h);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

// Cua so trang RockstarLauncher_installer.exe con sot tu lan truoc
static void killStrayInstallers() {
    killProcessByName(ROCKSTAR_INSTALLER_NAME);
    killProcessByName(L"Rockstar-Games-Launcher.exe");
}

static std::wstring findRockstar() {
    std::vector<std::wstring> candidates;
    std::wstring pf = knownFolder(CSIDL_PROGRAM_FILES);
    std::wstring pf86 = knownFolder(CSIDL_PROGRAM_FILESX86);
    if (!pf.empty()) candidates.push_back(pf + L"\\Rockstar Games\\Launcher\\Launcher.exe");
    if (!pf86.empty()) candidates.push_back(pf86 + L"\\Rockstar Games\\Launcher\\Launcher.exe");
    candidates.push_back(L"C:\\Program Files\\Rockstar Games\\Launcher\\Launcher.exe");
    candidates.push_back(L"C:\\Program Files (x86)\\Rockstar Games\\Launcher\\Launcher.exe");

    for (auto& c : candidates) if (fileExists(c)) return c;

    const wchar_t* keys[] = {
        L"SOFTWARE\\Rockstar Games\\Launcher",
        L"SOFTWARE\\WOW6432Node\\Rockstar Games\\Launcher"
    };
    for (auto key : keys) {
        HKEY hKey;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            wchar_t buf[MAX_PATH];
            DWORD sz = sizeof(buf);
            DWORD type = 0;
            if (RegQueryValueExW(hKey, L"InstallFolder", nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS &&
                (type == REG_SZ || type == REG_EXPAND_SZ)) {
                std::wstring p = std::wstring(buf) + L"\\Launcher.exe";
                if (fileExists(p)) { RegCloseKey(hKey); return p; }
            }
            RegCloseKey(hKey);
        }
    }
    return L"";
}

static std::wstring findFiveM() {
    std::vector<std::wstring> candidates;
    std::wstring pf = knownFolder(CSIDL_PROGRAM_FILES);
    std::wstring pf86 = knownFolder(CSIDL_PROGRAM_FILESX86);
    if (!pf.empty()) candidates.push_back(pf + L"\\FiveM\\FiveM.exe");
    if (!pf86.empty()) candidates.push_back(pf86 + L"\\FiveM\\FiveM.exe");
    candidates.push_back(L"C:\\Program Files\\FiveM\\FiveM.exe");
    candidates.push_back(L"C:\\Program Files (x86)\\FiveM\\FiveM.exe");

    std::wstring appdata = knownFolder(CSIDL_LOCAL_APPDATA);
    if (!appdata.empty()) candidates.push_back(appdata + L"\\FiveM\\FiveM.exe");

    for (wchar_t d = L'C'; d <= L'Z'; ++d) {
        std::wstring base = std::wstring(1, d) + L":\\";
        if (GetDriveTypeW(base.c_str()) != DRIVE_FIXED) continue;
        candidates.push_back(base + L"FiveM\\FiveM.exe");
        candidates.push_back(base + L"Game Online\\FiveM\\FiveM.exe");
        candidates.push_back(base + L"Games\\FiveM\\FiveM.exe");
        candidates.push_back(base + L"Game\\FiveM\\FiveM.exe");
    }

    for (auto& c : candidates) if (fileExists(c)) return c;
    return L"";
}

static bool downloadFile(const std::wstring& url, const std::wstring& dest) {
    DeleteFileW(dest.c_str());
    HRESULT hr = URLDownloadToFileW(nullptr, url.c_str(), dest.c_str(), 0, nullptr);
    return SUCCEEDED(hr) && fileExists(dest);
}

static bool waitForRockstar(int seconds) {
    for (int i = 0; i < seconds; ++i) {
        if (!findRockstar().empty()) return true;
        Sleep(1000);
    }
    return !findRockstar().empty();
}

// Chi cai Rockstar, KHONG chay, KHONG kill -> khong mat session, khong hien form login
static bool runRockstarInstallerSilent(const std::wstring& installer) {
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"runas"; // can admin de ghi vao Program Files (UAC 1 lan)
    sei.lpFile = installer.c_str();
    sei.lpParameters = L"/s /f";
    sei.nShow = SW_HIDE;

    BOOL ok = ShellExecuteExW(&sei);
    if (!ok) {
        if (GetLastError() == ERROR_CANCELLED) return false;
        sei.lpVerb = L"open";
        ok = ShellExecuteExW(&sei);
    }
    if (!ok) return false;

    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 10 * 60 * 1000);
        CloseHandle(sei.hProcess);
    }
    return waitForRockstar(120);
}

static bool ensureRockstar() {
    if (!findRockstar().empty()) return true;

    killStrayInstallers();
    Sleep(500);

    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring installer = std::wstring(tmp) + ROCKSTAR_INSTALLER_NAME;

    if (fileSize(installer) < 50ull * 1024 * 1024) {
        if (!downloadFile(toWide(ROCKSTAR_DOWNLOAD_URL), installer)) return false;
    }
    if (fileSize(installer) < 50ull * 1024 * 1024) return false;

    bool ok = runRockstarInstallerSilent(installer);
    if (ok) DeleteFileW(installer.c_str());
    return ok;
}

// ---------- Steam / Epic / Rockstar game detection ----------

static std::wstring findSteamRoot() {
    std::wstring p = readRegString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    if (p.empty()) p = readRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath");
    if (p.empty()) p = readRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath");
    p = normalizePath(p);
    if (!p.empty() && fileExists(p + L"\\steam.exe")) return p;

    const wchar_t* defaults[] = {
        L"C:\\Program Files (x86)\\Steam",
        L"C:\\Program Files\\Steam"
    };
    for (auto d : defaults) {
        if (fileExists(std::wstring(d) + L"\\steam.exe")) return d;
    }
    return p;
}

static void addUniquePath(std::vector<std::wstring>& v, const std::wstring& p) {
    if (p.empty()) return;
    for (auto& x : v) if (_wcsicmp(x.c_str(), p.c_str()) == 0) return;
    v.push_back(p);
}

static std::vector<std::wstring> getSteamLibraries(const std::wstring& root) {
    std::vector<std::wstring> libs;
    if (root.empty()) return libs;
    addUniquePath(libs, root);

    std::string text = readFileText(root + L"\\steamapps\\libraryfolders.vdf");
    size_t pos = 0;
    while ((pos = text.find("\"path\"", pos)) != std::string::npos) {
        size_t q1 = text.find('"', pos + 6);
        if (q1 == std::string::npos) break;
        size_t q2 = text.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        std::string raw = text.substr(q1 + 1, q2 - q1 - 1);
        std::string unescaped;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == '\\') {
                unescaped += '\\';
                ++i;
            } else {
                unescaped += raw[i];
            }
        }
        addUniquePath(libs, normalizePath(toWide(unescaped)));
        pos = q2 + 1;
    }
    return libs;
}

static bool findGtaVSteam(std::wstring& outDir) {
    std::wstring root = findSteamRoot();
    for (auto& lib : getSteamLibraries(root)) {
        std::wstring dir = lib + L"\\steamapps\\common\\Grand Theft Auto V";
        if (fileExists(dir + L"\\GTA5.exe")) {
            outDir = dir;
            return true;
        }
    }
    return false;
}

static bool findGtaVEpic(std::wstring& outDir) {
    std::wstring pf = knownFolder(CSIDL_PROGRAM_FILES);
    std::vector<std::wstring> dirs;
    if (!pf.empty()) {
        dirs.push_back(pf + L"\\Epic Games\\GTAV");
        dirs.push_back(pf + L"\\Epic Games\\Grand Theft Auto V");
    }
    dirs.push_back(L"C:\\Program Files\\Epic Games\\GTAV");
    for (auto& d : dirs) {
        if (fileExists(d + L"\\GTA5.exe")) { outDir = d; return true; }
    }

    std::wstring pd = knownFolder(CSIDL_COMMON_APPDATA);
    if (pd.empty()) return false;
    std::string text = readFileText(pd + L"\\Epic\\UnrealEngineLauncher\\LauncherInstalled.dat");
    size_t pos = 0;
    while ((pos = text.find("\"InstallLocation\"", pos)) != std::string::npos) {
        size_t q1 = text.find('"', pos + 17);
        if (q1 == std::string::npos) break;
        size_t q2 = text.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        std::string raw = text.substr(q1 + 1, q2 - q1 - 1);
        std::string unescaped;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == '\\') {
                unescaped += '\\';
                ++i;
            } else {
                unescaped += raw[i];
            }
        }
        std::wstring dir = normalizePath(toWide(unescaped));
        if (fileExists(dir + L"\\GTA5.exe")) { outDir = dir; return true; }
        if (fileExists(dir + L"\\GTAV\\GTA5.exe")) { outDir = dir + L"\\GTAV"; return true; }
        pos = q2 + 1;
    }
    return false;
}

static bool findGtaVRockstar(std::wstring& outDir) {
    const wchar_t* keys[] = {
        L"SOFTWARE\\WOW6432Node\\Rockstar Games\\Grand Theft Auto V",
        L"SOFTWARE\\Rockstar Games\\Grand Theft Auto V"
    };
    for (auto key : keys) {
        std::wstring d = normalizePath(readRegString(HKEY_LOCAL_MACHINE, key, L"InstallFolder"));
        if (!d.empty() && fileExists(d + L"\\GTA5.exe")) { outDir = d; return true; }
    }
    std::wstring d = normalizePath(readRegString(HKEY_CURRENT_USER, L"Software\\Rockstar Games\\Grand Theft Auto V", L"InstallFolder"));
    if (!d.empty() && fileExists(d + L"\\GTA5.exe")) { outDir = d; return true; }

    const wchar_t* defaults[] = {
        L"C:\\Program Files\\Rockstar Games\\Grand Theft Auto V",
        L"C:\\Program Files (x86)\\Rockstar Games\\Grand Theft Auto V"
    };
    for (auto p : defaults) {
        if (fileExists(std::wstring(p) + L"\\GTA5.exe")) { outDir = p; return true; }
    }
    return false;
}

static std::wstring fiveMIniPath() {
    std::wstring appdata = knownFolder(CSIDL_LOCAL_APPDATA);
    if (appdata.empty()) return L"";
    return appdata + L"\\FiveM\\FiveM.app\\CitizenFX.ini";
}

static std::wstring readFiveMGamePath() {
    std::wstring ini = fiveMIniPath();
    if (ini.empty()) return L"";
    wchar_t buf[2048];
    GetPrivateProfileStringW(L"Game", L"IVPath", L"", buf, 2048, ini.c_str());
    std::wstring p = normalizePath(buf);
    if (endsWithNoCase(p, L".exe")) p = dirName(p);
    return p;
}

static GamePlatform classifyGameDir(const std::wstring& dir) {
    std::wstring s = toLowerW(dir);
    if (s.find(L"\\steamapps\\") != std::wstring::npos) return GAME_STEAM;
    if (s.find(L"\\epic games\\") != std::wstring::npos) return GAME_EPIC;
    if (s.find(L"\\rockstar games\\") != std::wstring::npos) return GAME_ROCKSTAR;
    return GAME_UNKNOWN;
}

static GameInstall findGtaV() {
    GameInstall g;
    std::wstring dir;

    // Uu tien ban Steam/Epic that su co tren may, ke ca khi CitizenFX.ini cu dang tro Rockstar
    if (findGtaVSteam(dir)) {
        g.platform = GAME_STEAM;
        g.dir = dir;
        g.exe = dir + L"\\GTA5.exe";
        return g;
    }
    if (findGtaVEpic(dir)) {
        g.platform = GAME_EPIC;
        g.dir = dir;
        g.exe = dir + L"\\GTA5.exe";
        return g;
    }

    std::wstring cfg = readFiveMGamePath();
    if (!cfg.empty() && fileExists(cfg + L"\\GTA5.exe")) {
        g.platform = classifyGameDir(cfg);
        g.dir = cfg;
        g.exe = cfg + L"\\GTA5.exe";
        return g;
    }

    if (findGtaVRockstar(dir)) {
        g.platform = GAME_ROCKSTAR;
        g.dir = dir;
        g.exe = dir + L"\\GTA5.exe";
    }
    return g;
}

// Ep FiveM dung dung ban Steam neu may co ban Steam (tranh fallback sang Rockstar)
static void configureFiveMGamePath(const std::wstring& gameDir) {
    if (gameDir.empty()) return;
    std::wstring ini = fiveMIniPath();
    if (ini.empty()) return;
    std::wstring appDir = dirName(ini);
    DWORD attr = GetFileAttributesW(appDir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return;

    wchar_t cur[2048];
    GetPrivateProfileStringW(L"Game", L"IVPath", L"", cur, 2048, ini.c_str());
    std::wstring curDir = normalizePath(cur);
    if (!curDir.empty() && fileExists(curDir + L"\\GTA5.exe")) {
        if (classifyGameDir(curDir) == GAME_STEAM) return;
        if (classifyGameDir(gameDir) != GAME_STEAM) return;
    }
    WritePrivateProfileStringW(L"Game", L"IVPath", gameDir.c_str(), ini.c_str());
}

static void startSteamIfNeeded() {
    std::wstring root = findSteamRoot();
    if (root.empty()) return;
    std::wstring steamExe = root + L"\\steam.exe";
    if (!fileExists(steamExe)) return;
    if (isProcessRunning(L"steam.exe")) return;

    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"open";
    sei.lpFile = steamExe.c_str();
    sei.lpParameters = L"-silent";
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&sei);

    for (int i = 0; i < 20; ++i) {
        Sleep(500);
        if (isProcessRunning(L"steam.exe")) break;
    }
    Sleep(2000);
}

static bool steamLoggedIn() {
    HKEY h;
    DWORD v = 0, sz = sizeof(v), type = 0;
    bool in = false;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", 0, KEY_READ, &h) == ERROR_SUCCESS) {
        if (RegQueryValueExW(h, L"ActiveUser", nullptr, &type, (LPBYTE)&v, &sz) == ERROR_SUCCESS && type == REG_DWORD) {
            in = v != 0;
        }
        RegCloseKey(h);
    }
    return in;
}

static void startEpicIfNeeded() {
    if (isProcessRunning(L"EpicGamesLauncher.exe")) return;

    const wchar_t* paths[] = {
        L"C:\\Program Files (x86)\\Epic Games\\Launcher\\Portal\\Binaries\\Win32\\EpicGamesLauncher.exe",
        L"C:\\Program Files\\Epic Games\\Launcher\\Portal\\Binaries\\Win32\\EpicGamesLauncher.exe"
    };
    std::wstring exe;
    for (auto p : paths) {
        if (fileExists(p)) { exe = p; break; }
    }
    if (exe.empty()) return;

    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"open";
    sei.lpFile = exe.c_str();
    sei.lpParameters = L"-silent";
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&sei);

    for (int i = 0; i < 20; ++i) {
        Sleep(500);
        if (isProcessRunning(L"EpicGamesLauncher.exe")) break;
    }
}

static const char* platformName(GamePlatform p) {
    switch (p) {
        case GAME_STEAM: return "steam";
        case GAME_EPIC: return "epic";
        case GAME_ROCKSTAR: return "rockstar";
        default: return "unknown";
    }
}

// Copy log khoi dong cua FiveM ra de doc loi dang nhap
static void captureFiveMLog() {
    std::wstring logs = knownFolder(CSIDL_LOCAL_APPDATA);
    if (logs.empty()) return;
    logs += L"\\FiveM\\FiveM.app\\logs";

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW((logs + L"\\CitizenFX_log_*.log").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        logLine("fivem log: not found");
        return;
    }

    std::wstring newest;
    ULARGE_INTEGER best;
    best.QuadPart = 0;
    do {
        ULARGE_INTEGER t;
        t.LowPart = fd.ftLastWriteTime.dwLowDateTime;
        t.HighPart = fd.ftLastWriteTime.dwHighDateTime;
        if (t.QuadPart > best.QuadPart) {
            best = t;
            newest = fd.cFileName;
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    if (newest.empty()) return;

    std::wstring src = logs + L"\\" + newest;
    std::wstring dstDir = knownFolder(CSIDL_LOCAL_APPDATA) + L"\\FiveMLauncher";
    CreateDirectoryW(dstDir.c_str(), nullptr);
    std::wstring dst = dstDir + L"\\fivem_last.log";
    if (CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
        logLine("fivem log copied: " + toNarrow(src));
    }
}

static bool launchFiveM(const std::wstring& exe, const std::string& server) {
    std::wstring dir = dirName(exe);
    std::wstring params = L"+connect " + toWide(server);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    std::wstring cmd = L"\"" + exe + L"\" " + params;

    BOOL ok = CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr,
                             dir.c_str(), &si, &pi);
    if (!ok) return false;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::string server = SERVER_ADDRESS;
    if (argc > 1 && argv) server = toNarrow(argv[1]);
    if (argv) LocalFree(argv);

    logLine("=== launcher start ===");
    logLine("server=" + server);
    logLine(std::string("rockstar_running_at_start=") + (isProcessRunning(L"Launcher.exe") ? "yes" : "no"));

    // Don dep installer Rockstar cua lan chay truoc (neu con cua so trang)
    killStrayInstallers();

    GameInstall game = findGtaV();
    logLine(std::string("game platform=") + platformName(game.platform) + " dir=" + toNarrow(game.dir) +
            " exists=" + ((!game.dir.empty() && fileExists(game.dir + L"\\GTA5.exe")) ? "yes" : "no"));

    if (game.platform == GAME_STEAM) {
        logLine(std::string("steam_running=") + (isProcessRunning(L"steam.exe") ? "yes" : "no") +
                " steam_logged_in=" + (steamLoggedIn() ? "yes" : "no"));
        startSteamIfNeeded();
        configureFiveMGamePath(game.dir);
        logLine("fivem_ivpath=" + toNarrow(readFiveMGamePath()));
    } else if (game.platform == GAME_EPIC) {
        startEpicIfNeeded();
    }

    // Rockstar chi cai silent neu thieu; KHONG chay, KHONG kill -> khong mat session
    if (findRockstar().empty()) {
        logLine("rockstar missing -> silent install");
        ensureRockstar();
        logLine(std::string("rockstar installed=") + (!findRockstar().empty() ? "yes" : "no"));
    } else {
        logLine("rockstar installed");
    }

    std::wstring exe = findFiveM();
    logLine("fivem=" + toNarrow(exe));
    if (!exe.empty()) {
        bool ok = launchFiveM(exe, server);
        logLine(std::string("launch_fivem=") + (ok ? "ok" : "failed"));
        if (ok) {
            // Cho FiveM khoi dong roi chup log cua no + trang thai Rockstar
            Sleep(15000);
            logLine(std::string("after_15s rockstar_running=") + (isProcessRunning(L"Launcher.exe") ? "yes" : "no") +
                    " fivem_running=" + (isProcessRunning(L"FiveM.exe") ? "yes" : "no"));
            captureFiveMLog();
            return 0;
        }
        return 3;
    }

    // FiveM chua co: tai bootstrapper va chay (no tu cai client)
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring installer = std::wstring(tmp) + L"FiveM_installer.exe";
    if (fileSize(installer) < 1024 * 1024) {
        if (!downloadFile(toWide(FIVEM_DOWNLOAD_URL), installer)) {
            logLine("fivem installer download failed");
            return 2;
        }
    }
    if (!fileExists(installer)) {
        logLine("fivem installer missing");
        return 2;
    }

    logLine("running fivem bootstrapper");
    std::wstring params = L"+connect " + toWide(server);
    ShellExecuteW(nullptr, L"open", installer.c_str(), params.c_str(), nullptr, SW_SHOWNORMAL);
    return 0;
}
