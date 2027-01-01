// ---------------------------------------------------------------- setup: the game disc and the features
// Included by frontend.cpp after frontend_menu.inc. Three steps: 1 the disc (only the USA disc works), 2 the features to
// install or remove (sizes, free space, a preview of each), 3 installing. The disc is asked for at the first start, and it is the
// "Game Disc" page of the launcher. The features need a list of them (features_url).
#include "installer.h"

static int s_setup_step = 0;                       // 0 disc, 1 features, 2 install
static int s_feat_sel = 0;                         // row in the features list
static int s_feat_top = 0; static float s_feat_scroll = 0;      // first visible row (and animated)
static int s_setup_btn = -1;                       // the chosen row among the ones at the foot of the page (-1: the list)
static bool s_setup_first = false;                 // shown at the first start

enum { SB_CHOOSE, SB_NEXT, SB_QUIT, SB_INSTALL, SB_SKIP, SB_CANCEL, SB_PLAY, SB_RETRY, SB_FEATURES, SB_REFRESH };
struct FeatRow { bool header; int feat; std::string group; };
static std::vector<FeatRow> feat_rows() {
    std::vector<FeatRow> r; std::vector<Feature>& fs = features();
    std::vector<std::string> groups;
    for (const Feature& f : fs) if (std::find(groups.begin(), groups.end(), f.group) == groups.end()) groups.push_back(f.group);
    for (const std::string& g : groups) {
        r.push_back({true, -1, g});
        for (size_t i = 0; i < fs.size(); i++) if (fs[i].group == g) r.push_back({false, (int)i, g});
    }
    return r;
}
static std::vector<int> setup_buttons() {                       // the rows at the foot of the page, top to bottom
    if (s_setup_step == 0) { std::vector<int> v; if (s_launch_ok) v.push_back(SB_NEXT); v.push_back(SB_CHOOSE); if (s_setup_first && !s_launch_ok) v.push_back(SB_QUIT); return v; }
    if (s_setup_step == 1) {
        const int ls = features_load_state(); std::vector<int> v;
        if (ls == 3) v.push_back(SB_REFRESH);
        v.push_back(ls == 2 && features_changes_pending() ? SB_INSTALL : SB_SKIP); return v;
    }
    if (features_busy()) return {SB_CANCEL};
    if (features_progress().phase == FP_DONE) return {SB_PLAY, SB_FEATURES};
    return {SB_RETRY, SB_FEATURES};
}
static void setup_open(int step, bool first) {
    s_setup_step = step; s_setup_first = first; s_view = V_SETUP; view_changed();
    if (step >= 1 && features_load_state() == 0) features_load_async();
    s_setup_btn = step == 1 ? -1 : setup_buttons()[0];
    if (step == 1) { std::vector<FeatRow> r = feat_rows(); s_feat_sel = 0; for (size_t i = 0; i < r.size(); i++) if (!r[i].header) { s_feat_sel = (int)i; break; } }
}
static void setup_finish() {                       // leaves the setup for the first page
    g_settings.setup_done = true; settings_save(settings_path()); s_view = V_HUB; s_hub_sel = 0; view_changed();
}
// ---- preview pictures: decoded once into UI image slots
static std::unordered_map<std::string, int> s_pv_slot;            // file path -> UI image id (0 = failed)
static int s_pv_next = IMG_PREVIEW;
static int preview_image(const std::string& path) {
    if (path.empty() || !s_pres) return 0;
    auto it = s_pv_slot.find(path); if (it != s_pv_slot.end()) return it->second;
    int id = 0; Pic p; const bool jpg = path.size() > 4 && (path.substr(path.size() - 4) == ".jpg" || path.substr(path.size() - 4) == "jpeg");
    if (s_pv_next < IMG_SB && (jpg ? jpeg_load(path, p.px, p.w, p.h) : png_load(path, p.px, p.w, p.h)) && p.w > 0 && p.h > 0) { id = s_pv_next++; s_pres->set_ui_image(id, p.px.data(), p.w, p.h); s_img_aspect[id] = (float)p.w / p.h; }
    return s_pv_slot[path] = id;
}
static void picture(int id, float x, float y, float w, float h, float a, float from = 0) {            // covers x, y, w, h; from: only the part to the right of this
    const float ia = s_img_aspect[id], ra = w / h; float uw = 1, vh = 1; if (ra > ia) vh = ia / ra; else uw = ra / ia;
    const float u0 = (1 - uw) / 2, v0 = (1 - vh) / 2, X = px(x + w * from); s_ui.image(id, X, py(y), px(x + w) - X, py(y + h) - py(y), u0 + uw * from, v0, u0 + uw, v0 + vh, with_alpha(0xffffffffu, a));
}

