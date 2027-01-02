// The game folder: where the settings, memory cards, the game program copied from the disc, the features
// (mods/, textures/hd/) and screenshots live. Every path in the runtime is relative to it, so main() makes it the
// current directory first.
//   0. $RECOMPLAUNCHER_DATA: RecompLauncher has started the game, and everything it writes goes there (also before a "portable" file)
//   1. $MVP_HOME
//   2. the current directory, when it already is one (a source checkout, a portable folder started from a shell)
//   3. the folder of the program, when it already is one (a portable install: version 1.0 kept everything there,
//      and a folder can be made portable by putting a "portable" file next to the program)
//   4. per user: macOS ~/Library/Application Support/MVP 07 NCAA Baseball Recomp, Linux ~/.local/share/mvp07-recomp,
//      Windows %LOCALAPPDATA%\MVP 07 NCAA Baseball Recomp. Outside the program's folder, so a new version can simply
//      replace the old one. The first time, the data of an older version unzipped next to this one
//      (../MVP07Recomp-*) is moved over.
// Files the release ships next to the program (seed/: the league rates, era logos ...) are copied in when missing.
#include "paths.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#ifdef MVP_SDL
#include <SDL.h>
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;
static std::string s_program_dir, s_log_file;
std::string log_file() { return s_log_file; }

static bool is_game_folder(const fs::path& d) {
    std::error_code ec;
    for (const char* m : {"mvp07.ini", "mods", "game", "features", "memcards"}) if (fs::exists(d / m, ec)) return true;
    return false;
}
// what belongs to the player in a game folder (everything else there came with the program)
static const char* const kPlayerData[] = {"mvp07.ini", "memcards", "memcards-backup", "mods", "mods-off", "textures", "features", "game", "music", "Soundtrack", "jukebox.txt", "jukebox", "teams", "screenshots"};
// an older version's folder next to this one, with the player's things in it (the newest such folder)
static fs::path older_install(const fs::path& prog) {
    std::error_code ec; fs::path best; fs::file_time_type bt{};
    fs::path me = prog.lexically_normal(); if (!me.has_filename()) me = me.parent_path();   // (SDL's base path ends in a slash)
    fs::path parent = me.parent_path();
    for (auto it = fs::directory_iterator(parent, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const fs::path d = it->path();
        if (d == me || !it->is_directory(ec) || d.filename().string().rfind("MVP07Recomp", 0) != 0) continue;
        if (!fs::exists(d / "mvp07.ini", ec)) continue;
        auto t = fs::last_write_time(d / "mvp07.ini", ec);
        if (best.empty() || t > bt) { best = d; bt = t; }
    }
    return best;
}
// moves the player's things from an older version's folder into dir; false when they can't move (another drive):
// then that folder stays the game folder
static bool move_player_data(const fs::path& from, const fs::path& dir) {
    std::error_code ec; fs::create_directories(dir, ec);
    for (const char* n : kPlayerData) {
        if (!fs::exists(from / n, ec) || fs::exists(dir / n, ec)) continue;
        fs::rename(from / n, dir / n, ec);
        if (ec) { std::fprintf(stderr, "could not move %s to %s: %s\n", (from / n).string().c_str(), dir.string().c_str(), ec.message().c_str()); return false; }
    }
    {   // the disc image the launcher remembers may have been inside the old folder
        const fs::path ini = dir / "mvp07.ini"; std::string text;
        if (FILE* f = std::fopen(ini.string().c_str(), "rb")) { char buf[4096]; size_t n; while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n); std::fclose(f); }
        const std::string a = from.string(), b = dir.string(); bool changed = false;
        for (size_t at = 0; !a.empty() && (at = text.find(a, at)) != std::string::npos; at += b.size()) { text.replace(at, a.size(), b); changed = true; }
        if (changed) if (FILE* f = std::fopen(ini.string().c_str(), "wb")) { std::fwrite(text.data(), 1, text.size(), f); std::fclose(f); }
    }
    if (FILE* f = std::fopen((from / "MOVED.txt").string().c_str(), "w")) {
        std::fprintf(f, "Your settings, saves and features were moved to\n%s\nwhere newer versions find them. This folder can be deleted.\n", dir.string().c_str()); std::fclose(f);
    }
    std::fprintf(stderr, "moved the game folder of %s to %s\n", from.string().c_str(), dir.string().c_str());
    return true;
}
static std::string program_dir(const char* argv0) {
#ifdef MVP_SDL
    if (char* b = SDL_GetBasePath()) { std::string s = b; SDL_free(b); return s; }
#endif
#ifdef _WIN32
    wchar_t buf[MAX_PATH]; DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n && n < MAX_PATH) return fs::path(buf).parent_path().string();
#elif defined(__linux__)
    { std::error_code ec; fs::path p = fs::read_symlink("/proc/self/exe", ec); if (!ec) return p.parent_path().string(); }
