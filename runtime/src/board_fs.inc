R"(
// ---- the video board: every dot of its picture a lamp, dark between them when one stands close enough to see it. Sun and shade don't matter to it; in daylight it looks a little pale, at night it is the brightest thing out there
bool board_here(vec3 p, vec3 n) { vec2 m = vec2(1450.0) - p.xz; float d = length(m); return abs(n.y) < .35 && p.y > 200.0 && p.y < 1500.0 && d > 2400.0 && d < 5800.0 && dot(n.xz, m / d) > .25; }
vec3 board_(vec3 t) {
    vec3 p = place(); vec2 q = g_at * vec2(u_tsize) / u_hs, fw = vec2(length(vec2(dFdx(q.x), dFdy(q.x))), length(vec2(dFdx(q.y), dFdy(q.y)))); float inch = length(vec2(length(dFdx(p)), length(dFdy(p)))) / max(length(fw), 1e-5), k = inch > 9.0 ? 4.0 : inch > 4.6 ? 2.0 : 1.0; q *= k; fw *= k;
    float f = 1.0 - smoothstep(.26, .50, max(fw.x, fw.y)), w = max(fw.x, fw.y) * .5, lamp = 1.0 - smoothstep(.34 - w, .36 + w, length(fract(q) - .5)); vec3 c = t * mix(1.0, .46 + lamp * 1.35, f * .85);
    c *= 1.0 - .38 * smoothstep(.5, 4.0, float(u_new >> 5));      // (a white wall that large is turned down, as they do it: it would blind everybody)
    float night = u_hour_ == 2 ? 1.0 : u_hour_ == 1 ? .55 + .45 * u_day.x : .55 * u_day.x, l = dot(c, vec3(.299, .587, .114)); vec3 day = (mix(vec3(l), c, .90) * .90 + vec3(.034, .038, .044)) * mix(1.0, .93, u_day.y), dark = c * (1.02 + .14 * l) + vec3(.004, .005, .007);
    return min(mix(day, dark, night), vec3(1.0));
}
)"