// ---- pieces
static void setup_rows(const std::vector<int>& v, float a) {                    // the rows at the foot of the left panel
    const float y0 = PY0 + PH - RH * v.size();
    for (size_t i = 0; i < v.size(); i++) {
        const float y = y0 + RH * i; const bool sel = v[i] == s_setup_btn; const char* l = "";
        switch (v[i]) { case SB_CHOOSE: l = s_launch_ok ? "Choose Another Disc Image" : "Choose Disc Image"; break; case SB_NEXT: l = s_setup_first ? "Continue" : "Done"; break; case SB_QUIT: l = "Quit"; break; case SB_CANCEL: l = "Stop"; break; case SB_PLAY: l = "Play Ball"; break;
            case SB_FEATURES: l = "Back to Features"; break; case SB_RETRY: l = features_progress().phase == FP_CANCELLED ? "Continue" : "Try Again"; break; case SB_REFRESH: l = "Try Again"; break; case SB_SKIP: l = "Continue"; break;
            case SB_INSTALL: { uint64_t dl, add, fr; features_plan(dl, add, fr); l = add || dl ? "Install" : "Apply Changes"; break; } }
        if (sel) bar_gold(LX, y, LW, RH - (i + 1 < v.size()), a, true); else bar_plain(LX, y, LW, RH, a);
        type(LX + 34, y + RH / 2, caps(l), 38, with_alpha(sel ? C_INK : C_CREAM, a), FONT_HEAVY); hit(LX, y, LW, RH, HIT_SETUP, v[i]);
    }
}
static void badge(float cx, float cy, float r, int state, float a) {                      // 0 a disc, 1 good, 2 problem, 3 busy
    const u32 c = with_alpha(state == 2 ? C_MAROON : state == 1 ? D_PINE : C_SLATE, a); s_ui.rect(px(cx - r), py(cy - r), px(cx + r) - px(cx - r), py(cy + r) - py(cy - r), c, r * S);
    if (state == 1) tick(cx, cy, r * 1.1f, r * .2f, with_alpha(C_INK, a));
    else if (state == 2) { box(cx - r * .10f, cy - r * .52f, r * .20f, r * .62f, with_alpha(D_CREAM, a)); box(cx - r * .10f, cy + r * .28f, r * .20f, r * .20f, with_alpha(D_CREAM, a)); }
    else if (state == 3) for (int k = 0; k < 10; k++) { const float g = k * .62831853f, p = (float)std::fmod(host_time_ns() / 1e9 * 1.4 - k / 10.0 + 10, 1.0), q = r * .13f; s_ui.rect(OX + (cx + std::cos(g) * r * .62f - q) * S, OY + (cy + std::sin(g) * r * .62f - q) * S, 2 * q * S, 2 * q * S, with_alpha(C_CREAM, a * (.15f + .85f * (1 - p))), q * S); }
    else { s_ui.rect(px(cx) - r * .5f * S, py(cy) - r * .5f * S, r * S, r * S, with_alpha(C_GREY, a), r * S); s_ui.rect(px(cx) - r * .16f * S, py(cy) - r * .16f * S, r * .32f * S, r * .32f * S, c, r * S); }
}

