// Pictures in a school's colours (part of gs.cpp). A pack or mod can bring a folder "teams" next to its "replace" folder:
//   colors.txt   <number> <rrggbb> <rrggbb>        first and second colour of every school
//   logos.txt    <texture hash> <number>           which textures are a school's logo
//   slots.txt    <texture hash> <who> <file.png>   which textures are such a picture, and whose
// who: away, home, bat (the side at bat), pit (the side in the field), near (the school whose logo is drawn on top of it).
// A # in the file name stands for the number of the school (logo#.png: logo044.png); such pictures are shown as they are.
// who = bases: file.png is one of eight pictures, file0.png to file7.png: 1 for a runner on first, 2 on second, 4 on third.
//   ink.txt      <texture hash> <what> [from to]   bar: a picture that is a bright bar (between these parts of its width), font: lettering. Letters that stand on such a bar are drawn dark. chosen: the arrows beside what is chosen: white, on paper red like its words
// With a mod added from its disc image (mod_iso.cpp) other schools can have the same numbers. The mod's own colors.txt, logos.txt
// and logo#.png come after these, and last those in a folder "mvp27" in the folder teams of a pack: art made for the mod's schools.
// In the picture red is how much of the first colour a pixel gets, green how much of the second, blue is added as cream.
// The files are read and coloured by the worker threads (a big one takes 20 ms on a slow PC, more than a frame): those of the two schools
// that play as soon as the game knows them, which is while it still loads, the others when they are first drawn.
struct TeamPic { std::string path; bool plain = false, each = false; };
struct TeamSlot { char who; int pic; };
struct TeamSeen { float x, y; int id; u64 frame; };
static std::vector<TeamPic> s_team_pic; static std::vector<TeamSlot> s_team_slot;
static std::unordered_map<u64, InkTex> s_ink_of;                   // 1 bar, 2 lettering
static std::unordered_map<u64, s16> s_team_slot_of, s_team_logo_of;
static u32 s_team_col[512][2]; static bool s_team_col_set[512];
static TeamSeen s_team_seen[96]; static u32 s_team_seen_n = 0;
struct TeamPanel { float x0, y0, x1, y1; int id; u64 frame; }; static TeamPanel s_team_panel[8]; static u32 s_team_panel_n = 0;      // pictures of the kind "near" in this frame
struct TeamImg { std::atomic<u8> st{0}; std::vector<u32> px; int w = 0, h = 0; std::function<void(TeamImg&)> work; };       // st: 0 waiting for a worker, 1 being made, 2 ready
struct TeamTex { u32 id = 0; u64 last = 0; bool none = false; int w = 0, h = 0; std::shared_ptr<TeamImg> img; };
static std::unordered_map<u32, TeamTex> s_team_tex;              // picture << 16 | school
static std::unordered_map<u64, int> s_team_near;                 // slot and place on the screen -> the school last seen there
static void team_art_clear() { for (auto& k : s_team_tex) if (k.second.id) gpu_tex_free(k.second.id); s_team_tex.clear(); }
static std::unordered_map<u64, int> s_menu_other;                 // circle's texture -> the picture with the triangle, and the other way round
static std::vector<std::string> s_team_dirs;                       // of the mod's schools, the last one wins
static std::unordered_map<int, std::string> s_team_lib;             // a school of the mod -> its logo in a pack's folder teams/logos, found by the disc's own small picture of it
static std::string team_file(const std::string& path, int id) {      // a school's own picture: the mod's schools have theirs in other folders
    if (auto i = s_team_lib.find(id); i != s_team_lib.end() && path.find("logo#") != std::string::npos) return i->second;
    char n[8]; snprintf(n, sizeof n, "%03d", id); std::string f = path; f.replace(f.find('#'), 1, n); std::error_code ec;
    for (size_t i = s_team_dirs.size(); i-- > 0;) { const std::string g = s_team_dirs[i] + f.substr(f.find_last_of('/') + 1); if (s_art_file.count(g) || std::filesystem::exists(g, ec)) return g; }
    return f;
}
static void team_art_scan() {
    std::vector<std::string> dirs{"textures/replace"}; dirs.insert(dirs.end(), s_replace_dirs.begin(), s_replace_dirs.end());
    for (std::string& d : dirs) { size_t c = d.find_last_of("/\\"); d = (c == std::string::npos ? std::string() : d.substr(0, c + 1)) + "teams/"; }
    if (!g_mod_teams.empty()) {
        dirs.erase(std::remove(dirs.begin(), dirs.end(), g_mod_teams), dirs.end()); s_team_dirs = {g_mod_teams}; for (size_t i = 0; i < dirs.size();) if (std::find(dirs.begin(), dirs.begin() + i, dirs[i]) != dirs.begin() + i) dirs.erase(dirs.begin() + i); else i++; extern int modiso_division(); const int k = modiso_division(); for (const std::string& d : dirs) s_team_dirs.push_back(d + (k > 1 ? "mvp27-d" + std::to_string(k) : std::string("mvp27")) + "/");
        dirs.insert(dirs.end(), s_team_dirs.begin(), s_team_dirs.end());
    }
    std::map<u64, std::string> lib; s_team_lib.clear(); extern void list_dir(const char* dir, std::vector<std::string>& out);
    for (const std::string& d : dirs) { std::vector<std::string> F; list_dir((d + "logos").c_str(), F); for (auto& f : F) if (f.size() == 20) lib[std::strtoull(f.substr(0, 16).c_str(), nullptr, 16)] = d + "logos/" + f; }
    for (const std::string& d : dirs) {
        char l[512];
        if (FILE* f = fopen((d + "colors.txt").c_str(), "r")) {
            while (fgets(l, sizeof l, f)) { int n; u32 a, b; if (sscanf(l, "%d %x %x", &n, &a, &b) == 3 && n >= 0 && n < 512) { s_team_col[n][0] = a; s_team_col[n][1] = b; s_team_col_set[n] = true; } }
            fclose(f);
        }
        if (FILE* f = fopen((d + "logos.txt").c_str(), "r")) {
            while (fgets(l, sizeof l, f)) { int n; unsigned long long h; if (sscanf(l, "%llx %d", &h, &n) == 2 && n > 0 && n < 512) { s_team_logo_of[h] = (s16)n; if (d == g_mod_teams) if (auto i = lib.find(h); i != lib.end()) s_team_lib[n] = i->second; } }
            fclose(f);
        }
        if (FILE* f = fopen((d + "ink.txt").c_str(), "r")) {
            while (fgets(l, sizeof l, f)) { unsigned long long h; char w[16]; InkTex t; if (sscanf(l, "%llx %15s %f %f", &h, w, &t.a, &t.b) >= 2) { t.kind = w[0] == 'b' ? 1 : w[0] == 'n' ? 4 : w[0] == 'p' ? 5 : w[0] == 'c' ? 6 : 2; s_ink_of[h] = t; } }
            fclose(f);
        }
        if (FILE* f = fopen((d + "menus.txt").c_str(), "r")) {                   // pictures the renderer has to know: <texture hash> <1 line of the buttons, 2 main menu's logo, 3 keeps its size, 4 circle or triangle, 5 a place of the broadcast graphics, 7 the title, 8 frame of a message, 9 as 1, over the field> <4, 7: the picture that takes its place, 5: its number>
            while (fgets(l, sizeof l, f)) {
                unsigned long long h; int m; char o[200] = ""; if (sscanf(l, "%llx %d %199s", &h, &m, o) < 2 || s_ink_of.count(h)) continue;
                InkTex t; t.kind = m == 4 || m == 7 || m == 8 ? 0 : 3; t.mark = (u8)m; if (m == 5) t.a = (float)std::atoi(o); s_ink_of[h] = t;
                if (m == 4 || m == 7) { s_menu_other[h] = (int)s_team_pic.size(); s_team_pic.emplace_back(); s_team_pic.back().path = d.substr(0, d.size() - 6) + "replace/" + o; s_team_pic.back().plain = true; }
            }
            fclose(f);
        }
        if (FILE* f = fopen((d + "nav.txt").c_str(), "r")) {                    // widths of the button line's letters (hle.cpp)
            extern int g_nav_width[256], g_nav_icon, g_nav_gap;
            if (fscanf(f, "%d %d", &g_nav_icon, &g_nav_gap) == 2) { int ch, w; while (fscanf(f, "%d %d", &ch, &w) == 2) if (ch >= 0 && ch < 256) g_nav_width[ch] = w; }
            fclose(f);
        }
        if (bc_load(d)) rlog("tex", "broadcast graphics: letters from %s", d.c_str());
        if (FILE* f = fopen((d + "ball.txt").c_str(), "r")) {                   // where the ball of the loading screens turns (hle.cpp)
            extern float g_load_ball[4]; float b[4]; if (fscanf(f, "%f %f %f %f", b, b + 1, b + 2, b + 3) == 4) std::copy(b, b + 4, g_load_ball);
            fclose(f);
        }
        ahead_read((d + "ahead.txt").c_str());
        if (FILE* f = fopen((d + "slots.txt").c_str(), "r")) {
            while (fgets(l, sizeof l, f)) {
                unsigned long long h; char who[16], pic[256]; if (sscanf(l, "%llx %15s %255s", &h, who, pic) != 3) continue;
                if (!strcmp(who, "bases")) {
                    std::string p = d + pic; if (p.size() > 4) p.resize(p.size() - 4);
                    s_team_slot_of[h] = (s16)s_team_slot.size(); s_team_slot.push_back({'#', (int)s_team_pic.size()});
                    for (int i = 0; i < 8; i++) { s_team_pic.emplace_back(); s_team_pic.back().path = p + (char)('0' + i) + ".png"; s_team_pic.back().plain = true; }
                    continue;
                }
                const std::string p = d + pic; size_t k = 0; while (k < s_team_pic.size() && s_team_pic[k].path != p) k++;
                if (k == s_team_pic.size()) { s_team_pic.emplace_back(); s_team_pic.back().path = p; s_team_pic.back().each = p.find('#') != std::string::npos; s_team_pic.back().plain = s_team_pic.back().each; }
                s_team_slot_of[h] = (s16)s_team_slot.size(); s_team_slot.push_back({who[0], (int)k});
            }
            fclose(f);
        }
    }
    if (!g_mod_teams.empty()) {                                   // the bars in the schools' colours that the mod's disc has: painted wood in the menus, like the original's (menus.txt, 193)
        char l[1200]; auto bar = [&](u64 h) { if (!s_ink_of.count(h)) { InkTex t; t.kind = 3; t.mark = 5; t.a = 193; s_ink_of[h] = t; } };
        if (FILE* f = fopen((g_mod_teams + "schools.txt").c_str(), "r")) { while (fgets(l, sizeof l, f)) for (const char* k : {"d=", "e=", "l="}) if (const char* p = strstr(l, k)) if (const char* q = strchr(p, '_')) bar(std::strtoull(q + 1, nullptr, 16)); fclose(f); }
        if (FILE* f = fopen((g_mod_teams + "alias.txt").c_str(), "r")) { while (fgets(l, sizeof l, f)) { unsigned long long a, b; if (sscanf(l, "%*s %llx %llx", &a, &b) == 2) if (auto i = s_ink_of.find(b); i != s_ink_of.end() && i->second.mark == 5 && i->second.a == 193) bar(a); } fclose(f); }
    }
    for (TeamPic& p : s_team_pic) {                              // to be read into memory with the rest
        if (!p.each) { s_art_file[p.path]; continue; }
        for (int n = 1; n < 512; n++) if (s_team_col_set[n]) s_art_file[team_file(p.path, n)];
    }
    ahead_read(ART_ORDER); ahead_want(0);
    if (!s_team_slot.empty()) rlog("tex", "%zu pictures in team colours, %zu logos known", s_team_slot.size(), s_team_logo_of.size());
}
std::string gs_team_picture(int id) { for (const TeamPic& p : s_team_pic) if (p.each && p.path.find("logo#") != std::string::npos) return team_file(p.path, id); return ""; }
bool gs_team_colors(int id, u32& a, u32& b) { if (id <= 0 || id >= 512 || !s_team_col_set[id]) return false; a = s_team_col[id][0]; b = s_team_col[id][1]; return true; }       // broadcast_ee.cpp
static inline void team_art_lookup(u64 hash, s16& logo, s16& slot) {
    if (!s_team_logo_of.empty()) { auto i = s_team_logo_of.find(hash); if (i != s_team_logo_of.end()) logo = i->second; }
    if (!s_team_slot_of.empty()) { auto i = s_team_slot_of.find(hash); if (i != s_team_slot_of.end()) slot = i->second; }
}
// the two schools of the game being played and who bats, from the game's own data: false when there is no game
static bool team_art_game(int& home, int& away, bool& away_bats) {
    static const char* fix = std::getenv("MVP_TEAMS");           // replayed recordings have no game: home,away,away bats
    if (fix) { int b = 0; if (sscanf(fix, "%d,%d,%d", &home, &away, &b) == 3) { away_bats = b != 0; return true; } }
    extern u8* g_ram; if (!g_ram) return false;
    auto rd = [](u32 a) -> u32 { u32 v = 0; if (a >= 0x100000 && a < EE_RAM_SIZE - 4 && !(a & 3)) std::memcpy(&v, g_ram + a, 4); return v; };
    const u32 A = rd(rd(0x857fe8) + 4), T = rd(A + 0x14), h = rd(T), a = rd(T + 4); if (!h || !a) return false;
    home = (rd(h + 0x158) >> 1) & 0x1ff; away = (rd(a + 0x158) >> 1) & 0x1ff; away_bats = rd(A + 0x7c) == 1;
    return home > 0 && away > 0;
}
// runners on base, from the game's list of the three of them
static int team_art_bases() {
    static const char* fix = std::getenv("MVP_BASES"); if (fix) return std::atoi(fix) & 7;
    extern u8* g_ram; if (!g_ram) return 0;
    auto rd = [](u32 a) -> u32 { u32 v = 0; if (a >= 0x100000 && a < EE_RAM_SIZE - 4 && !(a & 3)) std::memcpy(&v, g_ram + a, 4); return v; };
    const u32 B = rd(0x9fd9e0); if (!B) return 0;
    int m = 0; for (int i = 0; i < 3; i++) { const u32 r = rd(B + 0x34 + 4 * i); if (r >= 0x100000 && r < EE_RAM_SIZE) m |= 1 << i; }
    return m;
}
// (simple loops over bytes, so that the compiler can do many pixels at once: 1 ms for a picture as wide as the screen)
__attribute__((optimize("O3"))) static void team_colour(u8* __restrict p, size_t n, const u32 K[3][3], bool plain) {
    if (!plain) {
        u16 k[9]; for (int i = 0; i < 9; i++) k[i] = (u16)K[i / 3][i % 3];
        for (size_t i = 0; i < n; i++) {
            const u32 r = p[i * 4], g = p[i * 4 + 1], b = p[i * 4 + 2];
            const u32 R = r * k[0] + g * k[3] + b * k[6] + 127, G = r * k[1] + g * k[4] + b * k[7] + 127, B = r * k[2] + g * k[5] + b * k[8] + 127;
            const u32 x = (R * 257 + 257) >> 16, y = (G * 257 + 257) >> 16, z = (B * 257 + 257) >> 16;          // / 255
            p[i * 4] = (u8)(x > 255 ? 255 : x); p[i * 4 + 1] = (u8)(y > 255 ? 255 : y); p[i * 4 + 2] = (u8)(z > 255 ? 255 : z);
        }
    }
    for (size_t i = 0; i < n; i++) p[i * 4 + 3] = (u8)((p[i * 4 + 3] + 1) >> 1);
}
static TeamTex& team_art_ask(int pic, int id) {                  // the picture's entry; a new one is given to the workers
    const TeamPic& p = s_team_pic[pic]; TeamTex& t = s_team_tex[(u32)pic << 16 | (u32)(id & 0xffff)];
    t.last = g_gs_frame; if (t.id || t.none || t.img) return t;
    if (p.each && id <= 0) { t.none = true; return t; }
    const std::string f = p.each ? team_file(p.path, id) : p.path;
    const bool plain = p.plain, set = id >= 0 && id < 512 && s_team_col_set[id]; const u32 c1 = set ? s_team_col[id][0] : 0x23282e, c2 = set ? s_team_col[id][1] : 0x8a9097;
    std::shared_ptr<TeamImg> m = t.img = std::make_shared<TeamImg>();
    m->work = [f, plain, c1, c2](TeamImg& t) {
        TeamImg* m = &t;
        struct Base { std::vector<u32> px; int w = 0, h = 0; };                // the picture itself stays in memory: going through the schools only colours it anew
        static std::mutex mx; static std::unordered_map<std::string, std::shared_ptr<const Base>> bases; std::shared_ptr<const Base> base;
        if (!plain) { std::lock_guard<std::mutex> l(mx); auto i = bases.find(f); if (i != bases.end()) base = i->second; }
        if (base) { m->px = base->px; m->w = base->w; m->h = base->h; }
        else if (!art_load(f, m->px, m->w, m->h)) { m->px.clear(); rlog("tex", "could not load %s", f.c_str()); }
        else if (!plain) { auto b = std::make_shared<Base>(); b->px = m->px; b->w = m->w; b->h = m->h; std::lock_guard<std::mutex> l(mx); if (bases.size() < 24) bases[f] = b; }
        static const u32 cream[3] = {255, 246, 225};
        u32 K[3][3]; for (int k = 0; k < 3; k++) { K[0][k] = (c1 >> (16 - 8 * k)) & 255; K[1][k] = (c2 >> (16 - 8 * k)) & 255; K[2][k] = cream[k]; }
        team_colour((u8*)m->px.data(), m->px.size(), K, plain);
        m->st.store(2, std::memory_order_release);
    };
    job_queue([m] { u8 none = 0; if (m->st.compare_exchange_strong(none, 1)) m->work(*m); });
    return t;
}
static bool team_art_ready(TeamTex& t) {                         // to the GPU once the workers are done with it
    if (t.id || !t.img || t.img->st.load(std::memory_order_acquire) != 2) return t.id != 0;
    if (t.img->px.empty()) t.none = true; else { t.w = t.img->w; t.h = t.img->h; t.id = gpu_tex_create(t.img->px.data(), t.w, t.h); }
    t.img.reset(); return t.id != 0;
}
static const TeamTex* team_art_tex(int pic, int id) {
    if (s_team_tex.size() > 128) for (auto i = s_team_tex.begin(); i != s_team_tex.end();) if (!i->second.img && g_gs_frame - i->second.last > 600) { if (i->second.id) gpu_tex_free(i->second.id); i = s_team_tex.erase(i); } else ++i;
    TeamTex& t = team_art_ask(pic, id);
    if (t.id || t.none || team_art_ready(t)) return t.id ? &t : nullptr;
    // not there yet (a school's logo seen for the first time in a menu). A small one is made here and now, otherwise a menu waits; in play
    // nothing is drawn for a moment. The game's own picture must not show.
    const std::shared_ptr<TeamImg> m = t.img; u8 none = 0;
    if (m && m->st.compare_exchange_strong(none, 1)) m->work(*m);
    const u64 t0 = host_time_ns(), most = s_replaying_fwd() ? 3000000000ull : in_play() ? 5000000ull : 1000000000ull;
    while (m && m->st.load(std::memory_order_acquire) != 2 && host_time_ns() - t0 < most) std::this_thread::sleep_for(std::chrono::microseconds(100));
    if (team_art_ready(t)) return &t;
    if (!t.none) s_tex_hold = true;
    return nullptr;
}
// once a frame: the pictures of a game that is about to start are asked for, and what has arrived goes to the GPU, one a frame
static void team_art_tick() {
    if (s_team_slot.empty() || !s_tex_scanned) return;
    static int H = 0, A = 0, wait = 0; int h = 0, a = 0; bool ab = false;
    if (team_art_game(h, a, ab) && (h != H || a != A)) {
        if (++wait < 3) return;                                      // (the two are set one after the other)
        H = h; A = a; wait = 0; ahead_want(1);
        for (const TeamSlot& s : s_team_slot) {
            if (s.who == '#') for (int i = 0; i < 8; i++) team_art_ask(s.pic + i, 0);
            else if (s.who != 'n') { if (s.who != 'h') team_art_ask(s.pic, a); if (s.who != 'a') team_art_ask(s.pic, h); }
        }
    }
    for (auto& k : s_team_tex) if (k.second.img && team_art_ready(k.second)) break;
}
static void team_art_draw(const GpuTexEntry& e, GpuState& st, const Vtx* v, int nv, bool held) {      // held: its own picture isn't ready yet
    float x0 = v[0].x, x1 = x0, y0 = v[0].y, y1 = y0;
    for (int i = 1; i < nv; i++) { x0 = std::min(x0, v[i].x); x1 = std::max(x1, v[i].x); y0 = std::min(y0, v[i].y); y1 = std::max(y1, v[i].y); }
    if (e.logo && v[nv - 1].a > 8) {
        // Another school was chosen in a menu: until its logo is read, the old one stays. And the panel under it was painted before the new
        // logo came by, in the old school's colours: for that one frame the old logo stays too. So logo and colours always change together.
        struct Shown { float x, y; u32 tex; u8 hsx, hsy; u16 w, h; u64 frame; }; static Shown shown[16]; static u32 n = 0;
        const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2; bool other = false; Shown* at = nullptr;
        for (const TeamPanel& p : s_team_panel) other |= p.frame == g_gs_frame && p.id && p.id != e.logo && cx > p.x0 && cx < p.x1 && cy > p.y0 && cy < p.y1;
        for (Shown& q : shown) if (q.tex && std::fabs(q.x - cx) < 3 && std::fabs(q.y - cy) < 3 && g_gs_frame - q.frame <= 4) at = &q;
        if (!held) s_team_seen[s_team_seen_n++ % 96] = {cx, cy, e.logo, g_gs_frame};
        if (held || other) {
            if (at && at->w == st.tex_w && at->h == st.tex_h) { st.tex = at->tex; st.hsx = at->hsx; st.hsy = at->hsy; at->frame = g_gs_frame; }
            else if (held) s_tex_hold = true;
            return;
        }
        if (!at) at = &shown[n++ & 15];
        *at = {cx, cy, st.tex, st.hsx, st.hsy, (u16)st.tex_w, (u16)st.tex_h, g_gs_frame};
    }
    if (e.slot < 0) return;                                    // (above: a logo that has been faded out for the next one is still drawn, on top of it)
    const TeamSlot& s = s_team_slot[e.slot]; int id = 0, home = 0, away = 0; bool ab = false;
    if (s.who == 'n') {
        int& last = s_team_near[mix64((u64)e.slot, (u64)((int)(x0 + x1) / 24) << 32 | (u32)((int)(y0 + y1) / 24))]; int best = -1;
        for (u32 k = 0; k < 96; k++) {
            const TeamSeen& q = s_team_seen[k];
            if (q.id && g_gs_frame - q.frame <= 8 && q.x > x0 - 2 && q.x < x1 + 2 && q.y > y0 - 2 && q.y < y1 + 2 && (best < 0 || q.frame >= s_team_seen[best].frame)) best = (int)k;
        }
        if (best >= 0) last = s_team_seen[best].id;
        id = last; s_team_panel[s_team_panel_n++ & 7] = {x0, y0, x1, y1, id, g_gs_frame};
    } else if (s.who != '#' && team_art_game(home, away, ab)) id = s.who == 'a' ? away : s.who == 'h' ? home : (s.who == 'b') == ab ? away : home;
    const int pic = s.who == '#' ? s.pic + team_art_bases() : s.pic;
    extern u64 g_team_ns; const u64 t0 = prof_time_ns(); const TeamTex* t = team_art_tex(pic, id); g_team_ns += prof_time_ns() - t0; if (!t) return;
    const int sx = t->w / std::max<int>(st.tex_w, 1), sy = t->h / std::max<int>(st.tex_h, 1);
    if (sx < 1 || sy < 1 || sx > 16 || sy > 16 || sx * st.tex_w != t->w || sy * st.tex_h != t->h) return;
    st.tex = t->id; st.hsx = (u8)sx; st.hsy = (u8)sy;
}

