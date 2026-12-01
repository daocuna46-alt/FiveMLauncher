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

static bool launchFiveM(const std::string& server) {
    // Dung fivem:// protocol de bypass Rockstar launcher hoan toan
    std::wstring url = L"fivem://connect/" + toWide(server);
    HINSTANCE r = ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return (INT_PTR)r > 32;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::string server = SERVER_ADDRESS;
    if (argc > 1 && argv) server = toNarrow(argv[1]);
    if (argv) LocalFree(argv);

    // Neu chua co FiveM -> tai bootstrapper va chay (no se tu cai client)
    if (findFiveM().empty()) {
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        std::wstring installer = std::wstring(tmp) + L"FiveM_installer.exe";
        if (downloadFile(toWide(FIVEM_DOWNLOAD_URL), installer)) {
            // chay installer (no se tu cai + launch)
            SHELLEXECUTEINFOW sei = { sizeof(sei) };
            sei.lpVerb = L"open";
            sei.lpFile = installer.c_str();
            sei.nShow = SW_SHOWNORMAL;
            ShellExecuteExW(&sei);
            // cho 3 giay roi dung fivem:// protocol
            Sleep(3000);
        } else {
            ShellExecuteW(nullptr, L"open", toWide("https://fivem.net/").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return 2;
        }
    }

    // Launch qua fivem:// protocol (bypass Rockstar hoan toan)
    if (!launchFiveM(server)) {
        // fallback: chay FiveM.exe truc tiep
        std::wstring exe = findFiveM();
        if (!exe.empty()) {
            std::wstring dir = exe.substr(0, exe.find_last_of(L"\\"));
            std::wstring params = L"+connect " + toWide(server);
            STARTUPINFOW si = { sizeof(si) };
            PROCESS_INFORMATION pi = {};
            std::wstring cmd = L"\"" + exe + L"\" " + params;
            if (CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
                return 0;
            }
        }
        return 3;
    }
    return 0;
}
