// ---------------------------------------------------------------- the settings inside the game's own menus
// Included by frontend.cpp. Options in the main menu shows our settings and the game's own pages in one list (drawn in scorebook.inc, sb_front); the pause menu has a line "Video Settings" of its own
// (bc_pause.inc). Both open the pages that F1 and the launcher have, with the same values: there is only one of each. Circle goes back to where they were opened.
std::atomic<int> g_opt_row{0}; std::atomic<bool> g_pause_video{false}; extern std::atomic<int> g_front_row, g_front_page; extern std::atomic<u64> g_sb_note_at, g_front_at;

static void menu_from(int from, const char* page) {
    extern void sb_pressed(); sb_pressed(); s_from = from; s_from_page = page; std::memset(s_tap_key, 0, sizeof s_tap_key); std::memset(s_tap_pad, 0, sizeof s_tap_pad); run_menu();
}
// The list in Options. The game goes on having its nine lines underneath and gets no buttons but "back"; for a page of its own it is led to the line and the button is pressed for it.
// True: the sticks don't count for the game either
static bool opt_line(u16& b, u16& b2, int y1, int y2) {
    extern u64 g_gs_frame; extern std::string g_page_name; extern void sb_pressed(); static bool wu = true, wd = true, wx = true; static u64 held = 0, since = 0; static int tick = 0, step = 0, seen = -1; const u64 t = host_time_ns();
    if (g_page_name != "fes_options.fel") { if (g_page_name.find("mainmenu") != std::string::npos) g_opt_row = 0; wu = wd = wx = true; tick = step = 0; s_native = -1; s_native_yes = false; return false; }
    if (g_quick || g_gs_frame + 1 - g_front_at > 6 || g_front_page != 13) { wu = wd = wx = true; return false; }
    const bool note = g_gs_frame + 1 - g_sb_note_at <= 6;
    if (s_native >= 0) {                                                 // on the way: two pictures with the button, four without, until the game has arrived
        if (!since) since = t, tick = step = 0, seen = -1; const int row = g_front_row; b = b2 = 0;
        if (t - since > 5000000000ull) { s_native = -1; s_native_yes = false; since = 0; return true; }
        const int k = tick++ % 7; static u16 key = 0;
        if (!step) { if (k == 0) { if (row == s_native) { step = 1; tick = 1; key = PAD_CROSS; } else key = (s_native - row + OPT_NATIVE) % OPT_NATIVE <= OPT_NATIVE / 2 ? PAD_DOWN : PAD_UP; } if (k < 2) b = key; return true; }
        if (step == 1) { if (tick <= 3) { b = PAD_CROSS; return true; } if (!s_native_yes) { s_native = -1; since = 0; wu = wd = wx = true; return true; } if (note) step = 2, tick = 0; return true; }
        if (step == 2) { if (tick > 20 && tick <= 23) b = PAD_DOWN; if (tick > 30 && tick <= 33) b = PAD_CROSS; if (tick > 40) { s_native = -1; s_native_yes = false; since = 0; wu = wd = wx = true; } return true; }
    }
    since = 0; if (note) { wu = wd = wx = true; return false; }               // the game asks something: that is between it and the player
    const u16 all = b | b2; const bool u = (all & PAD_UP) || y1 < 60 || y2 < 60, d = !u && ((all & PAD_DOWN) || y1 > 200 || y2 > 200), x = (all & PAD_CROSS) != 0; bool up = u && !wu, dn = d && !wd; const bool ok = x && !wx;
    if (up || dn) held = t + 380000000ull; else if ((u && wu || d && wd) && held && t > held) { held = t + 95000000ull; up = u; dn = d; } if (!u && !d) held = 0; wu = u; wd = d; wx = x;
    if (up || dn) g_opt_row = (g_opt_row + (dn ? 1 : OPT_ROWS - 1)) % OPT_ROWS;
    b &= (u16)~PAD_CROSS; b2 &= (u16)~PAD_CROSS;                            // (up and down move the game's own bar underneath, too: nobody sees it, but it makes the sound)
    if (ok) { sb_pressed(); const OptRow& r = kOptRows[g_opt_row]; if (r.native >= 0) s_native = r.native; else { b = b2 = 0; menu_from(FROM_OPTIONS, r.page); return true; } }
    return false;
}
// The pause menu's line "Video Settings" lies between Game Options (3) and Box Score (4), which the game knows as neighbours: coming down it takes the button for itself, coming up the game goes on to
// its line 3 underneath while ours is shown. True: as above
static bool pause_line(u16& b, u16& b2, int y1, int y2) {
    extern std::atomic<bool> g_pause_root; extern std::atomic<int> g_pause_row; extern std::atomic<unsigned> g_pause_dim; static bool wu = true, wd = true, wx = true, hush = false; extern bool bc_pause_open();
    if (!g_pause_root || g_quick) { if (!bc_pause_open()) g_pause_video = false; wu = wd = wx = true; hush = false; return false; }
    const u16 all = b | b2; const bool u = (all & PAD_UP) || y1 < 60 || y2 < 60, d = !u && ((all & PAD_DOWN) || y1 > 200 || y2 > 200), x = (all & PAD_CROSS) != 0, up = u && !wu, dn = d && !wd, ok = x && !wx; wu = u; wd = d; wx = x; const int row = g_pause_row; bool eat = hush;
    if (g_pause_video) { if (up) { g_pause_video = false; eat = hush = true; } else if (dn) g_pause_video = false, eat = hush = false; else if (ok) { b = b2 = 0; menu_from(FROM_PAUSE, "Display"); wx = true; return true; } else if (x || (u && wu) || (d && wd)) eat = true; }
    else if (!hush && dn && row == PAUSE_VIDEO_AFTER) { g_pause_video = true; eat = hush = true; }
    else if (!hush && dn && row == 7 && (g_pause_dim & 15) == 15) { g_pause_video = true; eat = hush = true; }      // (nothing above it can be chosen: it is the first line then)
    else if (!hush && up && row == PAUSE_VIDEO_AFTER + 1) g_pause_video = true;      // (the button goes on to the game)
    if (!u && !d && !x) hush = false; if (!eat) return false; b &= (u16)~(PAD_UP | PAD_DOWN | PAD_CROSS); b2 &= (u16)~(PAD_UP | PAD_DOWN | PAD_CROSS); return true;
}

