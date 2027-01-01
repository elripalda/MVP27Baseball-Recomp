// The ticker of the Modern look, Ripalda's BottomLine (MVP27-BottomLine.psd, Layout.json): grey from edge to edge, the network's sign, the section and one line for a game. Now and then, after some
// of the innings, a card in the colors of two schools comes in on the right, a college game to come, and goes again. Everything hangs from the top line; what is below the first line stays empty. The same drawing in a game, in the pause, in the
// menus and in a dynasty. Numbers are pixels of a 4K picture (the bar from 1944 to 2160), text by its base line. How it moves is measured in a recording of the real thing: from game to game the
// words fade while the rules stay; into another section the row of all of them comes and glides on by one. The card pushes in from the right (his Motion.mp4)
struct BlPage {
    int kind = 0; std::string sect, a, b, status, line; int runs[2] = {-1, -1}; std::vector<std::array<std::string, 3>> list;       // kind 0 a game to come, 1 one that is on, 2 one that is over, 3 a headline (status: the yellow word on the right, line: the second one, only here), 4 a table (number, name, record)
    std::string key() const { std::string k = std::to_string(kind) + "|" + sect + "|" + a + "|" + b + "|" + status + "|" + line + "|" + std::to_string(runs[0]) + "," + std::to_string(runs[1]); for (auto& e : list) k += "|" + e[0] + "~" + e[1] + "~" + e[2]; return k; }
    std::string same() const { return sect + "|" + a + "|" + b + (list.empty() ? "" : "|" + list[0][0] + list[0][1]); }                         // which page it is, however the game stands
};
struct BlCard { std::string tag, when; int id[2] = {0, 0}; std::string name[2], abbr[2]; std::string pair() const { return std::to_string(id[0]) + "/" + std::to_string(id[1]); } std::string key() const { return tag + "|" + when + "|" + pair(); } };
// how a school is written in short where its name is too long: only what everybody knows it by. What isn't here goes by its letters (FIU, UNC)
static std::string bl_known(const std::string& n) {
    static const std::map<std::string, std::string> K = {{"GEORGIA TECH", "GA TECH"}, {"LOUISIANA TECH", "LA TECH"}, {"VIRGINIA TECH", "VA TECH"}, {"TENNESSEE TECH", "TENN TECH"}, {"SOUTH CAROLINA", "S CAROLINA"}, {"SOUTH ALABAMA", "S ALABAMA"}, {"SAN FRANCISCO", "SAN FRAN"}, {"MISSISSIPPI STATE", "MISS ST"}, {"APPALACHIAN STATE", "APP ST"}, {"WASHINGTON STATE", "WASH ST"}, {"SACRAMENTO STATE", "SAC ST"}, {"JACKSONVILLE STATE", "JAX ST"}, {"LONG BEACH STATE", "LONG BEACH ST"},
        {"SOUTHERN MISSISSIPPI", "SOUTHERN MISS"}, {"GEORGIA SOUTHERN", "GA SOUTHERN"}, {"LOUISIANA-LAFAYETTE", "LOUISIANA"}, {"LOUISIANA-MONROE", "UL MONROE"}, {"CAL STATE FULLERTON", "FULLERTON"}, {"CAL STATE NORTHRIDGE", "CSUN"}, {"CALIFORNIA BAPTIST", "CAL BAPTIST"}, {"GARDNER-WEBB", "G-WEBB"}, {"PRESBYTERIAN", "PC"}, {"NORTHEASTERN", "N'EASTERN"}, {"NORTHWESTERN", "N'WESTERN"}, {"NORTHWESTERN STATE", "NW STATE"}, {"NORTH CAROLINA A&T", "NC A&T"}, {"TEXAS A&M-CORPUS CHR.", "A&M-CC"}, {"PRAIRIE VIEW A&M", "PVAMU"},
        {"SOUTHEASTERN LOUISIANA", "SE LOUISIANA"}, {"SAINT MARY'S", "ST. MARY'S"}, {"SAINT JOSEPH'S", "SAINT JOE'S"}, {"LSU NEW ORLEANS", "LSU N.O."}, {"SOUTH DAKOTA STATE", "SDSU"}, {"JACKSONVILLE", "J'VILLE"}, {"ARKANSAS-LITTLE ROCK", "LITTLE ROCK"}, {"TEXAS SOUTHERN", "TX SOUTHERN"}, {"SAN DIEGO STATE", "SDSU"}, {"NORTH CAROLINA STATE", "NC STATE"}, {"UC SAN DIEGO", "UCSD"}, {"CONNECTICUT", "UCONN"}, {"GRAMBLING STATE", "GRAMBLING"}, {"THE CITADEL", "CITADEL"}, {"GEORGETOWN", "G'TOWN"}, {"SANTA CLARA", "SCU"}, {"SACRED HEART", "SHU"}};
    const auto i = K.find(n); return i == K.end() ? "" : i->second;
}
static std::string bl_school(const std::string& n) { static const std::map<std::string, std::string> L = {{"Southern Mississippi", "Southern Miss"}, {"Florida International", "FIU"}, {"Southeastern Louisiana", "SE Louisiana"}, {"Maryland Eastern Shore", "UMES"}, {"Texas A&M-Corpus Chr.", "A&M-Corpus Christi"}, {"Arkansas-Little Rock", "Little Rock"}, {"Cal State Bakersfield", "CSU Bakersfield"}, {"Cal State Northridge", "CSUN"}}; if (const auto i = L.find(n); i != L.end()) return i->second; const size_t k = n.size(); return k > 12 && !n.compare(k - 6, 6, " State") ? n.substr(0, k - 3) : n; }      // "Illinois St", as he writes it
static std::string bl_section(std::string s, const std::string& sub) {      // what stands in the place of the section
    if (s == "NCAAF") s = "CFB"; if (s == "SCORES" || s == "TODAY" || s.empty()) s = "NCAA"; if (s == "TOP 25" || sub == "TOP 25") return "NCAA T25"; if (sub.empty() || sub == "BASEBALL") return s;
    if (sub == "LEADERS") return s.size() <= 4 && std::strstr(" AVG HR RBI RUNS ERA SO WINS HITS ", (" " + s + " ").c_str()) ? "LEADERS" : s; if (sub == "BOWL GAMES") return "BOWL SEASON"; if (sub == "COLLEGE WORLD SERIES") return "CWS"; if (sub == "PLAYOFF" || sub == "PLAYOFFS" || sub == "TITLE GAME" || sub == "TITLE GAMES" || sub == "TOURNAMENTS") return s == "CFB" && sub == "PLAYOFF" ? "CFP" : s + " " + sub; return sub;
}
static void bl_pages(const std::vector<BcFeed>& feed, std::vector<BlPage>& out, std::vector<BlCard>& cards) {
    std::vector<BlPage> L; cards.clear(); for (const BcFeed& f : feed) {
        if (f.kind == 9) { if (f.games.empty()) continue; const BcScore& g = f.games[0]; BlCard c; c.tag = f.league; c.when = f.a; for (int t = 0; t < 2; t++) { c.id[t] = g.id[t]; c.name[t] = upper(g.name[t]); c.abbr[t] = upper(g.abbr[t]); } cards.push_back(c); continue; }
        const size_t two = f.league.find('\n'); const std::string s = upper(f.league.substr(0, two)), sub = two == std::string::npos ? "" : upper(f.league.substr(two + 1)); BlPage p; p.sect = bl_section(s, sub); const std::string stat = p.sect == "LEADERS" ? " " + s : "";
        if (f.kind == 3) for (const BcScore& g : f.games) {
            BlPage q = p; for (int t = 0; t < 2; t++) { (t ? q.b : q.a) = (g.rank[t] ? std::to_string(g.rank[t]) + " " : "") + bl_school(g.name[t]); q.runs[t] = g.runs[t]; } const bool over = !g.when.empty() && g.when[0] == 'F' && (g.when.size() == 1 || g.when[1] == '/'); q.kind = g.runs[0] < 0 ? 0 : over ? 2 : 1;
            if (over) q.status = g.when.size() > 1 ? "FINAL / " + g.when.substr(2) : "FINAL"; else { q.status = g.when.empty() ? "Today" : g.when; if (const size_t k = q.status.find(":00 "); k != std::string::npos && g.runs[0] < 0) q.status.erase(k, 3); } L.push_back(q);
        } else if (f.kind == 0) { p.kind = 1; p.a = f.a; p.b = f.b; p.runs[0] = f.s1; p.runs[1] = f.s2; p.status = f.status; L.push_back(p); }
        else if (f.kind == 1) { p.kind = 3; p.a = f.a; p.status = f.status.empty() ? f.right : f.status; p.line = (f.tag.empty() ? "" : f.tag + "  ") + f.line; L.push_back(p); }
        else { p.kind = 4; size_t n = 0; for (auto& e : f.list) { if (p.sect == "NCAA T25" && std::atoi(e[0].c_str()) > 15) break; if (n++ % 3 == 0 || L.empty() || L.back().kind != 4 || L.back().sect != p.sect) L.push_back(p); L.back().list.push_back({e[0], bl_school(e[1]), e[2] + (e[2].empty() ? "" : stat)}); } }
    }
    for (size_t i = 0; i + 1 < L.size(); i++) while (L[i].kind == 4 && L[i + 1].kind == 4 && L[i].sect == L[i + 1].sect && L[i].list.size() < 3 && L[i].sect != "LEADERS" && !L[i + 1].list.empty()) { L[i].list.push_back(L[i + 1].list[0]); L[i + 1].list.erase(L[i + 1].list.begin()); if (L[i + 1].list.empty()) { L.erase(L.begin() + i + 1); if (i + 1 >= L.size()) break; } }      // (they come eight at a time, here three stand side by side)
    out.clear(); std::vector<std::string> seen; for (auto& a : L) if (std::find(seen.begin(), seen.end(), a.sect) == seen.end()) { seen.push_back(a.sect); for (auto& b : L) if (b.sect == a.sect) out.push_back(b); }       // the sections in one piece each
}
// ---- the drawing
static const float BL_END = 2478, BL_COL = 402.4f; static const uint32_t BL_W = 0xf7f7f6, BL_YEL = 0xf9e736, BL_G = 0xb3b4b5;
static BcFont bl_b(float s, uint32_t rgb = BL_W) { return {"arial-bold", s, 1, 0, rgb}; } static BcFont bl_r(float s, uint32_t rgb = 0xfafaf8) { return {"helv", s, 1, 0, rgb}; } static const BcFont BL_LABEL = {"arial-bold", 50.6f, 1, 0, BL_W};
static void espn_tile(BcCanvas& c) { c.rect(144, 1944, 364, 216, 0x040405); c.rect(144, 1944, 364, 1, 0x444447); c.rect(144, 1945, 364, 1, 0x343436); BcFont L = {"marks", 63, 1, 0, 0xffffff}; const BcRun r = measure(L, "E"); L.size *= 252 / std::max(1.f, r.x1 - r.x0); const BcRun q = measure(L, "E"); c.text(L, 326 - (q.x0 + q.x1) / 2, 2003.5f + 29, "E"); }
static float bl_rule(const std::string& s) { return std::max(738.f, 530 + std::min(372.f, ink_of(BL_LABEL, s)) + 25); }      // where the rule behind the section stands: a long name pushes it on
static std::vector<float> bl_rules(const BlPage& p) { const float X = bl_rule(p.sect); if (p.kind == 1 || p.kind == 2) return {X + 594, X + 1190}; if (p.kind == 4) { std::vector<float> v; const float w = (2490 - X) / 3; for (size_t i = 1; i < p.list.size(); i++) v.push_back(X + w * i); return v; } return {}; }
static void bl_page(BcCanvas& c, const BlPage& p) {                    // the words of a page, without its section and its rules
    const float X = bl_rule(p.sect);
    if (p.kind == 1 || p.kind == 2) {                                     // who leads or has won is large, a winner yellow
        const int m = p.runs[0] - p.runs[1]; for (int t = 0; t < 2; t++) {
            const bool ahead = t ? m < 0 : m > 0; const uint32_t rgb = ahead && p.kind == 2 ? BL_YEL : BL_W; const std::string& n = t ? p.b : p.a, r = std::to_string(p.runs[t]); const float x = X + (t ? 624 : 26), right_ = X + (t ? 1164 : 566); const BcFont S = bl_b(60.9f, rgb); const float room = right_ - ink_of(S, r) - 34 - x;
            float z = ahead ? 68.4f : 53.4f; const float i = ink_of(bl_b(z), n); if (i > room) z = std::max(50.f, z * room / i); c.left(fit(bl_b(z, rgb), n, room), x, 2006.9f + 10.3f * std::max(0.f, (z - 53.4f) / 15), n); c.right(S, right_, 2012, r);
        }
        c.left(fit(bl_b(53.6f, p.kind == 2 ? 0xe2e2df : BL_W), p.status, BL_END - X - 1224), X + 1224, 2010.6f, p.status); return;
    }
    if (p.kind == 0) {                                                    // a game to come
        const BcFont V = bl_r(64.5f, BL_G), S = bl_b(57.2f, 0xf4f4f4); const float tail = 110 + ink_of(S, p.status), room = BL_END - X - 28 - tail - 122, both = ink_of(bl_b(68), p.a) + ink_of(bl_b(68), p.b), z = both > room ? std::max(48.f, 68 * room / both) : 68, base = 2019.2f - 10.3f * (68 - z) / 15; const BcFont N = bl_b(z);
        float x = X + 28; c.left(N, x, base, p.a); x += ink_of(N, p.a) + 31; c.left(V, x, base - 3, "vs"); x += ink_of(V, "vs") + 31; c.left(N, x, base, p.b); x += ink_of(N, p.b);
        const float q = std::max(X + 1110, x + 60); if (p.status != "PPD") c.poly({q, 1961.5f, q + 28.5f, 1987.5f, q, 2013.5f}, BL_YEL); c.left(S, q + 50, 2015.6f, p.status); return;
    }
    if (p.kind == 3) { const BcFont A = bl_b(53.1f), S = bl_b(53.9f, BL_YEL); c.left(A, X + 28, 2006.8f, p.a); if (!p.status.empty()) c.right(S, 2462, 2013.4f, p.status); const BcFont R = bl_r(46.7f, 0xd8d9da); std::string l = p.line; for (size_t k; ink_of(R, l) * .88f > 2462 - X - 28 && (k = l.rfind(" \x95 ")) != std::string::npos;) l.resize(k); c.left(fit(R, l, 2462 - X - 28), X + 28, 2074.1f, l); return; }      // (too long: its last part goes)
    const BcFont K = bl_r(53.4f, BL_G), N = bl_b(53.4f), R = bl_r(50, 0xc4c6c9); const float w = (2490 - X) / 3; for (size_t i = 0; i < p.list.size(); i++) { const auto& e = p.list[i]; float x = X + w * i + 28; c.text(K, x - 3, 2006.9f, e[0]); x += measure(K, e[0]).w + 13; const float rec = e[2].empty() ? 0 : ink_of(R, e[2]) + 22, room = X + w * (i + 1) - 24 - x; const BcFont M = fit(N, e[1], std::max(room - rec, room * .55f), .86f); c.left(M, x, 2006.9f, e[1]); x += ink_of(M, e[1]) + 22; if (rec > 0 && x + rec - 22 <= X + w * (i + 1) - 14) c.left(R, x, 2006.9f, e[2]); }
}
static void bl_row(BcCanvas& c, const std::vector<std::string>& s) { for (size_t i = 0; i < s.size(); i++) c.left(fit(BL_LABEL, s[i], 366), 530 + BL_COL * i, 2012.7f, s[i]); }      // the sections side by side
static const BcFont BL_NAME = {"barlow-800i", 86.3f, 1, 0, 0xfffefe};
// The names on a card, as one: whole as long as both together keep 83 percent of their width. Otherwise the longer one is written as it is known in short, and so on
void bl_names(const BlCard& g, std::string* n, float& sq) {
    static const float ROOM = 632; std::vector<std::string> way[2]; size_t at[2] = {0, 0}; for (int i = 0; i < 2; i++) {
        const std::string &f = g.name[i], known = bl_known(f), &s = g.abbr[i]; n[i] = f; way[i] = {f}; if (ink_of(BL_NAME, f) * .83f <= ROOM / 2) continue; if (!known.empty()) way[i].push_back(known); else if (f.size() > 6 && !f.compare(f.size() - 6, 6, " STATE")) way[i].push_back(f.substr(0, f.size() - 3));
        if (s.size() > 1 && ink_of(BL_NAME, way[i].back()) * .83f > ROOM / 2 && !std::strstr(" TECH STATE BAMA MISS POLY A&M USC GWEB PRES GRAM CIT MAN PEPP BELL LIND MERC UPST BING SC GU CONN SHU HOGS ZAGS ", (" " + s + " ").c_str())) way[i].push_back(s); }      // (one that has room in its half stays whole; what nobody would call a school: not at all)
    auto wide = [&](int i) { return ink_of(BL_NAME, n[i]); }; while ((wide(0) + wide(1)) * .83f > ROOM) { const bool can[2] = {at[0] + 1 < way[0].size(), at[1] + 1 < way[1].size()}; if (!can[0] && !can[1]) break; const int i = can[0] && (!can[1] || wide(0) >= wide(1)) ? 0 : 1; n[i] = way[i][++at[i]]; }
    sq = std::min(1.f, ROOM / (wide(0) + wide(1)));
}
static void bl_card(BcCanvas& c, const BlCard& g) {
    extern bool gs_team_colors(int, uint32_t&, uint32_t&); const BcFont& N = BL_NAME; static const BcFont A = {"barlow-800i", 45.3f, 1, 0, 0xf5d079}, T = {"barlow-700", 39, 1, 40, 0xd8d9da}, W = {"barlow-700", 50.1f, 1, 19, BL_YEL};
    BcTeam t[2]; for (int i = 0; i < 2; i++) { t[i].id = g.id[i]; gs_team_colors(g.id[i], t[i].c1, t[i].c2); } const uint32_t a = clear_of_dark(t[0].c1), b = clear_of_dark(t[1].c1);
    std::string n[2]; float sq = 1; bl_names(g, n, sq); const float over = std::max(0.f, ink_of(N, n[0]) * sq - 316) - std::max(0.f, ink_of(N, n[1]) * sq - 316);      // so far the word between them gives way to the right
    c.rect(2520, 1944, 1320, 216, 0x131316); for (int i = 0; i < 105; i++) { const float k = 1 - (i + .5f) / 105; c.rect(2520 + i * 4.f, 1944, 4, 216, a, k * .98f); c.rect(3840 - (i + 1) * 4.f, 1944, 4, 216, b, k * .98f); }      // both colors, dark in the middle
    put_logo(c, logo_for(t[0], a, true), 2686, 2047, 236, 174, 1); put_logo(c, logo_for(t[1], b, true), 3671, 2047, 234, 174, 1); BcFont Q = N; Q.aspect *= sq; c.right(Q, 3138 + over, 2031.3f, n[0]); c.centre(A, 3182 + over, 2017.8f, "AT"); c.left(Q, 3226 + over, 2031.3f, n[1]);
    c.right(fit(T, g.tag, 310), 3151, 2089.7f, g.tag); c.rect(3178, 2054, 4, 48, 0x8c8f94); c.left(W, 3211, 2093.6f, g.when);
    c.rect(2521, 1944, 4, 216, 0xeae8e2);
}
// ---- what is shown when, in ms. From game to game: the old words go, nothing for half a second, the new ones come. To the next section: so long until the row comes, glides, goes
enum { BL_PAGE, BL_GAME, BL_SECT }; static const float BL_IN = 820, BL_GAME_T = 1150, BL_SECT_T = 3750, BL_CARD_T = 500;
static struct { std::vector<BlPage> L; std::vector<BlCard> C; size_t at = 0; int ph = BL_GAME; double t0 = 0, last = -1e9, looked = -1e9, push = -1e9, asked = -1e9, out = -1, second = 1e18, until = 0, grey = -1e9, full = 0; BlPage now, old; bool first = true, want = false; std::vector<std::string> row; BlCard card, gone; bool has = false, had = false; size_t next = 0; } BL;
static double bl_time(const BlPage& p) { static const bool fast = std::getenv("MVP_BLFAST") != nullptr; if (fast) return 500; return p.kind == 4 ? 4600 : p.kind == 3 ? 6000 : 3600; }
static void bl_next_card(double t) { if (BL.C.empty()) return; for (size_t i = 0; i < BL.C.size(); i++) { const BlCard& c = BL.C[(BL.next + i) % BL.C.size()]; if (BL.has && c.pair() == BL.card.pair() && BL.C.size() > 1) continue; if (BL.has && c.key() == BL.card.key()) return; BL.gone = BL.card; BL.had = BL.has; BL.card = c; BL.has = true; BL.push = BL.asked = t; BL.out = -1; BL.next = (BL.next + i + 1) % BL.C.size(); return; } }
// The card on the right. In a game one is due after every fourth half inning or so (the first after the first or the second inning): it comes when the next half has begun, stays 20 to 26 seconds, in the
// longer case with a second one after the first. Without a game it goes by the time. calm: the left side stands still for a while
static void bl_guest(double t, bool calm) {
    const BcGame& g = g_bc; const bool game = g.on && g.phase > 1 && g.phase < 10; static uint32_t match = 0, half = 0; static int due = 0; const int seed = g.team[0].id * 5 + g.team[1].id; bool may = calm;
    if (game) {
        if (match != g.match) { match = g.match; half = g.half_at; due = 2 + (seed + (int)g.match) % 3; BL.want = false; } if (g.half_at != half) { half = g.half_at; const int n = g.half_inn * 2 + g.half_bot - 1; if (half && n >= due) { BL.want = true; due = n + 3 + (seed + n) % 3; } }
        may = calm && !g.paused && !g.replay && ((s_up.bug.v >= 1 && g.phase > 3 && !g.between) || (g.between && g.clock - g.half_at > 480));      // (not while a board stands there)
    } else { static double seen = -1e9; if (!BL.has && t - seen > 6000) { BL.grey = std::max(BL.grey, t - 35000); BL.want = false; } seen = t; if (!BL.has && t - BL.grey > 55000) BL.want = true; }      // (a page has just come: gray for 20 seconds at least)
    if (BL.want && !BL.has && may && !BL.C.empty()) { static int turn = 0; const bool two = turn++ % 2 == 0 && BL.C.size() > 1; BL.had = false; bl_next_card(t); if (BL.has) { BL.want = false; BL.second = two ? t + 13000 : 1e18; BL.until = t + (two ? 26000 : 20000); } }
    else if (BL.has && BL.out < 0 && calm && t > BL.second) { bl_next_card(t); BL.second = 1e18; } else if (BL.has && BL.out < 0 && calm && t > BL.until) BL.out = t;
    { static const bool log = std::getenv("MVP_BCLOG"); static std::string told; if (const std::string w = !BL.has ? "" : BL.out >= 0 ? "out" : BL.card.key(); log && told != w) { told = w; if (!w.empty()) fprintf(stderr, "[bc] tick %u: guest card %s, inning %d %s\n", g.clock, w.c_str(), g.inning, g.bottom ? "bottom" : "top"); } }
    if (BL.has && BL.out >= 0 && t - BL.out >= BL_CARD_T) { BL.has = BL.had = false; BL.out = -1; BL.grey = t; }
}
static void tickerline(const std::vector<BcFeed>& feed, float up, float a, float kx, float ky, float floor = 1080) {
    if (classic() && floor > 1079) { cl_ticker(feed, up, a, kx, ky); return; }
    if (up <= 0) return; const double t = gate_ms(); const float y = floor - TICK_H + (TICK_H + 4) * (1 - out3(up)), H = TICK_H; box(solid_(70, 0x1c1c1d), 0, y, 1920, H + 2, a); box(solid_(71, 0x3f3f42), 0, y, 1920, 1, a);
    auto sign = [&] { box(solid_(70, 0x1c1c1d), 0, y + 1, 72, H, a); piece(picture(75, "espn", 2, 144, 1944, 364, 216, kx, ky, [&] { return [=](BcCanvas& c) { espn_tile(c); }; }), 72, y, kx, ky, a); }; if (feed.empty()) { sign(); return; }
    if (up < .1f) { BL.L.clear(); BL.C.clear(); BL.at = BL.next = 0; BL.ph = BL_GAME; BL.first = true; BL.t0 = t + 250 - BL_IN; BL.has = BL.had = false; BL.out = -1; BL.grey = t; } else if (t - BL.last > 400 && BL.last > 0) { BL.t0 += t - BL.last; BL.push += t - BL.last; BL.asked += t - BL.last; BL.second += t - BL.last; BL.until += t - BL.last; BL.grey += t - BL.last; if (BL.out >= 0) BL.out += t - BL.last; } if (up < 1) BL.full = t; BL.last = t;      // (it goes on where it was)
    if (BL.L.empty() || t - BL.looked > 500) {                            // the games go on: the same page, with what is new on it
        BL.looked = t; std::vector<BlPage> L; bl_pages(feed, L, BL.C); if (L.empty()) { sign(); return; } if (!BL.L.empty()) { const std::string me = BL.L[BL.at].same(); size_t best = L.size(); auto far = [&](size_t i) { return std::max(i, BL.at) - std::min(i, BL.at); }; for (size_t i = 0; i < L.size(); i++) if (L[i].same() == me && (best == L.size() || far(i) < far(best))) best = i; if (best < L.size()) BL.at = best; }
        BL.L.swap(L); if (BL.at >= BL.L.size()) BL.at = 0; BL.now = BL.L[BL.at]; BL.next = BL.C.empty() ? 0 : BL.next % BL.C.size();
    }
    const double e_ = t - BL.t0; if (BL.ph != BL_PAGE && e_ >= (BL.ph == BL_GAME ? BL_GAME_T : BL_SECT_T)) { BL.t0 = t; BL.ph = BL_PAGE; BL.first = false; }
    else if (BL.ph == BL_PAGE && e_ >= bl_time(BL.now) && BL.L.size() > 1 && t - BL.push > BL_CARD_T + 200 && BL.out < 0) {
        BL.old = BL.now; BL.at = (BL.at + 1) % BL.L.size(); BL.now = BL.L[BL.at]; BL.t0 = t; if (BL.now.sect == BL.old.sect) BL.ph = BL_GAME; else { BL.ph = BL_SECT; std::vector<std::string> S; for (auto& p : BL.L) if (S.empty() || S.back() != p.sect) S.push_back(p.sect); size_t k = 0; while (k < S.size() && S[k] != BL.now.sect) k++; BL.row = {BL.old.sect}; const size_t n = std::min<size_t>(BL.has ? 5 : 8, S.size() < 5 ? S.size() - 1 : S.size()); for (size_t i = 0; i < n; i++) BL.row.push_back(S[(k + i) % S.size()]); }
    }
    bl_guest(t, BL.ph == BL_PAGE && t - BL.t0 > 900 && (BL.L.size() < 2 || bl_time(BL.now) - (t - BL.t0) > 1200) && t - BL.full > 1500 && t - BL.push > BL_CARD_T);
    const float e = (float)(t - BL.t0); const bool sect = BL.ph == BL_SECT;
    // the pictures: two for the words, two for the section, one for the row, two for the cards
    static int slot = 0; static std::string held[2]; auto words = [&](const BlPage& p) -> const BcTex& { const std::string id = p.same(); int s = held[0] == id ? 0 : held[1] == id ? 1 : -1; if (s < 0) { s = slot ^= 1; held[s] = id; } const BlPage P = p; return picture(78 + s, "p" + p.key(), 2, 508, 1944, 2012, 216, kx, ky, [&] { return [=](BcCanvas& c) { bl_page(c, P); }; }); };
    static int cslot = 0; static std::string cheld[2]; auto card = [&](const BlCard& g) -> const BcTex& { const std::string id = g.key(); int s = cheld[0] == id ? 0 : cheld[1] == id ? 1 : -1; if (s < 0) { s = cslot ^= 1; cheld[s] = id; } const BlCard G = g; return picture(76 + s, "c" + id, 2, 2520, 1944, 1320, 216, kx, ky, [&] { return [=](BcCanvas& c) { bl_card(c, G); }; }); };
    auto put = [&](const BlPage& p, float al, float dx) { const BcTex& P = words(p); if (P.id && P.now && al > 0) piece(P, TICK_X + dx, y, kx, ky, a * al); };
    const BcTex& R = picture(72, "rule", 2, 0, 0, 12, 216, kx, ky, [&] { return [=](BcCanvas& c) { c.rect(4, 0, 3.3f, 216, 0xa0a0a0); }; }); auto rule = [&](float x, float y0, float h, float v, float al = 1) { if (v <= 0 || x < 508.5f || x > 3834) return; const float q = std::round((x - 4) / 2 * kx) / kx; piece(R, q, y, kx, ky, a * al, 0, (y0 - 1944) / 216, 1, (y0 - 1944 + h * std::min(1.f, v)) / 216); };      // v: so much of it from its upper end on
    static int nslot = 0; static std::string nheld[2]; auto name = [&](const std::string& s, float al) { int i = nheld[0] == s ? 0 : nheld[1] == s ? 1 : -1; if (i < 0) { i = nslot ^= 1; nheld[i] = s; } const BcTex& P = picture(73 + i, "s" + s, 2, 508, 1944, 420, 216, kx, ky, [&] { return [=](BcCanvas& c) { bl_row(c, {s}); }; }); if (P.id && P.now && al > 0) piece(P, TICK_X, y, kx, ky, a * al); };
    const float X = bl_rule(BL.now.sect), gone = 1 - ramp1(e, 0, sect ? 150 : 280), from = sect ? 3450 : BL_IN, come = BL.ph == BL_PAGE ? 1 : ramp1(e, from, from + (sect ? 300 : 330)), dx = -8.8f * (1 - come) * (1 - come); const std::vector<float> now = bl_rules(BL.now), old = BL.first ? std::vector<float>() : bl_rules(BL.old);
    if (BL.ph != BL_PAGE && !BL.first && gone > 0) put(BL.old, gone, 0); if (come > 0) put(BL.now, come, dx); else words(BL.now);       // (painted before it is due)
    if (BL.ph == BL_PAGE && bl_time(BL.now) - e < 1500 && BL.L.size() > 1) words(BL.L[(BL.at + 1) % BL.L.size()]);
    if (!sect) {                                                          // the rules both pages have stay
        const float in = BL.first ? come : 1; name(BL.now.sect, in); rule(X, 1960, 138, in); auto has = [](const std::vector<float>& v, float x) { for (float q : v) if (std::fabs(q - x) < 1) return true; return false; }; for (float x : now) rule(x, 1962, 58, BL.ph == BL_PAGE || (!BL.first && has(old, x)) ? 1 : come, .92f); if (BL.ph == BL_GAME && !BL.first) for (float x : old) if (!has(now, x)) rule(x, 1962, 58, gone, .92f);
    } else {
        name(BL.now.sect, 0); const float w = 1 - ramp1(e, 100, 300); rule(bl_rule(BL.old.sect), 1960, 138, w); for (float x : old) rule(x, 1962, 58, w, .92f); rule(X, 1960, 138, ramp1(e, 3450, 3700)); for (float x : now) rule(x, 1962, 58, ramp1(e, 3450, 3700), .92f);
        const std::vector<std::string> S = BL.row; std::string k = "r"; for (auto& s : S) k += "|" + s; const float W = 402.4f * S.size() + 30, q = ramp1(e, 1650, 2500), g = BL_COL * (1 - (1 - q) * (1 - q)), in = ramp1(e, 850, 1200), rest = 1 - ramp1(e, 2700, 3050); const BcTex& P = picture(5400, k, 2, 508, 1944, W, 216, kx, ky, [&] { return [=](BcCanvas& c) { bl_row(c, S); }; });
        if (e < 850 || !P.now) name(e < 2700 ? BL.old.sect : BL.now.sect, 1); else if (e < 3100) { const float u = BL_COL / W; auto part = [&](size_t i, float al) { const float u0 = u * i, u1 = i + 1 == S.size() ? 1 : u * (i + 1); if (P.id && al > 0) piece(P, TICK_X - g / 2, y, kx, ky, a * al, u0, 0, u1, 1); }; part(0, 1); if (S.size() > 1) part(1, in); for (size_t i = 2; i < S.size(); i++) part(i, in * rest); for (size_t i = 1; i < S.size(); i++) rule(507.7f + BL_COL * i - g, 1958, 154, std::min(ramp1(e, 850, 1150), 1 - ramp1(e, 2750, 3100))); } else name(BL.now.sect, 1);
    }
    sign();
    if (BL.has) {                                                         // the card slides in over the grey (or over the one before it), its white line in front, and out the same way
        const float p = soft((float)std::min(1., (t - BL.push) / BL_CARD_T)), q = BL.out >= 0 ? soft((float)std::min(1., (t - BL.out) / BL_CARD_T)) : 0, x = 1260 + 660 * std::max(1 - p, q); const BcTex& N = card(BL.card); const bool ready = N.id && N.now; if (!ready && t - BL.push < 400 && t - BL.asked < 3000) BL.push = t;
        if (BL.had && (p < 1 || !ready)) { const BcTex& O = card(BL.gone); if (O.id) piece(O, 1260, y, kx, ky, a, 0, 0, std::min(1.f, (x - 1260) / 660), 1); } if (ready) piece(N, x, y, kx, ky, a, 0, 0, std::min(1.f, 1 - (x - 1260) / 660), 1);
    }
}
