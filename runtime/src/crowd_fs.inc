R"(
// ---- the people in the stands (crowd.cpp). A piece is a whole row: v_stq counts seats across and inches up; v_clamp: 100 + the row's number, 1000 + how many seats + 512 times the number of the first, inches from seat to seat, which way the row runs.
// Two pictures with ten people in twelve poses and twelve more on the way between them (tools/crowd/bake.cpp): u_fanm shirt, skin, hair or cap, print; u_fanf the way it faces, shade, cover.
// u_fan: 0 home colour, 1 its second one, 2 3 the visitors', 4 the seats and how full they are, 5 home and 6 visitors: how many stand, clap, throw their arms up, are down; 7: where the visitors' block is
uniform sampler2D u_fanm, u_fanf; uniform vec4 u_fan[8]; float g_cover = 1.0;      // g_cover: how much of this dot is somebody
vec4 any4(vec2 p) { vec4 q = fract(p.xyxy * vec4(.1031, .1030, .0973, .1099)); q += dot(q, q.wzxy + 33.33); return fract((q.xxyz + q.yzzw) * q.zywx); }
float sum3(vec3 c) { return dot(c, vec3(.299, .587, .114)); }
vec3 dyed(vec3 c, float r) { float l = sum3(c); c = mix(vec3(l), c, mix(.58, .78, fract(r * 7.7))); c = c * mix(.80, 1.02, r) + mix(.045, .015, r); return c * min(1.0, .72 / max(max(c.r, max(c.g, c.b)), .01)); }      // cotton is never as strong as a colour on a screen
void fan_from(int kind, int pose, vec2 at, float lod, inout vec4 m, inout vec4 f, float k) {
    if (k <= 0.0 || at.x < .004 || at.x > .996 || at.y < .003 || at.y > .997) return; vec2 q = (vec2(float(pose), float(kind)) + at) / vec2(24.0, 11.0); m += textureLod(u_fanm, q, lod) * k; f += textureLod(u_fanf, q, lod) * k;
}
// one after the other out of a row of poses, x: 0 the first; between two of them both are drawn, so that it runs as smoothly as the picture does
void along(int first, int mids, int n, int last, float x, out int a, out int b, out float k) { x = clamp(x, 0.0, float(n + 1)); int i = min(int(x), n); a = i == 0 ? first : mids + i - 1; b = i == n ? last : mids + i; k = smoothstep(.2, .8, x - float(i)); }
int resting(float r, float slot, float kind) { float a = hash2(vec2(slot * 7.13 + r * 91.7, r * 37.3 + kind)); return a < .46 ? 0 : a < .76 ? 1 : 2; }
// one seat: colour (times cover) and cover; n: which way it looks, shade in f.z
vec4 fan(float seat, float row, vec2 q, float lod, float block, out vec4 form) {
    form = vec4(0.0); vec4 r = any4(vec2(seat + 3.0, row + 11.0)), s = any4(vec2(row + 71.0, seat + 29.0)), w = any4(vec2(seat * 3.0 + 7.0, row * 5.0 + 2.0)); if (hash2(vec2(seat * 1.7 + 5.0, row + 131.0)) > u_fan[4].w) return vec4(0.0);
    float kind = floor(r.x * 10.0); if (kind == floor(any4(vec2(seat + 2.0, row + 11.0)).x * 10.0)) kind = mod(kind + 3.0, 10.0); bool guest = s.w < block; vec4 mood = guest ? u_fan[6] : u_fan[5];
    // what he does: as the mood goes up one after the other gets up, and they sit down again the same way
    float slow = u_clock * mix(.8, 1.25, w.x) + w.y * 60.0, up = smoothstep(0.0, .10, mood.x - .04 - r.z * .90), lift = 0.0, k2 = 0.0; int a = 0, b = 0; bool arms = up > .9 && mood.z > r.w;
    if (up > .55) {
        if (arms) { float t = slow * 1.15; along(9, 16, 4, 10, 2.5 - 2.5 * cos(t * 6.2831853), a, b, k2); lift = abs(sin(t * 3.14159)) * mix(1.0, 7.0, w.z * mood.z); }
        else if (mood.y > s.x) { along(7, 14, 2, 8, 1.5 - 1.5 * cos(slow * mix(2.6, 3.7, w.z) * 6.2831853), a, b, k2); lift = .5 * sin(slow * 5.0); } else if (up < .999) along(5, 22, 2, 6, (up - .55) / .15, a, b, k2); else a = 6;
    } else if (up > .02) along(resting(r.y, floor(slow / mix(7.0, 19.0, w.w)), kind), 20, 2, 5, up / .55 * 3.0, a, b, k2);
    else if (mood.w > s.x) a = 11; else if (mood.y > s.x) along(3, 12, 2, 4, 1.5 - 1.5 * cos(slow * mix(2.6, 3.7, w.z) * 6.2831853), a, b, k2);
    else { float t = slow / mix(7.0, 19.0, w.w), e = fract(t); a = resting(r.y, floor(t), kind); b = resting(r.y, floor(t) + 1.0, kind); k2 = a == b ? 0.0 : smoothstep(.96, 1.0, e); }
    // where he is in his place: nobody sits just like the next one, and nobody sits quite still
    q.x += (r.w - .5) * 2.6; q.y -= lift; float size = mix(.95, 1.06, s.y); q /= size; float high = clamp(q.y / 50.0, 0.0, 1.6); q.x += sin(slow * .83 + w.z * 40.0) * (up > .5 ? .9 : .5) * high * high; q.y += sin(slow * 1.7) * .16 * high; if (s.z > .5) q.x = -q.x;
    vec2 at = vec2(q.x / 58.9 + .5, 1.0 - (q.y + 3.0) / 106.0); vec4 m = vec4(0.0), f = vec4(0.0); fan_from(int(kind), a, at, lod, m, f, 1.0 - k2); fan_from(int(kind), b, at, lod, m, f, k2); if (f.w < .004) return vec4(0.0);
    // the clothes
    vec3 c1 = guest ? u_fan[2].rgb : u_fan[0].rgb, c2 = guest ? u_fan[3].rgb : u_fan[1].rgb, shirt, print, cap, skin, hair, legs; bool capped = kind == 1.0 || kind == 3.0 || kind == 4.0 || kind == 9.0; float of = w.x, pale = step(.60, sum3(c1));
    if (of < (guest ? .74 : .58)) { shirt = dyed(c1, w.y); print = pale > .5 ? dyed(c2, .3) : mix(vec3(.80), dyed(c2, .8), step(.62, w.z)); }
    else if (of < .72) { shirt = vec3(.74, .75, .76) * mix(.86, 1.0, w.y); print = mix(dyed(c1, .5), vec3(.12, .13, .16), pale); }
    else if (of < .80) { shirt = dyed(c2, w.y); print = dyed(c1, .6); }
    else { shirt = w.y < .22 ? vec3(.36, .37, .39) : w.y < .38 ? vec3(.10, .105, .12) : w.y < .52 ? vec3(.12, .16, .25) : w.y < .64 ? vec3(.60, .57, .50) : w.y < .74 ? vec3(.30, .38, .48) : w.y < .82 ? vec3(.42, .17, .16) : w.y < .90 ? vec3(.22, .28, .20) : vec3(.63, .66, .70); print = shirt * .72 + .06; }
    cap = w.z < .55 ? dyed(c1, .3) : w.z < .70 ? dyed(c2, .4) : w.z < .82 ? vec3(.68) : w.z < .92 ? vec3(.09, .10, .12) : vec3(.42, .36, .26);
    float tone = s.x; skin = tone < .34 ? vec3(.80, .57, .45) : tone < .56 ? vec3(.86, .65, .53) : tone < .74 ? vec3(.68, .46, .34) : tone < .88 ? vec3(.46, .30, .215) : vec3(.29, .185, .135); float dark = step(.74, tone);
    hair = kind == 6.0 ? vec3(.48, .47, .45) : dark > .5 || s.y < .36 ? vec3(.055, .045, .042) : s.y < .70 ? vec3(.16, .10, .065) : s.y < .86 ? vec3(.40, .29, .17) : vec3(.30, .13, .07); if (capped) hair = cap;
    legs = r.y < .36 ? vec3(.145, .195, .295) : r.y < .58 ? vec3(.23, .30, .41) : r.y < .76 ? vec3(.44, .385, .29) : r.y < .90 ? vec3(.085, .09, .105) : vec3(.33, .335, .345);
    form = f; if (s.z > .5) form.x = f.w - f.x; return vec4(shirt * m.x + skin * m.y + hair * m.z + (capped ? mix(print, vec3(.80), .5) : print) * m.w + legs * max(f.w - m.x - m.y - m.z - m.w, 0.0), f.w);
}
vec3 fans(vec3 lit) {
    float iq = 1.0 / v_stq.z; vec2 q = v_stq.xy * iq; float all_ = floor(v_clamp.y - 999.5), first = floor(all_ / 512.0), count = first + all_ - first * 512.0, row = floor(v_clamp.x - 99.5), wide = v_clamp.z; vec2 e = vec2(fwidth(q.x) * wide, fwidth(q.y)); vec3 p = place(); float lod = clamp(log2(max(max(e.x, e.y), .001) * 2.717) - .35, 0.0, 5.0);
    vec3 across = vec3(cos(v_clamp.w), 0.0, sin(v_clamp.w)), front = vec3(-across.z, 0.0, across.x); float seat = floor(q.x), u = q.x - seat; vec4 f, f2, c = vec4(0.0), form = vec4(0.0);
    float next = u < .5 ? seat - 1.0 : seat + 1.0;
    // the visitors' block, seat by seat
    vec2 mid = p.xz + across.xz * ((seat + .5 - q.x) * wide), on = mid + across.xz * ((next - seat) * wide); vec4 v = u_fan[7]; vec2 l0 = v.x > 0.0 ? mid : mid.yx, l1 = v.x > 0.0 ? on : on.yx;
    float b0 = mix(.035, .90, smoothstep(v.y, v.y + 60.0, l0.x) * (1.0 - smoothstep(v.z - 60.0, v.z, l0.x)) * step(l0.y, 0.0)), b1 = mix(.035, .90, smoothstep(v.y, v.y + 60.0, l1.x) * (1.0 - smoothstep(v.z - 60.0, v.z, l1.x)) * step(l1.y, 0.0));
    if (seat >= first && seat < count) {
        vec2 at = vec2((u - .5) * wide / 58.9 + .5, 1.0 - (q.y + 3.0) / 106.0); vec4 m = vec4(0.0); fan_from(10, 0, at, lod, m, form, 1.0); c = vec4(u_fan[4].rgb * m.x + mix(mix(vec3(.30, .305, .315), vec3(.25), smoothstep(.5, 3.0, lod)), u_fan[4].rgb * .62, .55) * max(form.w - m.x, 0.0), form.w);
        // somebody in front of the seat leaves his shade on it
    }
    // (an outline looks away from us, straight into the sun: the thin bright rim it would get is taken back)
    if (next >= first && next < count) { f = fan(next, row, vec2((q.x - next - .5) * wide, q.y), lod, b1, f2); f.rgb *= mix(.62, 1.0, smoothstep(.10, .95, f.a)); c = c * (1.0 - f.a) + f; form = form * (1.0 - f.a) + f2; }
    if (seat >= first && seat < count) { f = fan(seat, row, vec2((u - .5) * wide, q.y), lod, b0, f2); f.rgb *= mix(.62, 1.0, smoothstep(.10, .95, f.a)); c = c * (1.0 - f.a) + f; form = form * (1.0 - f.a) + f2; }
    g_cover = clamp((c.a - .06) * mix(1.12, 1.35, smoothstep(2.0, 4.5, lod)), 0.0, 1.0); if (g_cover <= .02) discard; c.rgb /= c.a;      // (far away a little more than there is: thin arms and legs would fade)
    vec3 k = form.xyz / form.w; vec3 n = vec3(k.xy * 2.0 - 1.0, 0.0); n.z = sqrt(max(0.0, 1.0 - dot(n.xy, n.xy))); n = normalize(across * n.x + vec3(0.0, n.y, 0.0) + front * n.z);
    // the light: the sky from above, the sun where it stands, and what the console has worked out for this part of the stands
    vec3 sun = normalize(u_sl); float shade = k.z * 1.6, d = max(dot(n, sun), 0.0), day = u_hour == 2 ? 0.0 : u_sky > 0 ? .30 : 1.0; vec3 sky = mix(vec3(.60, .56, .50), vec3(.86, .92, 1.02), n.y * .5 + .5); vec3 lamp = normalize(front * .55 + vec3(0.0, .8, 0.0));
    vec3 li = sky * mix(.80, .62, day) + vec3(1.08, 1.0, .88) * d * .78 * day + (u_hour == 2 ? vec3(.34) * max(dot(n, lamp), 0.0) : vec3(0.0)); vec3 o = c.rgb * shade * li * lit * mix(1.52, 1.75, smoothstep(2.0, 4.5, lod)); o *= .80 + .20 * smoothstep(0.0, 26.0, q.y); o /= 1.0 + .18 * o;
    if (u_day.y > 0.0) o *= clouds(p); vec3 t = vec3(.35); vec3 a = park_then(o, t, o); if (u_day.x > 0.0 && u_hour < 2) { u_hour++; vec3 h = park_then(o, t, o); u_hour--; a = mix(a, h, u_day.x); } return a;
}
)"
