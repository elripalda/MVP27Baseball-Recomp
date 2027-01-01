// RecompLauncher: the game as it is started from there, and its setup step (see paths.h)
//
//   MVP27 --prepare --game <disc image>     checks the image and puts College Baseball 27 together with it, without a window. Prints "progress 0.4 Text" lines, "progress 1 Already built" if there
//                                           is nothing to do, and "wrong-input game <why>" for an image that can't be used. Exit code 0: ready
//   MVP27 --game <disc image> --play        straight into the game
#include "ee_runtime.h"
#include "iop.h"
#include "mod_iso.h"
#include "paths.h"
#include "settings.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
namespace fs = std::filesystem;

static const char* env(const char* n) { const char* v = std::getenv(n); return v ? v : ""; }
bool rl_on() { static const bool on = !std::strcmp(env("RECOMPLAUNCHER"), "1"); return on; }
bool rl_big_picture() { return rl_on() && !std::strcmp(env("RECOMPLAUNCHER_MODE"), "bigpicture"); }
int rl_pad() { return !rl_on() ? 0 : !std::strcmp(env("RECOMPLAUNCHER_PAD"), "playstation") ? 1 : !std::strcmp(env("RECOMPLAUNCHER_PAD"), "xbox") ? 2 : 0; }

bool g_rl_prepare = false;
void rl_begin(int argc, char** argv) {
    for (int i = 1; i < argc; i++) g_rl_prepare |= !std::strcmp(argv[i], "--prepare");
#if defined(_WIN32)
    if (g_rl_prepare) {                                   // (a program with windows has no console: somebody who tries this from one wants to see something)
        const HANDLE o = GetStdHandle(STD_OUTPUT_HANDLE); if ((!o || o == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS)) std::freopen("CONOUT$", "w", stdout);
        SetConsoleOutputCP(CP_UTF8);
    }
#endif
}
static void say(const std::string& s) { std::fputs((s + "\n").c_str(), stdout); std::fflush(stdout); }
static void progress(float f, const std::string& what) { char t[24]; std::snprintf(t, sizeof t, "progress %.3f ", f); say(t + what); }

// Why the image can't be used, as the launcher wants to hear it
static int wrong(const std::string& why) {
    if (g_disc_problem == 5) { say(why); return RL_NO_WRITE; }
    say(why); say("wrong-input game " + why); return g_disc_problem == 1 ? RL_NO_COPY : RL_WRONG_COPY;
}
static std::string whole(const std::string& p) { std::error_code ec; const fs::path a = fs::absolute(p, ec); return ec ? p : a.string(); }
static bool program_there() {                            // the game's own program, copied from the disc
    FILE* f = std::fopen(g_cfg.elf_path.c_str(), "rb"); if (!f) return false; std::vector<u8> d(kElfSize + 1); const size_t n = std::fread(d.data(), 1, d.size(), f); std::fclose(f); return n == kElfSize && crc32_buf(d.data(), n) == kElfCrc;
}
int rl_check(const std::string& game) {
    if (game.empty()) { g_disc_problem = 1; return wrong("Choose the disc image of your MVP 07 NCAA Baseball disc (.iso or .chd)."); }
    const std::string e = iso_check_game(game.c_str(), program_there() ? nullptr : g_cfg.elf_path.c_str()); return e.empty() ? 0 : wrong(e);
}
// the menus' layouts, the last part (mod_layouts.inc). Quick when they are there
static int layouts(const std::string& game) {
    for (const ModFolder& m : mod_folders(false)) { std::string why; layouts_ready(m.path, game, why); if (why.empty()) continue; say(why); if (why.find("Your game disc") != std::string::npos) { say("wrong-input game " + why); return RL_WRONG_COPY; } return why.find("layouts.pack") != std::string::npos ? RL_BAD_RELEASE : why.find("drive full") != std::string::npos ? RL_NO_SPACE : RL_NO_WRITE; }
    return 0;
}
int rl_prepare(const std::string& arg) {
    progress(.01f, "Checking your copy"); modiso_tidy();
    const std::string game = whole(arg.empty() ? g_settings.iso : arg); if (const int r = rl_check(arg.empty() && g_settings.iso.empty() ? "" : game)) return r;
    if (g_settings.iso != game || !g_settings.setup_done) {
        g_settings.iso = game; g_settings.setup_done = true;
        if (!settings_save(settings_path())) { std::error_code ec; say("The game folder can't be written to (" + fs::current_path(ec).string() + "). Is the drive full or write-protected?"); return RL_NO_WRITE; }
    }
    for (const char* d : {"memcards", "memcards-backup", "mods", "Soundtrack", "screenshots", "logs"}) { std::error_code ec; fs::create_directories(d, ec); }      // (RecompLauncher has a button for each of them)
    const ModIsoInfo m = modiso_state();
    if (!modiso_pack_waits()) {
        if (m.installed && m.problem.empty()) { if (const int r = layouts(game)) return r; progress(1, "Already built"); return 0; }
        say("The file mods/mvp27.pack is missing or damaged, so College Baseball 27 can't be put together. Install the game again."); return RL_BAD_RELEASE;
    }
    std::string e; float last = -1; std::string word;
    if (!modiso_unpack_now(game, e, [&](float f, const char* s) { f = .02f + .97f * f; if (f - last >= .004f || word != s) { last = f; word = s; if (word != "Done") progress(f, s); } return true; })) {
        const auto has = [&](const char* t) { return e.find(t) != std::string::npos; }; say(e);
        if (has("Not enough space") || has("drive full")) return RL_NO_SPACE; if (has("mvp27.pack")) return RL_BAD_RELEASE; if (has("Your game disc")) { say("wrong-input game " + e); return RL_WRONG_COPY; } return RL_NO_WRITE;
    }
    const ModIsoInfo n = modiso_state(); if (!n.installed || !n.problem.empty()) { say("The file mods/mvp27.pack of this release is not complete: " + n.problem); return RL_BAD_RELEASE; }
    progress(.99f, "Preparing the menus"); if (const int r = layouts(game)) return r;
    progress(1, "Ready to play"); return 0;
}