// ---- step 1: the disc
static void draw_setup_disc(float a) {
    panel(LX, PY0, LW, PH, a); panel(RX, PY0, RW, PH, a);
    const float x = LX + 40, w = LW - 80; const int st = s_launch_ok ? 1 : s_launch_iso.empty() ? 0 : 2; float y = PY0 + 44; const bool modded = st == 2 && s_launch_msg.find("has a mod on it") != std::string::npos;
    badge(x + 36, y + 36, 36, st, a);
    type(x + 98, y + 18, caps(st == 1 ? "Disc Checked" : st == 2 ? (modded ? "Wrong ISO: This One Is Modded" : "This Disc Can't Be Used") : "Choose Your Game Disc"), 50, with_alpha(C_CREAM, a), FONT_HEAVY);
    type(x + 98, y + 60, st == 1 ? "MVP 07 NCAA Baseball (USA), ready to play" : st == 2 ? (modded ? "Choose the original MVP 07 NCAA Baseball ISO instead" : "See what is wrong below, then choose another image") : "Pick the .iso or .chd, or drop it onto this window", 29, with_alpha(C_GREY, a), FONT_SEMI); y += 112;
    if (!s_launch_iso.empty()) {                                                           // the file, its end if it is long
        std::string p = s_launch_iso; while (p.size() > 8 && wide(p, 27, FONT_SEMI) > w - 48) { size_t c = 4; while (c < p.size() && ((unsigned char)p[c] & 0xc0) == 0x80) c++; p = "\xE2\x80\xA6" + p.substr(c); }
        box(x, y, w, 56, with_alpha(rgba(30, 27, 25, 28), a)); type(x + 24, y + 28, p, 27, with_alpha(C_CREAM, a), FONT_SEMI); y += 78;
    }
    if (st == 2 && !s_launch_msg.empty()) { const float h = 34.0f * ui_wrap(s_launch_msg, (w - 48) * S, 29 * S, FONT_SEMI).size(); box(x, y, 6, h + 20, with_alpha(C_MAROON, a)); block(x + 24, y + 10, w - 48, s_launch_msg, 29, 34, with_alpha(C_CREAM, a), FONT_SEMI); y += h + 42; }
    box(x, y, 6, 178, with_alpha(C_GOLD, a)); type(x + 24, y + 22, "The Original Disc, USA Version", 36, with_alpha(C_CREAM, a), FONT_BOLD); type(x + w, y + 22, "NTSC-U  SLUS-21582", 20, with_alpha(C_GOLD, a), FONT_LABEL, 2, .8f);
    block(x + 24, y + 48, w - 48, "Use the original MVP 07 NCAA Baseball disc, not the College Baseball 27 ISO. The mod is already in this game. "
          "You need a full copy of your own disc: .iso, .chd, .cso or .zso. It stays where it is; College Baseball 27 is made from it in the game folder (2.3 GB).", 28, 34, with_alpha(C_CREAM, .85f * a), FONT_SEMI, 4);
    setup_rows(setup_buttons(), a);
    static const char* const how[][2] = {{"Windows", "Put the disc in a DVD drive and use ImgBurn (Create image file from disc), or any tool that saves an .iso."},
        {"Mac", "Disk Utility: File, New Image, Image from the disc, format DVD/CD master. Then rename the .cdr to .iso."},
        {"Linux", "dd if=/dev/sr0 of=mvp07.iso bs=2048"}, {"To Save Space", "Make a .chd out of the .iso: chdman createdvd -i mvp07.iso -o mvp07.chd"}};
    const float rx = RX + 30, rw = RW - 60; float ry = PY0 + 30; type(rx, ry + 16, "MAKING AN .ISO", 42, with_alpha(C_CREAM, a), FONT_HEAVY); ry += 74;
    for (auto& h : how) { type(rx, ry, caps(h[0]), 18, with_alpha(C_GOLD, a), FONT_LABEL, 0, .8f); ry += 20; ry += block(rx, ry, rw, h[1], 28, 34, with_alpha(C_CREAM, .88f * a)) + 34; }
}

