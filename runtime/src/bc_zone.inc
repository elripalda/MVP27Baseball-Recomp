// At the strike zone: where the pitch crossed it, as MLB The Show marks it (a ball is a hollow ring, a strike a filled circle). It stands over the picture, in front of the batter. Where the zone
// and the pitch are on the screen comes from the game's own camera (broadcast_ee.cpp: g.zone_at, g.mark_at)
// And how a swing was: words for the card with the strike zone (tracker, cl_tracker). kind: 0 plain, 1 perfect, 2 good, 3 early, late or worse
static struct { std::mutex mx; int kind = 0; std::string text; bool fresh = false; double own = -1e9; } s_fb;      // own: when somebody else than the usual swing has spoken last
static double gate_ms();
static void feedback_say(int kind, const std::string& text) { std::lock_guard<std::mutex> l(s_fb.mx); static const char* const W[4] = {"", "Perfect", "Good Timing", "Late"}; s_fb.kind = std::min(3, std::max(0, kind)); s_fb.text = text.empty() ? W[s_fb.kind] : text; s_fb.fresh = true; }
void bc_swing_feedback(int kind, const char* text, float) { if (!g_settings.swing_feedback) return; { std::lock_guard<std::mutex> l(s_fb.mx); s_fb.own = gate_ms(); } feedback_say(kind, text ? text : ""); }
bool bc_swing_said(int& kind, std::string& text) { std::lock_guard<std::mutex> l(s_fb.mx); if (!s_fb.fresh) return false; s_fb.fresh = false; kind = s_fb.kind; text = s_fb.text; return true; }
// the usual swing: how: -2 far too early, -1 early, 0 right, 1 late, 2 far too late; Perfect only if the ball was hit hard as well
void bc_swing_usual(int how, int exit) { if (!g_settings.swing_feedback) return; { std::lock_guard<std::mutex> l(s_fb.mx); if (gate_ms() - s_fb.own < 2500) return; } static const char* const W[5] = {"Very Early", "Early", "Good", "Late", "Very Late"}; const bool best = !how && exit >= 95; feedback_say(best ? 1 : how ? 3 : 2, std::string("Swing Timing, ") + (best ? "Perfect" : W[std::min(2, std::max(-2, how)) + 2])); }
// ---- the mark: 100 x 100 around 50, 50, its edge at 40
static void zone_mark(BcCanvas& c, bool strike) {
    for (int i = 5; i > 0; i--) { const float R = 41 + i * 1.6f; c.round(50 - R, 52 - R, 2 * R, 2 * R, R, 0x000000, .07f); }
    if (strike) { c.circle(50, 50, 43, 0x101012); c.circle(50, 50, 38.5f, 0xfafafa); c.circle(50, 50, 34, 0xf6df2c); }
    else { auto ring = [&](float R, float r, uint32_t rgb) { std::vector<float> q; for (int i = 0; i <= 64; i++) { const float w = i * .09817477f; q.push_back(50 + R * std::cos(w)); q.push_back(50 + R * std::sin(w)); } for (int i = 64; i >= 0; i--) { const float w = i * .09817477f; q.push_back(50 + r * std::cos(w)); q.push_back(50 + r * std::sin(w)); } c.poly(q, rgb); }; ring(43, 25.5f, 0x101012); ring(38.5f, 30, 0xfafafa); }
}
static uint32_t s_marked = 0; bool bc_marked() { return g_bc.on && s_marked && g_bc.clock - s_marked < 12; }       // our mark is on the screen: the game's own ring goes (gs.cpp), never before
static void zone_marks(float a, bool room, float kx, float ky) {
    const BcGame& g = g_bc; const uint32_t now = g.clock; char k[80];
    {   // the mark: there with the call, until the next pitch is let go or the picture cuts away
        static float x = 0, y = 0, r = 0; static BcFade f; static uint32_t since = 0; static int kind = 0; const bool on = room && g.mark && !g.replay && !g.paused && now - g.mark_on < 170; if (on) { if (g.mark_on != since) { since = g.mark_on; f.v = 0; kind = g.mark; } x = g.mark_at[0] * 1920; y = g.mark_at[1] * 1080; r = std::min(34.f, std::max(11.f, g.mark_at[2] * 1920)); } f.go(now, on, 8); if (!room || g.replay || g.paused) f.v = 0;
        if (f.v > 0 && x > 0 && x < 1920 && y > 0 && y < 1080) { const float z = std::round(r * 1.25f * kx) / kx, pop = on ? 1 + .7f * (1 - ease(f.v)) : 1; snprintf(k, sizeof k, "%d %.0f", kind, z * kx); const BcTex& t = picture(26 + (kind == 2), k, 50 / z, 0, 0, 100, 100, kx, ky, [&] { const bool s = kind == 2; return [=](BcCanvas& c) { zone_mark(c, s); }; }); if (t.id && t.now) { const float w = t.w / kx * pop, h = t.h / ky * pop; s_q.push_back({t.id, t.w, t.h, x - w / 2, y - h / 2, w, h, 0, 0, 1, 1, std::min(1.f, f.v * 1.5f) * a}); s_marked = now; } }
    }
}