// ---- a whole page back to its defaults
static void reset_page(int page) {
    if (page < 0 || page >= (int)s_pages.size()) return; const Settings was = g_settings, fresh; const std::string name = s_pages[page].name; g_settings = fresh; std::vector<int> v; for (Item& it : s_pages[page].items) v.push_back(it.get && it.type != IT_BUTTON && it.type != IT_INFO && it.type != IT_BIND ? it.get() : 0); g_settings = was;
    for (size_t i = 0; i < v.size(); i++) { Item& it = s_pages[page].items[i]; if (it.type == IT_BIND) { g_settings.key[it.bind] = fresh.key[it.bind]; if (it.bind < BIND_PADS) g_settings.pad[it.bind] = fresh.pad[it.bind]; } else if (it.get && it.set && !it.fixed && it.type != IT_BUTTON && it.type != IT_INFO && !(it.locked && it.on && !it.on()) && it.get() != v[i]) it.set(v[i]); }
    if (name == "Graphics") gfx_use_recommended();                          // (the quality: what suits this PC's graphics card)
    settings_changed(); apply_video(); pages_again(); toast(name + " settings are back to their defaults");
}
static void ask_reset_page() {
    const int p = s_page; if (s_view != V_PAGE || s_pages[p].kind) return; const std::string n = s_pages[p].name;
    ask("Reset " + n, "Everything on this page goes back to its default. The other pages stay as they are.", {"Reset " + n, "Keep My Settings"}, 1, [p](int i) { if (!i) reset_page(p); });
}
// tests: what the file of MVP_AUTOPRESS says, while the menu holds the game: a button of a controller, or a picture of the window
static void menu_test() {
    static const char* const ap = std::getenv("MVP_AUTOPRESS"); if (!ap || *ap != '@') return; static std::string shot; static int wait = 0; if (!shot.empty()) { if (!wait--) { screenshot_window(shot.c_str()); shot.clear(); } return; }
    const std::string f = std::string(ap + 1) + ".once"; char b[300] = {}; FILE* h = fopen(f.c_str(), "rb"); if (!h) return; fread(b, 1, sizeof b - 1, h); fclose(h); std::remove(f.c_str()); std::string s = b; if (s.rfind("SHOT ", 0) == 0) { shot = s.substr(5); wait = 1; s_pres->request_capture(); return; }
    if (const size_t k = s.find('/'); k != std::string::npos) s.resize(k); if (!s.empty() && s[0] == '!') s.erase(0, 1);
    static const std::pair<const char*, int> N[] = {{"CROSS", 0}, {"CIRCLE", 1}, {"SQUARE", 2}, {"TRIANGLE", 3}, {"SELECT", 4}, {"START", 6}, {"L1", 9}, {"R1", 10}, {"UP", 11}, {"DOWN", 12}, {"LEFT", 13}, {"RIGHT", 14}};
    for (auto& n : N) if (s == n.first) { SDL_Event e{}; e.type = SDL_CONTROLLERBUTTONDOWN; e.cbutton.button = (Uint8)n.second; e.cbutton.state = SDL_PRESSED; e.cbutton.which = s_pad ? pad_id(s_pad) : 0; SDL_PushEvent(&e); }
}
