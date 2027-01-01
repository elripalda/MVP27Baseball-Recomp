// The Windows "open file" window, on a thread of its own so the launcher keeps drawing while it is open.
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#include <algorithm>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

// While the main thread waits for the drawing thread: what other threads ask of its window (gs_dma.cpp)
void host_sent_messages() { MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE); }
// Paths go to fopen(): that is UTF-8 with the manifest (Windows 10 1903 and later), else the system's code page.
static std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0); WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}
// A file that says it is from NVIDIA: with a signature that Windows finds in order, and nothing changed since. version: as Windows shows it
#include <wintrust.h>
bool win_nvidia_file(const std::string& path, std::string& version) {
    std::wstring w(MAX_PATH * 4, 0); w.resize((size_t)std::max(0, MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &w[0], (int)w.size()) - 1)); version.clear();
    if (HMODULE v = LoadLibraryW(L"version.dll")) {
        auto size = (DWORD(WINAPI*)(LPCWSTR, LPDWORD))(void*)GetProcAddress(v, "GetFileVersionInfoSizeW"); auto get = (BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID))(void*)GetProcAddress(v, "GetFileVersionInfoW"); auto ask = (BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT))(void*)GetProcAddress(v, "VerQueryValueW");
        DWORD z = 0; const DWORD n = size ? size(w.c_str(), &z) : 0; std::vector<BYTE> b(n + 1); VS_FIXEDFILEINFO* f = nullptr; UINT len = 0; if (n && get && ask && get(w.c_str(), 0, n, b.data()) && ask(b.data(), L"\\", (void**)&f, &len) && f) version = std::to_string(HIWORD(f->dwFileVersionMS)) + "." + std::to_string(LOWORD(f->dwFileVersionMS)) + "." + std::to_string(HIWORD(f->dwFileVersionLS)) + "." + std::to_string(LOWORD(f->dwFileVersionLS)); FreeLibrary(v);
    }
    HMODULE t = LoadLibraryW(L"wintrust.dll"); if (!t) return false; auto check = (LONG(WINAPI*)(HWND, GUID*, LPVOID))(void*)GetProcAddress(t, "WinVerifyTrust"); if (!check) return false;
    WINTRUST_FILE_INFO file{}; file.cbStruct = sizeof file; file.pcwszFilePath = w.c_str(); WINTRUST_DATA d{}; d.cbStruct = sizeof d; d.dwUIChoice = WTD_UI_NONE; d.fdwRevocationChecks = WTD_REVOKE_NONE; d.dwUnionChoice = WTD_CHOICE_FILE; d.pFile = &file; d.dwStateAction = WTD_STATEACTION_VERIFY;
    GUID how = {0xaac56b, 0xcd44, 0x11d0, {0x8c, 0xc2, 0x00, 0xc0, 0x4f, 0xc2, 0x95, 0xee}}; bool ok = check((HWND)INVALID_HANDLE_VALUE, &how, &d) == 0;
    if (ok) {      // and whose signature it is
        using Prov = CRYPT_PROVIDER_DATA*(WINAPI*)(HANDLE); using Sgnr = CRYPT_PROVIDER_SGNR*(WINAPI*)(CRYPT_PROVIDER_DATA*, DWORD, BOOL, DWORD); const Prov prov = (Prov)(void*)GetProcAddress(t, "WTHelperProvDataFromStateData"); const Sgnr sgnr = (Sgnr)(void*)GetProcAddress(t, "WTHelperGetProvSignerFromChain"); HMODULE c = LoadLibraryW(L"crypt32.dll"); auto name = c ? (DWORD(WINAPI*)(PCCERT_CONTEXT, DWORD, DWORD, void*, LPWSTR, DWORD))(void*)GetProcAddress(c, "CertGetNameStringW") : nullptr;
        CRYPT_PROVIDER_DATA* p = prov ? prov(d.hWVTStateData) : nullptr; CRYPT_PROVIDER_SGNR* s = p && sgnr ? sgnr(p, 0, FALSE, 0) : nullptr; wchar_t who[256] = {}; if (s && s->csCertChain && name) name(s->pasCertChain[0].pCert, 4 /* CERT_NAME_SIMPLE_DISPLAY_TYPE */, 0, nullptr, who, 256); ok = std::wstring(who).find(L"NVIDIA") != std::wstring::npos; if (c) FreeLibrary(c);
    }
    d.dwStateAction = WTD_STATEACTION_CLOSE; check((HWND)INVALID_HANDLE_VALUE, &how, &d); FreeLibrary(t); return ok;
}
// owner: the launcher's window, so the dialog opens in front of it. idle() runs until the dialog is closed.
std::vector<std::string> win_pick_files(void* owner, const wchar_t* title, const wchar_t* filter, bool many, void (*idle)()) {
    std::vector<std::string> files; std::atomic<bool> done{false};
    std::thread t([&] {
        const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::vector<wchar_t> buf(65536, 0);
        OPENFILENAMEW o{}; o.lStructSize = sizeof o; o.hwndOwner = (HWND)owner; o.lpstrFilter = filter; o.lpstrTitle = title;
        o.lpstrFile = buf.data(); o.nMaxFile = (DWORD)buf.size() - 1;
        o.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | (many ? OFN_ALLOWMULTISELECT : 0);
        if (GetOpenFileNameW(&o)) {
            std::wstring first = buf.data(); const wchar_t* p = buf.data() + first.size() + 1;
            if (!many || !*p) files.push_back(narrow(first));
            else for (; *p; p += wcslen(p) + 1) files.push_back(narrow(first + L"\\" + p));         // folder, then the names
        }
        if (SUCCEEDED(co)) CoUninitialize();
        done = true;
    });
    while (!done) idle();
    t.join();
    if (owner) SetForegroundWindow((HWND)owner);
    return files;
}
#else
void host_sent_messages() {}
#endif