// ---- step 2: the features
static void draw_feature(const Feature& f, float a) {                       // the right panel: a picture, what it is, its size
    const float ph = RW * 9 / 16, x = RX + 30, w = RW - 60; int before = 0, after = 0; std::string caption;
    if (!f.previews.empty()) { const FeaturePreview& p = f.previews[0]; caption = p.caption; before = preview_image(features_preview_path(p, false)); if (!p.after_file.empty()) after = preview_image(features_preview_path(p, true)); }
    box(RX, PY0 + 2, RW, ph, with_alpha(C_BLACK, a));
    if (before) {
        picture(before, RX, PY0 + 2, RW, ph, a);
        if (after) {                                                        // before / after: a line that sweeps, or follows the mouse
            const bool hov = over(RX, PY0, RW, ph); static char wipe; const float k = glide(&wipe, hov ? (s_mouse_x - px(RX)) / (RW * S) : .5f + .32f * (float)std::sin(host_time_ns() / 1e9 * .7), hov ? .5f : .08f);
            picture(after, RX, PY0 + 2, RW, ph, a, k); box(RX + RW * k - 2, PY0 + 2, 4, ph, with_alpha(C_GOLD, a));
        }
    } else { shape("fslash", RX + RW / 2 - 60, PY0 + ph / 2 - 50, 120, 99, with_alpha(C_SLATE, a), [](UiMask& m) { const float k = m.w / 46.0f; for (int i = 0; i < 3; i++) { const float d = i * 14.0f; m.poly({10 + d, 0, 17 + d, 0, 7 + d, 38, d, 38}, k); } }); }
    float y = PY0 + ph + 36; type(x, y + 16, caps(f.name), 42, with_alpha(C_CREAM, a), FONT_HEAVY, 0, 0, w - 44); y += 58;
    type(x, y, caps(f.installed ? human_bytes(f.install_size) + " on disk" : human_bytes(f.download_size) + " download, " + human_bytes(f.install_size) + " on disk"), 17, with_alpha(C_GOLD, a), FONT_LABEL, 0, .8f, w); y += 22;
    y += block(x, y, w, f.desc, 28, 34, with_alpha(C_CREAM, .88f * a), FONT_SEMI, 7) + 16;
    auto names = [&](const char* what, const std::vector<std::string>& ids) { if (ids.empty()) return; std::string r = what; bool first = true; for (const std::string& id : ids) for (const Feature& g : features()) if (g.id == id) { r += (first ? "" : ", ") + g.name; first = false; } type(x, y + 14, r, 26, with_alpha(C_GREY, a), FONT_SEMI, 0, 0, w); y += 34; };
    names("Needs ", f.requires_); names("Instead of ", f.excludes);
}
static void draw_setup_features(float a) {
    const int ls = features_load_state(); const std::vector<int> b = setup_buttons(); panel(LX, PY0, LW, PH, a); panel(RX, PY0, RW, PH, a);
    if (ls != 2) {                                          // getting the list / no list
        const float cx = LX + LW / 2, cy = PY0 + 250; badge(cx, cy, 44, ls <= 1 ? 3 : 2, a); type(cx, cy + 100, caps(ls <= 1 ? "Getting the List" : "No Features Available"), 50, with_alpha(C_CREAM, a), FONT_HEAVY, 1);
        if (ls > 2) block(LX + 200, cy + 140, LW - 400, features_load_error() + " The game plays without them.", 29, 36, with_alpha(C_GREY, a));
        setup_rows(b, a); return;
    }
    std::vector<Feature>& fs = features(); const std::vector<FeatRow> rows = feat_rows(); const int shown = 8, n = (int)rows.size();
    if (s_feat_sel < s_feat_top + (s_feat_sel > 0 && rows[s_feat_sel - 1].header)) s_feat_top = s_feat_sel - (s_feat_sel > 0 && rows[s_feat_sel - 1].header); if (s_feat_sel >= s_feat_top + shown) s_feat_top = s_feat_sel - shown + 1; s_feat_top = std::max(0, std::min(s_feat_top, n - shown));
    for (int i = s_feat_top; i < n && i < s_feat_top + shown; i++) {
        const float y = PY0 + 2 + (i - s_feat_top) * RH, cy = y + RH / 2; const FeatRow& r = rows[i]; if (i > s_feat_top) box(LX, y, LW, 1, with_alpha(C_LINE, .34f * a));
        if (r.header) {                                     // the group, with how many of it are chosen (a click: all or none)
            int sel = 0, all = 0; for (const Feature& f : fs) if (f.group == r.group) { all++; sel += f.selected; }
            box(LX, y + 1, LW, RH - 1, with_alpha(C_SLATE, .45f * a)); type(LX + 34, cy, caps(r.group), 20, with_alpha(C_GOLD, a), FONT_LABEL, 0, .8f); type(LX + LW - 40, cy, std::to_string(sel) + " of " + std::to_string(all), 28, with_alpha(C_CREAM, a), FONT_SEMI, 2); hit(LX, y, LW, RH, HIT_GROUP, i); continue;
        }
        const Feature& f = fs[r.feat]; const bool sel = i == s_feat_sel && s_setup_btn < 0; const u32 c = with_alpha(sel ? C_INK : C_CREAM, a); if (sel) bar_gold(LX, y, LW, RH - 1, a, false);
        if (f.selected) { box(LX + 34, cy - 16, 32, 32, sel ? c : with_alpha(C_GOLD, a)); tick(LX + 50, cy, 24, 4, with_alpha(sel ? C_GOLD : C_INK, a)); } else s_ui.outline(px(LX + 34), py(cy - 16), px(LX + 66) - px(LX + 34), py(cy + 16) - py(cy - 16), sel ? c : with_alpha(C_GREY, a), 0, std::max(1.0f, std::round(2 * S)));
        const float w = type(LX + 88, cy, f.name, 36, c, FONT_HEAVY, 0, 0, LW - 560);
        const char* tag = f.installed && !f.selected ? "REMOVE" : f.installed && !f.installed_version.empty() && f.installed_version != f.version ? "UPDATE" : f.installed ? "INSTALLED" : f.selected ? "NEW" : "";
        if (*tag) { const float tw = wide(tag, 15, FONT_MONO, 1.4f) + 18, x = LX + 88 + w + 18; box(x, cy - 14, tw, 28, with_alpha(sel ? C_INK : C_SLATE, a)); type(x + 10, cy, tag, 15, with_alpha(C_GOLD, a), FONT_LABEL, 0, .8f); }
        type(LX + LW - 40, cy, human_bytes(f.install_size), 30, c, FONT_SEMI, 2); hit(LX, y, LW, RH, HIT_FEATURE, i);
    }
    scrollbar(LX + LW + 9, PY0, RH * shown, (float)s_feat_top, shown, n, a);
    uint64_t dl = 0, add = 0, fr = 0, biggest = 0; features_plan(dl, add, fr); const uint64_t freeb = features_disk_free(); for (const Feature& f : fs) if (f.selected && !f.installed) for (const FeaturePart& p : f.parts) biggest = std::max(biggest, p.size);
    const bool room = add + biggest <= freeb + fr || add == 0; const float y = PY0 + 2 + RH * shown; float x = LX + 34; box(LX, y, LW, 1, with_alpha(C_LINE, .34f * a));            // what it adds up to
    auto stat = [&](const char* k, const std::string& v, u32 c) { type(x, y + 24, k, 15, with_alpha(C_GREY, a), FONT_LABEL, 0, .8f); type(x, y + 52, v, 30, with_alpha(c, a), FONT_SEMI); x += 270; };
    stat("DOWNLOAD", dl ? human_bytes(dl) : "Nothing", C_CREAM); stat("DISK SPACE", add ? "+ " + human_bytes(add) : fr ? "- " + human_bytes(fr) : "No Change", C_CREAM); stat("FREE", human_bytes(freeb), room ? C_CREAM : C_GOLD); if (!room) type(x, y + 38, "Not enough space: choose less", 28, with_alpha(C_GOLD, a), FONT_SEMI);
    setup_rows(b, a); if (s_feat_sel < n && !rows[s_feat_sel].header) draw_feature(fs[rows[s_feat_sel].feat], a);
}

