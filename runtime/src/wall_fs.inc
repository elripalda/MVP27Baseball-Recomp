R"(
// ---- padded walls: vinyl over foam, one pad of four feet beside the other. c: as the console has it. The seams that are painted on the picture give way to real ones; earth and grass on the foot, the marks of balls, a little shine
vec3 pads(vec3 c) {
    float n = u_mat == 43 ? 4.0 : u_mat == 42 ? 2.0 : 1.0; vec2 uv = g_at; vec3 p = place(), dx = dFdx(p), dy = dFdy(p), face = normalize(cross(dx, dy)), eye = lrow(13).xyz / lrow(13).w, v = normalize(eye - p); if (dot(face, v) < 0.0) face = -face; if (abs(face.y) > .5) return c;
    vec3 along = normalize(vec3(-face.z, 0.0, face.x)); vec2 du = vec2(dot(dx, along), dot(dy, along)), dv = vec2(dFdx(uv.x), dFdy(uv.x)); float turn = dot(du, dv) / max(dot(du, du), 1e-9), wide = clamp(1.0 / max(abs(turn) * n, 1e-5), 8.0, 4000.0), more = max(1.0, floor(wide / 76.0 + .5)); n *= more; wide /= more;      // one that is painted ten feet wide or more is several
    float x = uv.x * n, k = floor(x), f = x - k;
    float pa = length(dx), pb = length(dy), px = mix(min(pa, pb), max(pa, pb), .35);
    vec3 t = max(textureLod(u_tex, fract(uv), max(0.0, log2(px * float(u_tsize.x) / (n * wide)))).rgb, .02), plain = vec3(0.0); for (int i = 0; i < 3; i++) plain += textureLod(u_tex, fract(vec2((k + .30 + .2 * float(i)) / n, uv.y)), 0.0).rgb / 3.0; float far_ = smoothstep(1.2, 5.0, px); c *= mix(clamp(plain / t, .4, 2.6), vec3(1.0), far_);
    float u = dot(p.xz, along.xz), h = max(p.y, 0.0), side = turn < 0.0 ? -1.0 : 1.0;
    float e = min(f, 1.0 - f) * wide, dir = (f < .5 ? -1.0 : 1.0) * side, near_ = 1.0 - smoothstep(.5, 3.0, px), id = hash2(vec2(k + 3.0, floor(u / (wide * n)) + 40.0));
    float roll = exp(-e * e / 5.0), w1 = (noise(vec2(e * .55, h * .30 + id * 90.0)) - .5) * exp(-e / 6.0), w2 = noise(vec2(u * .10, h * .07 + id * 9.0)) - .5; vec3 b = normalize(face + along * (dir * roll * .85 + (f - .5) * side * .26 + w1 * .55 * near_ + w2 * .10) + vec3(0.0, w1 * .35 * near_ + (noise(vec2(u * .13 + 7.0, h * .11)) - .5) * .12, 0.0));
    vec3 s = u_hour == 2 ? normalize(face * .6 + vec3(0.0, .8, 0.0) + along * .25) : normalize(u_sl); float sunny = u_hour == 2 ? .8 : u_sky > 0 ? .35 : 1.0, l0 = .62 + .55 * sunny * max(dot(face, s), 0.0), l1 = .62 + .55 * sunny * max(dot(b, s), 0.0) + b.y * .10; float m = mix(1.0, l1 / l0, 1.0 - far_ * .7);
    float gap = .22 + px * .5; m *= 1.0 - .72 * (1.0 - smoothstep(gap * .5, gap * 1.5, e)) * min(1.0, .55 / max(px, .3)); m *= 1.0 + (id - .5) * .10;                                      // the seam, and no pad has faded just like the next one
    float foot = 4.0 + 13.0 * noise(vec2(u * .021, 3.0)) + 5.0 * noise(vec2(u * .16, 8.0)), dirt = smoothstep(foot, 0.0, h) * (.60 + .8 * (noise(vec2(u * .45, h * .8)) - .3) * (1.0 - smoothstep(.5, 1.6, px))), rain_ = noise(vec2(u * .42, h * .012 + 5.0)) - .5; m *= 1.0 + rain_ * .10 * (1.0 - far_); m *= 1.0 - .38 * exp(-h / 2.6);
    vec2 q = vec2(u / 52.0, h / 34.0), i = floor(q); float r1 = hash2(i + 17.0); if (r1 < .30 && h < 92.0) { vec2 o = (q - i - vec2(.25 + .5 * hash2(i + 3.0), .25 + .5 * hash2(i + 5.0))) * vec2(52.0, 34.0); float d = length(o * vec2(1.0, .85)); m *= 1.0 + (r1 < .12 ? .16 : -.14) * (smoothstep(1.7 + px, .9, d) - .5 * smoothstep(1.0, .3, d)) * (1.0 - far_); }      // where balls have hit it
    vec3 o = c * m; float l = dot(o, vec3(.299, .587, .114)); o = mix(o, vec3(.36, .275, .195) * (l * .9 + .10 * dot(c / t, vec3(.333))) * 1.9, clamp(dirt * .62, 0.0, .62)); o = mix(vec3(l), o, .92);
    float wet = u_sky == 3 ? u_day.z : 0.0, fr = pow(1.0 - max(dot(b, v), 0.0), 4.0); vec3 up = u_hour == 2 ? vec3(.10, .11, .13) : u_hour == 1 ? vec3(.42, .36, .36) : u_sky > 0 ? vec3(.55, .58, .62) : vec3(.42, .52, .66); o *= 1.0 - .18 * wet; o += up * fr * (.10 + .34 * wet) * (1.0 - dirt * .6) + vec3(1.0, .96, .88) * pow(max(dot(b, normalize(s + v)), 0.0), mix(22.0, 70.0, wet)) * (.050 + .12 * wet) * sunny * (1.0 - dirt);
    return max(o, vec3(0.0));
}
// a number painted across a whole piece of the wall: a board of its own shape and of a size a wall has, in the middle of that place; around it the wall is seen
void number(inout float tu, inout float tv) {
    vec2 cells = vec2(2.0, 4.0), at = g_at * cells, cell = floor(at), f = (at - cell - .5) * vec2(2.32, 1.67) + .5; if (min(f.x, f.y) < 0.0 || max(f.x, f.y) > 1.0) discard; g_at = (cell + clamp(f, .04, .96)) / cells; vec2 q = g_at * vec2(u_tsize); tu = q.x; tv = q.y;
}
// lettering, numbers and signs: between the darkest and the brightest of what is around a place there are no colours in between, only an edge, as sharp as the screen can show
ivec4 crisp(ivec4 t, float tu, float tv) {
    vec2 px = vec2(length(vec2(dFdx(tu), dFdy(tu))), length(vec2(dFdx(tv), dFdy(tv)))); float big = max(px.x, px.y); if (big > .8 || u_hs.x > 1.5) return t; vec4 q = smooth_(tu, tv); ivec2 i = ivec2(floor(vec2(tu, tv) - .5)); vec4 lo = vec4(0.0), hi = vec4(0.0); float a = 1e9, b = -1e9;
    for (int y = -1; y < 3; y++) for (int x = -1; x < 3; x++) { if ((x < 0 || x > 1) && (y < 0 || y > 1)) continue; vec4 c = vec4(fetch(i.x + x, i.y + y)); float l = dot(c.rgb, vec3(.3, .6, .1)) * step(40.0, c.a) + c.a * 1.5; if (l < a) { a = l; lo = c; } if (l > b) { b = l; hi = c; } }
    float far_ = b - a; if (far_ < 30.0) return ivec4(q + .5); if (lo.a < 40.0) lo.rgb = hi.rgb; if (hi.a < 40.0) hi.rgb = lo.rgb; float l = dot(q.rgb, vec3(.3, .6, .1)) + q.a * 1.5, at = clamp((l - a) / far_, 0.0, 1.0), w = clamp(big * .75, .05, .5); vec4 o = mix(lo, hi, smoothstep(.5 - w, .5 + w, at));
    return ivec4(mix(o, q, smoothstep(.35, .8, big)) + .5);
}
)"
