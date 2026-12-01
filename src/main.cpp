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

static void openUrl(const std::wstring& url) {
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static bool downloadFiveM(const std::wstring& dest) {
    HRESULT hr = URLDownloadToFileW(nullptr, toWide(FIVEM_DOWNLOAD_URL).c_str(), dest.c_str(), 0, nullptr);
    return SUCCEEDED(hr) && fileExists(dest);
}

static bool installFiveM(const std::wstring& installer) {
    // Chay installer silent (Inno Setup /S), cho xong
    std::wstring params = L"/S /DIR=\"C:\\Program Files\\FiveM\"";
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

    std::wstring exe = findFiveM();

    // Neu chua co FiveM -> tu dong tai + cai dat
    if (exe.empty()) {
        int r = MessageBoxW(nullptr,
            L"Khong tim thay FiveM tren may.\n"
            L"Launcher se tu dong tai va cai dat FiveM.\n"
            L"Tiep tuc?",
            L"FiveM Launcher", MB_YESNO | MB_ICONQUESTION);
        if (r != IDYES) return 1;

        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        std::wstring installer = std::wstring(tmp) + L"FiveM_installer.exe";

        // Tai installer
        HWND hwnd = GetForegroundWindow();
        // simple progress via message box (download co the mat vai giay)
        MessageBoxW(nullptr, L"Dang tai FiveM installer, vui long cho...", L"FiveM Launcher", MB_OK | MB_ICONINFORMATION);

        if (!downloadFiveM(installer)) {
            MessageBoxW(nullptr, L"Tai FiveM that bai. Kiem tra mang.", L"FiveM Launcher", MB_OK | MB_ICONERROR);
            openUrl(toWide(FIVEM_DOWNLOAD_URL));
            return 2;
        }

        MessageBoxW(nullptr, L"Dang cai dat FiveM (silent). Vui long cho...", L"FiveM Launcher", MB_OK | MB_ICONINFORMATION);
        if (!installFiveM(installer)) {
            MessageBoxW(nullptr, L"Cai dat FiveM that bai.", L"FiveM Launcher", MB_OK | MB_ICONERROR);
            return 3;
        }

        // tim lai sau khi cai
        exe = findFiveM();
        if (exe.empty()) {
            MessageBoxW(nullptr, L"Cai dat xong nhung khong tim thay FiveM.exe. Vui long chay lai launcher.", L"FiveM Launcher", MB_OK | MB_ICONWARNING);
            return 4;
        }
    }

    if (!launchFiveM(exe, server)) {
        MessageBoxW(nullptr, L"Khong the khoi dong FiveM.", L"FiveM Launcher", MB_OK | MB_ICONERROR);
        return 5;
    }
    return 0;
}