// ---- step 3: installing
static void draw_setup_install(float a) {
    const FeatureProgress p = features_progress(); const bool busy = features_busy(), done = !busy && p.phase == FP_DONE, failed = !busy && (p.phase == FP_FAILED || p.phase == FP_CANCELLED);
    panel(LX, PY0, LW, PH, a); panel(RX, PY0, RW, PH, a); const float x = LX + 40, w = LW - 80; float y = PY0 + 44;
    badge(x + 36, y + 36, 36, busy ? 3 : done ? 1 : 2, a); type(x + 98, y + 18, caps(busy ? (p.phase == FP_REMOVING ? "Removing" : "Installing") : done ? "All Set" : p.phase == FP_CANCELLED ? "Stopped" : "Something Went Wrong"), 50, with_alpha(C_CREAM, a), FONT_HEAVY);
    type(x + 98, y + 60, busy ? p.feature : done ? "Your features are on whenever you play" : p.step, 29, with_alpha(C_GREY, a), FONT_SEMI, 0, 0, w - 100); y += 128;
    static char bar; const float f = glide(&bar, p.total ? (float)std::min(1.0, (double)p.done / p.total) : done ? 1.0f : 0.0f, .15f); box(x, y, w, 14, with_alpha(C_SLATE, a)); if (f > 0) box(x, y, w * f, 14, with_alpha(failed ? C_MAROON : C_GOLD, a)); y += 48;
    if (p.total) type(x, y, human_bytes(p.done) + " of " + human_bytes(p.total), 30, with_alpha(C_CREAM, a), FONT_SEMI);
    std::string r; if (busy && p.phase == FP_DOWNLOADING && p.speed > 1000) { const double left = (p.total - p.done) / p.speed; r = human_bytes((uint64_t)p.speed) + "/s"; if (left > 5) r += left > 5400 ? ", about " + std::to_string((int)(left / 3600 + .5)) + " h left" : ", about " + std::to_string((int)(left / 60) + 1) + " min left"; } else if (busy) r = p.step; else if (p.features_total) r = std::to_string(p.features_done) + " of " + std::to_string(p.features_total) + " done";
    type(x + w, y, r, 28, with_alpha(C_GREY, a), FONT_SEMI, 2); y += 50;
    if (failed && !p.error.empty()) { box(x, y, 6, 84, with_alpha(C_MAROON, a)); block(x + 24, y + 8, w - 40, p.error, 29, 34, with_alpha(C_CREAM, a), FONT_SEMI, 3); }
    else if (busy) block(x, y, w, "You can leave this running. Stopping is safe: it goes on where it stopped, and finished downloads are kept.", 28, 34, with_alpha(C_CREAM, .85f * a));
    setup_rows(setup_buttons(), a);
    const std::vector<std::pair<std::string, bool>> job = features_job(); const float rx = RX + 30; type(rx, PY0 + 46, "STEPS", 42, with_alpha(C_CREAM, a), FONT_HEAVY);
    const int fit = 14, first = std::max(0, std::min((int)job.size() - fit, p.features_done - 1));                                  // done, now, still to come
    for (int i = first; i < (int)job.size() && i < first + fit; i++) { const float cy = PY0 + 116 + 44 * (i - first); const bool d = i < p.features_done, now = busy && i == p.features_done;
        if (d) tick(rx + 12, cy, 24, 4, with_alpha(C_GOLD, a)); else box(rx + 6, cy - 6, 12, 12, with_alpha(now ? C_GOLD : C_SLATE, a)); type(rx + 44, cy, (job[i].second ? "" : "Remove ") + job[i].first, 29, with_alpha(now ? C_CREAM : C_GREY, a), now ? FONT_BOLD : FONT_REGULAR, 0, 0, RW - 110); }
    if (job.empty() && done) type(rx, PY0 + 116, "Nothing to change.", 29, with_alpha(C_GREY, a), FONT_SEMI);
}