#endif
    std::error_code ec; fs::path p = fs::absolute(argv0 ? argv0 : ".", ec);
    return p.parent_path().string();
}
const std::string& program_folder() { return s_program_dir; }

void data_dir_init(const char* argv0) {
    std::error_code ec;
    s_program_dir = program_dir(argv0);
    fs::path prog = s_program_dir;
    fs::path dir;
    bool kept = false, bundled = false;                                                  // by RecompLauncher
#if defined(_WIN32)
    if (const wchar_t* r = _wgetenv(L"RECOMPLAUNCHER_DATA")) if (*r) dir = r, kept = true;
#else
    if (const char* r = std::getenv("RECOMPLAUNCHER_DATA")) if (*r) dir = r, kept = true;
#endif
    if (kept) {}
    else if (const char* h = std::getenv("MVP_HOME")) dir = h;
#if defined(__linux__) && !defined(__ANDROID__)
    else if (const char* home = std::getenv("HOME"); is_game_folder(fs::current_path(ec)) && !(home && fs::equivalent(fs::current_path(ec), home, ec))) dir = fs::current_path(ec);      // (a start from the desktop has the home folder as the current one)
#else
    else if (is_game_folder(fs::current_path(ec))) dir = fs::current_path(ec);
#endif
    else {
        const bool bundle = prog.string().find(".app/Contents") != std::string::npos; bundled = bundle;
#if defined(__linux__) && !defined(__ANDROID__)
        if ((is_game_folder(prog) || fs::exists(prog / "portable", ec)) && access(prog.c_str(), W_OK) == 0) dir = prog;      // (installed by the system: nothing can be written beside the program)
#else
        if (!bundle && (is_game_folder(prog) || fs::exists(prog / "portable", ec))) dir = prog;
#endif
        else {
#if defined(__APPLE__)
            const char* home = std::getenv("HOME");
            dir = fs::path(home ? home : ".") / "Library" / "Application Support" / "MVP 27 College Baseball";
#elif defined(_WIN32)
            const char* la = std::getenv("LOCALAPPDATA");
            dir = fs::path(la ? la : ".") / "MVP07 Recomp";
#else
            const char* x = std::getenv("XDG_DATA_HOME"); const char* home = std::getenv("HOME");
            dir = (x && *x ? fs::path(x) : fs::path(home ? home : ".") / ".local" / "share") / "mvp27-college-baseball";
#endif
#if !defined(__APPLE__) && (!defined(__linux__) || defined(__ANDROID__))
            if (!is_game_folder(dir)) {                                     // first start of this version: an older one next to it?
                fs::path old = older_install(prog);
                if (!old.empty() && !move_player_data(old, dir)) dir = old;
            }
#endif
        }
    }
#if defined(__linux__) && !defined(__ANDROID__)
    bundled = true;                                                                      // the log goes into logs/: nobody sees what a program started by Steam or the desktop prints
#endif
    fs::create_directories(dir, ec);
    fs::current_path(dir, ec);
    if (ec) std::fprintf(stderr, "game folder %s: %s\n", dir.string().c_str(), ec.message().c_str());
    // seed files that ship with the program (the app bundle's Resources/seed, or seed/ next to the program)
    for (fs::path seed : {prog / "seed", prog / ".." / "Resources" / "seed"}) {
        if (!fs::is_directory(seed, ec)) continue;
        for (auto it = fs::recursive_directory_iterator(seed, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            fs::path rel = fs::relative(it->path(), seed, ec), dst = fs::current_path(ec) / rel;
            if (it->is_directory(ec)) { fs::create_directories(dst, ec); continue; }
            if (!fs::exists(dst, ec)) fs::copy_file(it->path(), dst, ec);
        }
    }
    if (!fs::equivalent(fs::current_path(ec), prog, ec)) for (auto it = fs::directory_iterator(prog / "Soundtrack", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) if (it->path().extension() == ".txt" && !fs::exists(fs::path("Soundtrack") / it->path().filename(), ec)) { std::error_code e; fs::create_directories("Soundtrack", e); fs::copy_file(it->path(), fs::path("Soundtrack") / it->path().filename(), e); }      // (the list of songs that go well with the game)
    if ((kept || bundled || g_rl_prepare) && !std::getenv("MVP_STDERR")) {                   // logs/: the last ones are kept, the launcher sends the newest one along with a report
        const std::string n = g_rl_prepare ? "setup" : "mvp27"; fs::create_directories("logs", ec); auto at = [&](int k) { return fs::path("logs") / (n + (k ? "-" + std::to_string(k) : std::string()) + ".log"); };
        for (int k = 3; k > 0; k--) { std::error_code e; if (fs::exists(at(k - 1), e)) fs::rename(at(k - 1), at(k), e); } if (std::freopen(at(0).string().c_str(), "w", stderr)) s_log_file = at(0).generic_string();
    }
#ifdef _WIN32
    else if (!GetConsoleWindow() && !std::getenv("MVP_STDERR")) { MoveFileExW(L"mvp07-2.log", L"mvp07-3.log", MOVEFILE_REPLACE_EXISTING); MoveFileExW(L"mvp07-1.log", L"mvp07-2.log", MOVEFILE_REPLACE_EXISTING); MoveFileExW(L"mvp07.log", L"mvp07-1.log", MOVEFILE_REPLACE_EXISTING); std::freopen("mvp07.log", "w", stderr); s_log_file = "mvp07.log"; }   // the last three are kept; a GUI program: the log goes to a file
#endif
    std::fprintf(stderr, "game folder: %s\n", fs::current_path(ec).string().c_str());
}

// ---- what came with the program (paths.h)
static bool elsewhere() { static const bool e = [] { std::error_code ec; return !fs::equivalent(fs::path(s_program_dir), fs::current_path(ec), ec) || ec; }(); return e; }
std::string shipped(const std::string& rel) { std::error_code ec; if (!fs::exists(rel, ec) && elsewhere()) { const fs::path p = fs::path(s_program_dir) / rel; if (fs::exists(p, ec)) return p.generic_string(); } return rel; }
static const char* const OFF = ".off";                       // mods-off/<name>.off: a folder of the release that the player has switched off (it stays where it is)
std::vector<ModFolder> mod_folders(bool off_too) {
    std::vector<ModFolder> v; auto look = [&](const fs::path& root, bool on, bool ship) {
        std::error_code ec; std::vector<ModFolder> f; for (auto it = fs::directory_iterator(root, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) { std::error_code e; if (!it->is_directory(e)) continue; const std::string n = it->path().filename().string();
            const bool yes = on && !(ship && fs::exists("mods-off/" + n + OFF, e)); if (ship && (fs::exists("mods/" + n, e) || fs::exists("mods-off/" + n, e))) continue; if (yes || off_too) f.push_back({(root / n).generic_string(), n, yes, ship}); }
        std::sort(f.begin(), f.end(), [](const ModFolder& a, const ModFolder& b) { return a.id < b.id; }); v.insert(v.end(), f.begin(), f.end()); };
    if (elsewhere()) look(fs::path(s_program_dir) / "mods", true, true); look("mods", true, false); if (off_too) look("mods-off", false, false); std::stable_sort(v.begin(), v.end(), [](const ModFolder& a, const ModFolder& b) { return a.on > b.on; }); return v;
}
bool mod_switch(const ModFolder& m, bool on, std::string& why) {
    std::error_code e; fs::create_directories(on && !m.shipped ? "mods" : "mods-off", e); const std::string off = "mods-off/" + m.id;
    if (m.shipped) { if (on) fs::remove(off + OFF, e); else if (FILE* f = std::fopen((off + OFF).c_str(), "w")) std::fclose(f); else e = std::make_error_code(std::errc::permission_denied); }
    else fs::rename(on ? off : "mods/" + m.id, on ? "mods/" + m.id : off, e); why = e ? e.message() : ""; return !e;
}

// starts this program again, on its own (a division is chosen in the game: frontend_div.inc)
#include <vector>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#if !defined(_WIN32)
#include <spawn.h>
extern char** environ;
#endif
bool program_again(const std::vector<std::string>& args, const std::vector<std::pair<std::string, std::string>>& env) {
#ifdef _WIN32
    auto wide = [](const std::string& s) { const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0); std::wstring w(n > 0 ? n - 1 : 0, L'\0'); if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n); return w; };
    std::wstring me(32768, L'\0'); const DWORD n = GetModuleFileNameW(nullptr, &me[0], (DWORD)me.size()); if (!n || n >= me.size()) return false; me.resize(n);
    std::wstring line = L"\"" + me + L"\""; for (const std::string& a : args) line += L" \"" + wide(a) + L"\"";
    for (auto& e : env) SetEnvironmentVariableW(wide(e.first).c_str(), wide(e.second).c_str());
    if (!GetConsoleWindow() && !std::getenv("MVP_STDERR")) { std::fflush(stderr); CopyFileW(L"mvp07.log", L"mvp07-before.log", FALSE); std::freopen("NUL", "w", stderr); }       // the new one writes its own
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; if (!CreateProcessW(me.c_str(), &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    AllowSetForegroundWindow(pi.dwProcessId); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return true;
#else
    std::error_code ec; std::string me = fs::read_symlink("/proc/self/exe", ec).string();
#ifdef __APPLE__
    char b[4096]; uint32_t z = sizeof b; if (!_NSGetExecutablePath(b, &z)) me = b;
#endif
    if (me.empty()) return false;
    for (auto& e : env) setenv(e.first.c_str(), e.second.c_str(), 1);
    std::vector<char*> v{&me[0]}; std::vector<std::string> a = args; for (std::string& s : a) v.push_back(&s[0]); v.push_back(nullptr); pid_t pid;
    return posix_spawn(&pid, me.c_str(), nullptr, nullptr, v.data(), environ) == 0;
#endif
}
