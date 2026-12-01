#include <windows.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <iostream>
#include "config.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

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
    const std::vector<std::wstring> paths = {
        L"C:\\Program Files\\FiveM\\FiveM.exe",
        L"C:\\Program Files (x86)\\FiveM\\FiveM.exe",
    };
    for (auto& p : paths) candidates.push_back(p);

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

static void openUrl(const std::wstring& url) {
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static bool launchFiveM(const std::wstring& exe, const std::string& server) {
    // Chay FiveM.exe truc tiep -> bypass Rockstar launcher/Social Club
    // FiveM da patch GTA5 de khong can dang nhap Rockstar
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

int wmain(int argc, wchar_t* argv[]) {
    std::string server = SERVER_ADDRESS;
    if (argc > 1) server = toNarrow(argv[1]);

    std::wstring exe = findFiveM();
    if (exe.empty()) {
        int r = MessageBoxW(nullptr,
            L"Khong tim thay FiveM.exe tren may.\n"
            L"Ban co muon mo trang tai FiveM de cai dat khong?",
            L"FiveM Launcher", MB_YESNO | MB_ICONQUESTION);
        if (r == IDYES) openUrl(toWide(FIVEM_DOWNLOAD_URL));
        return 1;
    }

    if (!launchFiveM(exe, server)) {
        MessageBoxW(nullptr, L"Khong the khoi dong FiveM.", L"FiveM Launcher", MB_OK | MB_ICONERROR);
        return 2;
    }
    return 0;
}
