// The graphics presets and the choice of one by the graphics card's name and memory (first start, "Use Recommended Settings"). Meant to be careful: a step too low looks a little softer, a step too high stutters
#include "gfx_preset.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "ee_runtime.h"
#include "settings.h"
namespace {
struct Preset { int res, aa, aniso, sharp, tex, shadow, shade, field, blur; bool round; };
#if defined(__APPLE__)      // every dot costs far more there than the effects do (Ultra on an M6: 13 pictures a second at 4096 x 2688, 38 at 2048 x 1344, 60 at 1536 x 896): all of them, but no supersampling; Automatic Quality finds the size
const Preset kPresets[6] = {{}, {1, 1, 4, 0, 1, 0, 0, 0, 0, false}, {2, 4, 8, 0, 2, 1, 1, 1, 1, true}, {2, 4, 16, 5, 2, 2, 2, 1, 1, true}, {2, 4, 16, 10, 3, 3, 3, 2, 1, true}, {1, 4, 4, 0, 1, 0, 0, 0, 0, false}};      // (the last: Handheld, as elsewhere)
#else
const Preset kPresets[6] = {{}, {1, 1, 4, 0, 1, 0, 0, 0, 0, false}, {2, 4, 8, 0, 2, 1, 1, 1, 1, true}, {0, 3, 16, 5, 2, 2, 2, 1, 1, true}, {4, 5, 16, 10, 3, 3, 3, 2, 1, true}, {1, 4, 4, 0, 1, 0, 0, 0, 0, false}};      // (the last: Handheld, for a small screen and a processor and graphics card that share little power)
#endif
std::string s_card; int s_mb = 0;
int number_after(const std::string& s, const char* word) { size_t i = 0; while ((i = s.find(word, i)) != std::string::npos) { i += std::strlen(word); size_t k = i; while (k < s.size() && !std::isdigit((unsigned char)s[k]) && k - i < 4) k++; if (k < s.size() && std::isdigit((unsigned char)s[k])) return std::atoi(s.c_str() + k); } return 0; }
}
int gfx_preset_get() {
    const Settings& S = g_settings; for (int i = 1; i < 6; i++) { const Preset& p = kPresets[i]; if (S.renderer == 1 && S.tex_replace && S.resolution == p.res && S.aa == p.aa && S.aniso == p.aniso && S.sharpen == p.sharp && S.tex_quality == p.tex && S.shadow_quality == p.shadow && S.shade_quality == p.shade && S.field_detail == p.field && (S.background_blur > 0) == (p.blur > 0) && S.round == p.round) return i; } return 0;
}
void gfx_preset_set(int v) {
    if (v < 1 || v > 5) return; Settings& S = g_settings; const Preset& p = kPresets[v]; S.renderer = 1; S.internal_res = 0; S.tex_filter = 1; S.tex_enhance = 0; S.tex_replace = true;
    S.resolution = p.res; S.aa = p.aa; S.aniso = p.aniso; S.sharpen = p.sharp; S.tex_quality = p.tex; S.shadow_quality = p.shadow; S.shade_quality = p.shade; S.field_detail = p.field; if ((S.background_blur > 0) != (p.blur > 0)) S.background_blur = p.blur; S.round = p.round;
}
int gfx_recommended(const std::string& card, int mb) {
    std::string s; for (char c : card) s += (char)std::tolower((unsigned char)c); auto has = [&](const char* w) { return s.find(w) != std::string::npos; }; int r = 0;
    if (const char* d = std::getenv("SteamDeck"); d && !std::strcmp(d, "1")) return 5;                     // (Steam says so, also to what runs in Proton)
    if (s.empty()) r = 2; else if (has("llvmpipe") || has("softpipe") || has("swiftshader") || has("microsoft basic") || has("gdi generic")) return 1;      // (no graphics card at all)
    else if (has("vangogh") || has("custom gpu 0405") || has("custom gpu 0932") || has("steam deck")) return 5;                                              // Steam Deck
    else if (has("nvidia") || has("geforce") || has("quadro") || has("tesla")) {
        if (int n = number_after(s, "rtx"); n >= 2000 && n < 10000) { const int gen = n / 1000, tier = n % 100; r = tier < 60 ? 2 : (gen >= 4 && tier >= 80) || (gen == 3 && tier >= 90) ? 4 : 3; if (n == 2000 || n == 3000 || n == 4000 || n == 5000) r = 3; }      // (the last: workstation cards)
        else if (n) r = 3; else if (n = number_after(s, "gtx"); n >= 1600 && n < 1700) r = 2; else if (n >= 1000 && n < 1100) r = n >= 1080 ? 3 : n >= 1060 ? 2 : 1; else if (n >= 900 && n < 1000) r = n >= 970 ? 2 : 1; else if (n) r = 1; else r = mb >= 7500 ? 3 : mb >= 3800 ? 2 : 1;
    } else if (has("intel")) { const int a = std::max(number_after(s, "arc a"), number_after(s, "arc(tm) a")), b = std::max(number_after(s, "arc b"), number_after(s, "arc(tm) b")); r = a >= 700 || b >= 500 ? 3 : a >= 500 ? 2 : 1; }      // (all others share the PC's memory)
    else if (has("amd") || has("radeon") || has("ati ")) {
        const int n = number_after(s, "rx "); if (n >= 5000 && n < 10000) { const int gen = n / 1000, tier = n % 1000 / 100; r = gen == 9 ? 3 : gen == 7 && tier >= 9 ? 4 : gen >= 6 ? (tier >= 6 ? 3 : 1) : tier >= 6 ? 3 : 2; }
        else if (n >= 400 && n < 600) r = n % 100 >= 70 ? 2 : 1; else if (has("vega 56") || has("vega 64") || has("vega frontier") || has("radeon vii") || (has("rx vega") && mb >= 7000)) r = has("radeon vii") ? 3 : 2; else if (has("780m") || has("880m") || has("890m") || has("8050s") || has("8060s")) r = 2; else if (has("radeon pro w")) r = 3; else r = 1;
    } else if (has("apple")) r = has("pro") || has("max") || has("ultra") ? 3 : 2; else r = mb >= 7500 ? 3 : mb >= 3500 ? 2 : 1;
    if (mb > 0) { if (mb < 1900) r = 1; else if (mb < 5500) r = std::min(r, 2); else if (mb < 11000) r = std::min(r, 3); } return r;
}
void gfx_card_found(const std::string& card, int mb) {
    s_card = card; s_mb = mb; const int r = gfx_recommended(card, mb); rlog("video", "%s, %d MB: recommended preset %d", card.c_str(), mb, r); if (g_settings.gfx_picked) return;
    {   // something of this has been chosen before the first start already (on RecompLauncher's page): that is what the player wants
        const Settings d; const Settings& S = g_settings; if (S.resolution != d.resolution || S.aa != d.aa || S.aniso != d.aniso || S.sharpen != d.sharpen || S.tex_quality != d.tex_quality || S.shadow_quality != d.shadow_quality || S.shade_quality != d.shade_quality || S.field_detail != d.field_detail || S.background_blur != d.background_blur || S.round != d.round || S.renderer != d.renderer) { g_settings.gfx_picked = true; settings_save(settings_path()); return; }
    }
    g_settings.gfx_picked = true; gfx_use_recommended(); settings_save(settings_path());
}
int gfx_recommended_now() { return s_card.empty() ? 0 : gfx_recommended(s_card, s_mb); }
void gfx_use_recommended() { const int r = gfx_recommended_now(); if (!r) return; gfx_preset_set(r); }
