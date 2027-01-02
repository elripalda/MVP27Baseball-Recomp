// "Report a Bug": the browser opens on a new issue of the game's page with everything filled in that is always asked for, and beside it a folder with the log of this run, to be dragged in.
// Nothing is sent by the game. Neither the issue nor the log has the player's name or folders in it.
#include "report_bug.h"
#include "installer.h"
#include "mod_iso.h"
#include "paths.h"
#include "settings.h"
#include <SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <vector>
#if defined(_WIN32)
#include <windows.h>
#elif !defined(__APPLE__)
#include <sys/utsname.h>
#endif
namespace fs = std::filesystem;
extern std::string g_card;                                      // the graphics card, as its driver calls it

static std::string system_name() {
#if defined(_WIN32)
    typedef LONG(WINAPI * Ver)(OSVERSIONINFOW*); OSVERSIONINFOW v{}; v.dwOSVersionInfoSize = sizeof v; const HMODULE h = GetModuleHandleW(L"ntdll.dll"); const Ver f = h ? (Ver)(void*)GetProcAddress(h, "RtlGetVersion") : nullptr;      // (the plain function answers what the program was made for)
    if (!f || f(&v)) return "Windows"; return (v.dwMajorVersion < 10 ? "Windows " + std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) : v.dwBuildNumber >= 22000 ? std::string("Windows 11") : std::string("Windows 10")) + ", build " + std::to_string(v.dwBuildNumber);
#elif defined(__APPLE__)
    return "macOS";
#else
    utsname u; std::string s = uname(&u) ? "Linux" : std::string(u.sysname) + " " + u.release;
    if (FILE* f = std::fopen("/etc/os-release", "r")) { char l[300]; while (std::fgets(l, sizeof l, f)) if (!std::strncmp(l, "PRETTY_NAME=", 12)) { std::string n = l + 12; n.erase(std::remove_if(n.begin(), n.end(), [](char c) { return c == '"' || c == '\n'; }), n.end()); s = n + ", " + s; } std::fclose(f); }
    if (const char* d = std::getenv("SteamDeck"); d && *d == '1') s += ", Steam Deck"; return s;
#endif
}
static std::string escaped(const std::string& s) { std::string o; char b[4]; for (unsigned char c : s) if (std::isalnum(c) || std::strchr("-._~", c)) o += (char)c; else { snprintf(b, sizeof b, "%%%02X", c); o += b; } return o; }
static void replace_all(std::string& s, const std::string& from, const std::string& to) { if (from.size() < 2) return; for (size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size()) s.replace(p, from.size(), to); }
std::string report_without_names(std::string s) {               // the player's own folder becomes ~, and his name in other paths goes
    const char* home = std::getenv("USERPROFILE"); if (!home || !*home) home = std::getenv("HOME"); if (!home || !*home) return s;
    std::string h = home, g = h; std::replace(g.begin(), g.end(), '\\', '/'); while (g.size() > 1 && g.back() == '/') g.pop_back(), h.pop_back(); const std::string name = g.substr(g.find_last_of('/') + 1); std::string e = h; replace_all(e, "\\", "\\\\");
    for (const std::string& q : {e, h, g}) replace_all(s, q, "~"); for (const char* c : {"/", "\\"}) replace_all(s, c + name + c, std::string(c) + "~" + c); return s;
}
std::string report_link() {
    const ModIsoInfo m = modiso_state(); std::string card = g_card; if (const size_t p = card.find("/PCIe"); p != std::string::npos) card.resize(p);      // ("NVIDIA GeForce RTX 4080/PCIe/SSE2")
    std::string b = "### What happened?\n\n\n### What were you doing?\n\n\n---\n"; auto line = [&](const char* k, const std::string& v) { b += std::string("**") + k + ":** " + (v.empty() ? "unknown" : v) + "  \n"; };
    line("Version", game_version()); line("System", system_name()); line("Graphics Card", card); line("Broadcast Look", g_settings.scorebug ? "Classic Presentation" : "Modern"); line("Mod", !g_settings.mod_iso || !m.installed ? "none" : report_without_names(m.name));
    b += "\nThe folder with the log has opened next to this page. Drag the log file in here:\n"; return "https://github.com/elripalda/MVP27Baseball-Recomp/issues/new?title=" + escaped("Bug: ") + "&body=" + escaped(b);
}
static bool copy_log(const fs::path& from, const fs::path& to) {
    FILE* f = fopen(from.string().c_str(), "rb"); if (!f) return false; std::string s; char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f); if (s.size() > 20u << 20) s = s.substr(0, 2u << 20) + "\n...\n" + s.substr(s.size() - (18u << 20));      // (GitHub takes files up to 25 MB)
    s = report_without_names(std::move(s)); FILE* o = fopen(to.string().c_str(), "wb"); if (!o) return false; const bool ok = fwrite(s.data(), 1, s.size(), o) == s.size(); return fclose(o) == 0 && ok;
}
bool report_bug(std::string& folder) {
    std::error_code ec; const time_t t = time(nullptr); char when[40]; strftime(when, sizeof when, "%Y-%m-%d %H.%M.%S", localtime(&t)); const fs::path dir = fs::path("Bug Reports") / when; fs::create_directories(dir, ec); fflush(stderr);
    // this run's log and the one before it: after a crash that is the one that counts
    const fs::path now = log_file(); int n = 0; if (!now.empty()) { n += copy_log(now, dir / "log.txt"); const fs::path old = now.parent_path() / (now.stem().string() + "-1" + now.extension().string()); if (fs::exists(old, ec)) n += copy_log(old, dir / "log of the time before.txt"); }
    folder = fs::absolute(dir, ec).lexically_normal().generic_string(); std::string link = report_link(); if (!n) { fs::remove(dir, ec); folder.clear(); if (const size_t p = link.find(escaped("\nThe folder with the log")); p != std::string::npos) link.resize(p); }      // (no log was written: no empty folder, and nothing about one)
    fprintf(stderr, "[report] %d logs saved, the link has %zu characters\n", n, link.size()); if (std::getenv("MVP_REPORT")) { fprintf(stderr, "%s\n", link.c_str()); return true; }
    return SDL_OpenURL(link.c_str()) == 0;
}
