#include <windows.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <string.h>
#include <string>
#include <vector>
#include "config.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "urlmon.lib")

static const wchar_t* ROCKSTAR_INSTALLER_NAME = L"RockstarLauncher_installer.exe";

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

static std::wstring findRockstar() {
    std::vector<std::wstring> candidates;
    std::wstring pf = knownFolder(CSIDL_PROGRAM_FILES);
    std::wstring pf86 = knownFolder(CSIDL_PROGRAM_FILESX86);
    if (!pf.empty()) candidates.push_back(pf + L"\\Rockstar Games\\Launcher\\Launcher.exe");
    if (!pf86.empty()) candidates.push_back(pf86 + L"\\Rockstar Games\\Launcher\\Launcher.exe");
    candidates.push_back(L"C:\\Program Files\\Rockstar Games\\Launcher\\Launcher.exe");
    candidates.push_back(L"C:\\Program Files (x86)\\Rockstar Games\\Launcher\\Launcher.exe");

    for (auto& c : candidates) {
        if (fileExists(c)) return c;
    }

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

    for (auto& c : candidates) {
        if (fileExists(c)) return c;
    }
    return L"";
}

static bool downloadFile(const std::wstring& url, const std::wstring& dest) {
    DeleteFileW(dest.c_str());
    HRESULT hr = URLDownloadToFileW(nullptr, url.c_str(), dest.c_str(), 0, nullptr);
    return SUCCEEDED(hr) && fileExists(dest);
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

// Doi installer cu (cua so trang treo tu lan truoc) truoc khi cai lai
static void killStrayInstallers() {
    killProcessByName(ROCKSTAR_INSTALLER_NAME);
    killProcessByName(L"Rockstar-Games-Launcher.exe");
}

static bool waitForRockstar(int seconds) {
    for (int i = 0; i < seconds; ++i) {
        if (!findRockstar().empty()) return true;
        Sleep(1000);
    }
    return !findRockstar().empty();
}

// Cach Rockstar ho tro: /s /f = silent + force. Khong hien cua so installer.
static bool runRockstarInstallerSilent(const std::wstring& installer) {
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"runas"; // can quyen admin de ghi vao Program Files (UAC hien 1 lan)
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

    // Cache installer (108MB) neu da tai du
    if (fileSize(installer) < 50ull * 1024 * 1024) {
        if (!downloadFile(toWide(ROCKSTAR_DOWNLOAD_URL), installer)) return false;
    }
    if (fileSize(installer) < 50ull * 1024 * 1024) return false;

    bool ok = runRockstarInstallerSilent(installer);
    if (ok) DeleteFileW(installer.c_str());
    return ok;
}

static bool isRockstarLauncherProcess(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    wchar_t path[MAX_PATH];
    DWORD sz = MAX_PATH;
    BOOL ok = QueryFullProcessImageNameW(h, 0, path, &sz);
    CloseHandle(h);
    if (!ok) return false;

    std::wstring p = path;
    if (p.find(L"\\Rockstar Games\\") == std::wstring::npos) return false;
    size_t pos = p.find_last_of(L'\\');
    std::wstring name = (pos == std::wstring::npos) ? p : p.substr(pos + 1);
    return _wcsicmp(name.c_str(), L"Launcher.exe") == 0 ||
           _wcsicmp(name.c_str(), L"LauncherPatcher.exe") == 0;
}

static BOOL CALLBACK hideRockstarWindow(HWND hwnd, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    bool hide = isRockstarLauncherProcess(pid);
    if (!hide) {
        wchar_t title[256];
        if (GetWindowTextW(hwnd, title, 256) > 0) {
            if (wcsstr(title, L"Rockstar Games") || wcsstr(title, L"Social Club")) hide = true;
        }
    }
    if (hide) ShowWindow(hwnd, SW_HIDE);
    return TRUE;
}

static void killRockstarLaunchers() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (isRockstarLauncherProcess(pe.th32ProcessID)) {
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

// Chay launcher 1 lan de khoi tao, an hoan toan (ca process con do patcher tao ra), roi tat
static void runRockstarOnce() {
    std::wstring rs = findRockstar();
    if (rs.empty()) return;

    std::wstring dir = rs.substr(0, rs.find_last_of(L"\\"));
    std::wstring cmd = L"\"" + rs + L"\"";
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcessW(rs.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr,
                        dir.c_str(), &si, &pi)) {
        return;
    }
    CloseHandle(pi.hThread);

    // Rockstar tao process moi qua LauncherPatcher -> phai an/tat TAT CA, khong chi PID con
    // 50ms/lan de cua so khong kip hien ra man hinh
    for (int i = 0; i < 240; ++i) {
        Sleep(50);
        EnumWindows(hideRockstarWindow, 0);
    }

    killRockstarLaunchers();
    WaitForSingleObject(pi.hProcess, 2000);
    TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hProcess);
}

static bool launchFiveM(const std::wstring& exe, const std::string& server) {
    std::wstring dir = exe.substr(0, exe.find_last_of(L"\\"));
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

    // 1. Rockstar: chi cai neu thieu, cai silent /s /f (khong co cua so trang)
    bool hadRockstar = !findRockstar().empty();
    if (!hadRockstar) {
        if (ensureRockstar()) {
            runRockstarOnce(); // khoi tao 1 lan, an hoan toan
        }
    }

    // 2. FiveM: da co thi launch thang +connect
    std::wstring exe = findFiveM();
    if (!exe.empty()) {
        if (launchFiveM(exe, server)) return 0;
        return 3;
    }

    // 3. FiveM chua co: tai bootstrapper va chay (no tu cai client)
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring installer = std::wstring(tmp) + L"FiveM_installer.exe";
    if (fileSize(installer) < 1024 * 1024) {
        if (!downloadFile(toWide(FIVEM_DOWNLOAD_URL), installer)) return 2;
    }
    if (!fileExists(installer)) return 2;

    std::wstring params = L"+connect " + toWide(server);
    ShellExecuteW(nullptr, L"open", installer.c_str(), params.c_str(), nullptr, SW_SHOWNORMAL);
    return 0;
}