static void draw_setup(float t) {
    const std::vector<int> b = setup_buttons();                 // the chosen row can be gone: an install has ended, there is no list ...
    if ((s_setup_btn >= 0 || s_setup_step != 1 || features_load_state() == 3) && std::find(b.begin(), b.end(), s_setup_btn) == b.end()) s_setup_btn = b[0];
    const float a = t * view_k(); PY0 = 214; header(s_setup_step == 0 ? "Game Disc" : s_setup_step == 1 ? "Features" : "Install", s_setup_first ? "Welcome" : "Setup", a);
    if (s_setup_step == 0) draw_setup_disc(a); else if (s_setup_step == 1) draw_setup_features(a); else draw_setup_install(a);
    std::vector<Hint> h{{H_OK, s_setup_step == 1 && s_setup_btn < 0 ? "Turn On or Off" : "Select", 4}}; if (s_setup_step || !s_setup_first || s_launch_ok) h.push_back({H_BACK, "Back", 5}); footer(h, t, false);
}

// ---- input
static void setup_press(int id) {
    switch (id) {
    case SB_CHOOSE: s_action = ACT_IMPORT; break;
    case SB_NEXT: case SB_SKIP: setup_finish(); break;
    case SB_REFRESH: features_load_async(true); break;
    case SB_INSTALL: case SB_RETRY: features_apply(); s_setup_step = 2; s_setup_btn = SB_CANCEL; view_changed(); break;
    case SB_CANCEL: features_cancel(); break;
    case SB_PLAY: setup_finish(); s_action = ACT_PLAY; break;
    case SB_FEATURES: setup_open(1, s_setup_first); break;
    case SB_QUIT: s_action = ACT_QUIT; break;
    }
}
static void setup_nav(int key) {          // 0 up 1 down 2 left 3 right 4 ok 5 back
    const std::vector<int> b = setup_buttons();
    if (key == 5) {
        if (s_setup_step == 2) { if (!features_busy()) setup_open(1, s_setup_first); return; }
        if (s_setup_step == 1) { setup_open(0, s_setup_first); return; }
        if (s_setup_first && !s_launch_ok) return;                   // nowhere to go back to yet
        setup_finish(); return;
    }
    if (s_setup_step == 1 && s_setup_btn < 0 && features_load_state() == 2) {   // the list
        const std::vector<FeatRow> rows = feat_rows(); const int n = (int)rows.size();
        auto step = [&](int d) { for (int i = s_feat_sel + d; i >= 0 && i < n; i += d) if (!rows[i].header) { s_feat_sel = i; s_sel_t = host_time_ns(); return true; } return false; };
        if (key == 0) step(-1); else if (key == 1) { if (!step(1)) { s_setup_btn = b[0]; s_sel_t = host_time_ns(); } }
        else if (key >= 2 && key <= 4 && s_feat_sel < n && !rows[s_feat_sel].header) { const Feature& f = features()[rows[s_feat_sel].feat]; features_select(f.id, key == 2 ? false : key == 3 ? true : !f.selected); }
        return;
    }
    int i = (int)(std::find(b.begin(), b.end(), s_setup_btn) - b.begin()); if (i >= (int)b.size()) i = 0;
    if (key == 0) { if (i > 0) s_setup_btn = b[i - 1]; else if (s_setup_step == 1 && features_load_state() == 2) s_setup_btn = -1; s_sel_t = host_time_ns(); }
    else if (key == 1) { if (i + 1 < (int)b.size()) { s_setup_btn = b[i + 1]; s_sel_t = host_time_ns(); } }
    else if (key == 4) { s_setup_btn = b[i]; setup_press(b[i]); }
}
static void setup_click(const Hit& h) {
    if (h.kind == HIT_SETUP) { s_setup_btn = h.a; setup_press(h.a); return; }
    const std::vector<FeatRow> rows = feat_rows(); if (h.a >= (int)rows.size()) return;
    if (h.kind == HIT_FEATURE && !rows[h.a].header) { const Feature& f = features()[rows[h.a].feat]; features_select(f.id, !f.selected); s_feat_sel = h.a; s_setup_btn = -1; }
    if (h.kind == HIT_GROUP) {                                   // a group: all of it, or none
        bool all = true; std::vector<std::string> ids; for (const Feature& f : features()) if (f.group == rows[h.a].group) { all = all && f.selected; ids.push_back(f.id); }
        for (const std::string& id : ids) features_select(id, !all);
    }
}
