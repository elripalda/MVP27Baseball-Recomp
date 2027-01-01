#version 450
layout(push_constant) uniform Q { vec4 rect; vec4 uv; vec4 p0; ivec4 p1; } q;   // p0: src.xy dst.xy; p1.x mode
layout(set = 0, binding = 1) uniform sampler2D u_tex;
layout(location = 0) in vec2 v_uv; layout(location = 0) out vec4 o;
float cw(float x) { x = abs(x); return x < 1.0 ? 1.5*x*x*x - 2.5*x*x + 1.0 : x < 2.0 ? -0.5*x*x*x + 2.5*x*x - 4.0*x + 2.0 : 0.0; }
void main() {
    vec2 u_src = q.p0.xy, u_dst = q.p0.zw; int u_mode = q.p1.x;
    if (u_mode == 2) {
        vec2 p = v_uv * u_src - 0.5; vec2 f = fract(p); ivec2 b = ivec2(floor(p));
        vec3 acc = vec3(0.0); float ws = 0.0;
        for (int j = -1; j <= 2; j++) for (int i = -1; i <= 2; i++) {
            float w = cw(float(i) - f.x) * cw(float(j) - f.y);
            ivec2 c = clamp(b + ivec2(i, j), ivec2(0), ivec2(u_src) - 1);
            acc += w * texelFetch(u_tex, c, 0).rgb; ws += w;
        }
        o = vec4(acc / ws, 1.0);
    } else if (u_mode == 3) {                              // shrinking (present_gl.cpp)
        vec2 s = max(u_src / u_dst, vec2(1.0)), p = v_uv * u_src - 0.5; ivec2 lo = ivec2(ceil(p - 2.0 * s)), hi = min(ivec2(floor(p + 2.0 * s)), lo + 15), top = ivec2(u_src) - 1;
        vec3 acc = vec3(0.0); float ws = 0.0;
        for (int j = lo.y; j <= hi.y; j++) {
            float wy = cw((float(j) - p.y) / s.y); vec3 row = vec3(0.0); float wr = 0.0;
            for (int i = lo.x; i <= hi.x; i++) { float w = cw((float(i) - p.x) / s.x); row += w * texelFetch(u_tex, clamp(ivec2(i, j), ivec2(0), top), 0).rgb; wr += w; }
            acc += row * wy; ws += wr * wy;
        }
        o = vec4(clamp(acc / ws, 0.0, 1.0), 1.0);
    } else o = vec4(texture(u_tex, v_uv).rgb, 1.0);
}