// Menus mark the chosen line with a bright bar, but the game gives only some of the words on it their other colour. Here every
// letter that ends up on such a bar becomes dark: the last thing that was painted under its middle decides.
struct InkRect { float x0, y0, x1, y1; bool bar; u8 mat = 0; };      // mat: 100 and up, what the menus' own boards are made of (scorebook.inc)
static InkRect s_ink_rect[96]; static u32 s_ink_n = 0; static u64 s_ink_frame = ~0ull;
static InkTex ink_kind(u64 hash, const std::vector<u32>& px) {     // of a texture: 0 nothing, 1 bar, 2 lettering, 3 covers what is under it
    InkTex n; if (s_ink_of.empty()) return n;
    auto i = s_ink_of.find(hash); if (i != s_ink_of.end()) return i->second;       // (one with a mark for menu_scale() has kind 3)
    u64 a = 0; for (u32 c : px) a += c >> 24; n.kind = px.size() && a / px.size() > 0x48 ? 3 : 0; return n;
}
static inline void ink_cover(float x0, float y0, float x1, float y1, float a) {               // something solid was painted there (ink_rule does the same for the rest)
    if (s_ink_frame != g_gs_frame) { s_ink_frame = g_gs_frame; s_ink_n = 0; }
    if (a >= 0x50 && x1 - x0 >= 6 && y1 - y0 >= 9) s_ink_rect[s_ink_n++ % 96] = {x0, y0, x1, y1, false};
}
// letters on paper are dark, what was gold is red there; on the painted wood they are cream
static bool ink_on(int mat, Vtx* v, int nv) {
    const Vtx& c = v[nv - 1]; const float hi = std::max(c.r, std::max(c.g, c.b)), lo = std::min(c.r, std::min(c.g, c.b)), l = .3f * c.r + .6f * c.g + .1f * c.b; float o[3] = {c.r, c.g, c.b}; const bool grey = hi - lo < .22f * hi + 2, gold = !grey && c.r >= c.g && c.g > c.b * 1.25f && c.g > .5f * c.r;
    if (mat == 110) { if (gold) o[0] = 77, o[1] = 15, o[2] = 30; else if (grey) { const float k = std::min(1.f, l / 118); o[0] = 15 + 45 * (1 - k); o[1] = 13.5f + 42 * (1 - k); o[2] = 12.5f + 38 * (1 - k); } else { const float k = std::min(1.f, 52 / std::max(l, 1.f)); for (float& q : o) q *= k; } }
    else if (grey && l < 40 || !grey && mat == 113 && !gold) o[0] = 122, o[1] = 120, o[2] = 114; else if (mat == 113 && gold) o[0] = 127, o[1] = 108, o[2] = 40; else if (grey && l < 76) o[0] = 96, o[1] = 94, o[2] = 87; else return false;
    for (int i = 0; i < nv; i++) { v[i].r = o[0]; v[i].g = o[1]; v[i].b = o[2]; } return true;
}
static bool ink_rule(const InkTex& tx, bool tme, Vtx* v, int nv, float tw) {           // true: the colours in v were changed
    if (s_ink_of.empty()) return false;
    const u8 kind = tx.kind;
    if (s_ink_frame != g_gs_frame) { s_ink_frame = g_gs_frame; s_ink_n = 0; }
    if (tme && (!kind || kind == 4 || kind == 5)) return false;       // (4: letters that stand on it go by what is below it; 5: a button of the pad)
    float x0 = v[0].x, x1 = x0, y0 = v[0].y, y1 = y0; for (int i = 1; i < nv; i++) { x0 = std::min(x0, v[i].x); x1 = std::max(x1, v[i].x); y0 = std::min(y0, v[i].y); y1 = std::max(y1, v[i].y); }
    const Vtx& c = v[nv - 1];
    if (kind == 6) {
        const float x = (x0 + x1) / 2, y = (y0 + y1) / 2; for (u32 k = s_ink_n; k-- > 0 && s_ink_n - k <= 96;) { const InkRect& r = s_ink_rect[k % 96]; if (x < r.x0 || x > r.x1 || y < r.y0 || y > r.y1) continue; if (r.mat != 110) return false; for (int i = 0; i < nv; i++) { v[i].r = 77; v[i].g = 15; v[i].b = 30; } return true; }
        return false;
    }
    if (kind == 2) {
        if (0.3f * c.r + 0.6f * c.g + 0.1f * c.b < 40 && !sb_on(g_gs_frame + 1)) return false;
        const float x = (x0 + x1) / 2, y = (y0 + y1) / 2;
        for (u32 k = s_ink_n; k-- > 0 && s_ink_n - k <= 96;) {
            const InkRect& r = s_ink_rect[k % 96]; if (x < r.x0 || x > r.x1 || y < r.y0 || y > r.y1) continue;
            if (r.mat) return ink_on(r.mat, v, nv); if (!r.bar) return false;
            for (int i = 0; i < nv; i++) { v[i].r = 6; v[i].g = 7; v[i].b = 9; }
            return true;
        }
        return false;
    }
    if (c.a < 0x50 || x1 - x0 < 6 || y1 - y0 < 9) return false;
    const float in = kind == 1 ? (y1 - y0) * 0.2f : 0;             // (bars have a soft edge)
    if (kind == 1 && (tx.a > 0 || tx.b < 1)) {                       // where the bar is solid, by the part of the picture that is shown
        int l = 0, r = 0; for (int i = 1; i < nv; i++) { if (v[i].x < v[l].x) l = i; if (v[i].x > v[r].x) r = i; }
        const float ul = tw > 0 ? v[l].u / tw : v[l].q ? v[l].s / v[l].q : 0, ur = tw > 0 ? v[r].u / tw : v[r].q ? v[r].s / v[r].q : 0;
        if (std::fabs(ur - ul) > 0.01f) { const float X0 = x0, W = x1 - x0; const float p = (tx.a - ul) / (ur - ul), q = (tx.b - ul) / (ur - ul); x0 = std::max(x0, X0 + W * std::min(p, q)); x1 = std::min(x1, X0 + W * std::max(p, q)); }
        if (x1 <= x0) return false;
    }
    { static const char* e = std::getenv("MVP_INKLOG"); static const u64 at = e ? std::atoll(e) : ~0ull; if (g_gs_frame >= at && g_gs_frame < at + 40) fprintf(stderr, "[ink] %llu cover %.0f %.0f %.0f %.0f kind %d tme %d %016llx\n", (unsigned long long)g_gs_frame, x0, y0, x1, y1, kind, tme, s_tex_entry && s_tex_entry->td ? (unsigned long long)s_tex_entry->td->hash : 0ull); }
    s_ink_rect[s_ink_n++ % 96] = {x0, y0 + in, x1, y1 - in, kind == 1}; return false;
}
