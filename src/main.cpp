#include <windows.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <iostream>
#include "config.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "urlmon.lib")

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

static std::wstring findRockstar() {
    std::vector<std::wstring> candidates = {
        L"C:\\Program Files\\Rockstar Games\\Launcher\\launcher.exe",
        L"C:\\Program Files (x86)\\Rockstar Games\\Launcher\\launcher.exe",
    };
    for (auto& c : candidates) {
        if (fileExists(c)) return c;
    }
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Rockstar Games\\Launcher", 0, KEY_READ, &hKey) == ERROR_SUCCESS ||
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Rockstar Games\\Launcher", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t buf[MAX_PATH]; DWORD sz = sizeof(buf);
        if (RegQueryValueExW(hKey, L"InstallFolder", nullptr, nullptr, (LPBYTE)buf, &sz) == ERROR_SUCCESS) {
            std::wstring p = std::wstring(buf) + L"\\launcher.exe";
            if (fileExists(p)) { RegCloseKey(hKey); return p; }
        }
        RegCloseKey(hKey);
    }
    return L"";
}

static std::wstring findFiveM() {
    std::vector<std::wstring> candidates;
    candidates.push_back(L"C:\\Program Files\\FiveM\\FiveM.exe");
    candidates.push_back(L"C:\\Program Files (x86)\\FiveM\\FiveM.exe");

    wchar_t appdata[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appdata))) {
        candidates.push_back(std::wstring(appdata) + L"\\FiveM\\FiveM.exe");
    }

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
    HRESULT hr = URLDownloadToFileW(nullptr, url.c_str(), dest.c_str(), 0, nullptr);
    return SUCCEEDED(hr) && fileExists(dest);
}

static bool installSilent(const std::wstring& installer, const std::wstring& params) {
    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"open";
    sei.lpFile = installer.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) return false;
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, INFINITE);
        CloseHandle(sei.hProcess);
    }
    return true;
}

static bool ensureRockstar() {
    if (!findRockstar().empty()) return true;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring installer = std::wstring(tmp) + L"RockstarLauncher_installer.exe";
    if (!downloadFile(toWide(ROCKSTAR_DOWNLOAD_URL), installer)) return false;
    // Chay installer minimized (khong hien cua so trang)
    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"open";
    sei.lpFile = installer.c_str();
    sei.lpParameters = L"/S";
    sei.nShow = SW_MINIMIZE;
    if (!ShellExecuteExW(&sei)) {
        // fallback: chay binh thuong
        ShellExecuteW(nullptr, L"open", installer.c_str(), nullptr, nullptr, SW_MINIMIZE);
        return true;
    }
    if (sei.hProcess) {
        // cho toi da 120s
        WaitForSingleObject(sei.hProcess, 120000);
        CloseHandle(sei.hProcess);
    }
    return !findRockstar().empty();
}

static void runRockstarOnce() {
    std::wstring rs = findRockstar();
    if (rs.empty()) return;
    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.lpVerb = L"open";
    sei.lpFile = rs.c_str();
    sei.nShow = SW_MINIMIZE; // an xuong taskbar, khong hien cua so trang
    if (ShellExecuteExW(&sei) && sei.hProcess) {
        Sleep(10000);
        TerminateProcess(sei.hProcess, 0);
        CloseHandle(sei.hProcess);
    }
}

static bool ensureFiveM() {
    if (!findFiveM().empty()) return true;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring installer = std::wstring(tmp) + L"FiveM_installer.exe";
    if (!downloadFile(toWide(FIVEM_DOWNLOAD_URL), installer)) return false;
    // chay bootstrapper (no tu cai client)
    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.lpVerb = L"open";
    sei.lpFile = installer.c_str();
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&sei);
    Sleep(5000);
    return true;
}

static bool launchFiveM(const std::wstring& exe, const std::string& server) {
    std::wstring dir = exe.substr(0, exe.find_last_of(L"\\"));
    std::wstring params = L"+connect " + toWide(server);

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = L"\"" + exe + L"\" " + params;

    BOOL ok = CreateProcessW(
        exe.c_str(),
        &cmd[0],
        nullptr, nullptr, FALSE,
        0,
        nullptr,
        dir.c_str(),
        &si, &pi);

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

    // 1. Dam bao Rockstar co san
    ensureRockstar();

    // 2. Chay Rockstar 1 lan roi tat (an cua so)
    runRockstarOnce();

    // 3. Dam bao FiveM co san
    if (findFiveM().empty()) {
        ensureFiveM();
    }

    // 4. Launch FiveM (working version)
    std::wstring exe = findFiveM();
    if (!exe.empty()) {
        if (launchFiveM(exe, server)) return 0;
    }

    // fallback: chay bootstrapper truc tiep
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring installer = std::wstring(tmp) + L"FiveM_installer.exe";
    if (fileExists(installer)) {
        std::wstring params = L"+connect " + toWide(server);
        ShellExecuteW(nullptr, L"open", installer.c_str(), params.c_str(), nullptr, SW_SHOWNORMAL);
        return 0;
    }

    return 2;
}
