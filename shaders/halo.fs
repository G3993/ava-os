/*{
  "DESCRIPTION": "Halo — rings of light floating in black space, drawn as real 3D bands you look through: a white-hot core line, a soft coloured glow and light pulses racing around each ring. An eclipse disc can sit in the middle with a streaming corona, and dust drifts through the light. Bass swells the glow, beats send pulses around the rings, highs make the dust sparkle.",
  "CREDIT": "ShaderClaw3",
  "CATEGORIES": [
    "Generator",
    "3D",
    "Audio Reactive"
  ],
  "INPUTS": [
    { "NAME": "speed",      "LABEL": "Speed",          "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0,  "MAX": 3.0 },
    { "NAME": "rings",      "LABEL": "Rings",          "TYPE": "float", "DEFAULT": 3.0,  "MIN": 1.0,  "MAX": 6.0 },
    { "NAME": "ringSize",   "LABEL": "Size",           "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.4,  "MAX": 1.8 },
    { "NAME": "tilt",       "LABEL": "Tilt",           "TYPE": "float", "DEFAULT": 0.35, "MIN": 0.0,  "MAX": 1.0 },
    { "NAME": "spin",       "LABEL": "Spin",           "TYPE": "float", "DEFAULT": 0.5,  "MIN": 0.0,  "MAX": 2.0 },
    { "NAME": "thickness",  "LABEL": "Thickness",      "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.2,  "MAX": 3.0 },
    { "NAME": "glow",       "LABEL": "Glow",           "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0,  "MAX": 2.5 },
    { "NAME": "pulses",     "LABEL": "Pulses",         "TYPE": "float", "DEFAULT": 0.7,  "MIN": 0.0,  "MAX": 2.0 },
    { "NAME": "eclipse",    "LABEL": "Eclipse",        "TYPE": "float", "DEFAULT": 0.0,  "MIN": 0.0,  "MAX": 1.0 },
    { "NAME": "corona",     "LABEL": "Corona Rays",    "TYPE": "float", "DEFAULT": 0.6,  "MIN": 0.0,  "MAX": 2.0 },
    { "NAME": "dust",       "LABEL": "Dust",           "TYPE": "float", "DEFAULT": 0.5,  "MIN": 0.0,  "MAX": 1.5 },
    { "NAME": "hue",        "LABEL": "Color",          "TYPE": "float", "DEFAULT": 0.11, "MIN": 0.0,  "MAX": 1.0 },
    { "NAME": "hueSpread",  "LABEL": "Color Spread",   "TYPE": "float", "DEFAULT": 0.35, "MIN": 0.0,  "MAX": 1.0 },
    { "NAME": "whiteCore",  "LABEL": "White Core",     "TYPE": "float", "DEFAULT": 0.45, "MIN": 0.0,  "MAX": 1.0 },
    { "NAME": "audioReact", "LABEL": "Audio Reactivity", "TYPE": "float", "GROUP": "Audio Reactivity", "DEFAULT": 0.5, "MIN": 0.0, "MAX": 1.0 }
  ]
}*/

// sin-free hashes: TIME runs to thousands of seconds in Easel
float hash11(float p) { p = fract(p * 0.1031); p *= p + 33.33; p *= p + p; return fract(p); }
float hash21(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }
vec2  hash22(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973)); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.xx + p3.yz) * p3.zy); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21(i), hash21(i + vec2(1, 0)), f.x), mix(hash21(i + vec2(0, 1)), hash21(i + vec2(1, 1)), f.x), f.y);
}
vec3 hsv(float h, float s, float v) {
    vec3 k = clamp(abs(fract(h + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
    return v * mix(vec3(1.0), k, s);
}
// value noise that wraps every n cells along x (seamless around a circle)
float pnoise(vec2 p, float n) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    float x0 = mod(i.x, n), x1 = mod(i.x + 1.0, n);
    return mix(mix(hash21(vec2(x0, i.y)), hash21(vec2(x1, i.y)), f.x),
               mix(hash21(vec2(x0, i.y + 1.0)), hash21(vec2(x1, i.y + 1.0)), f.x), f.y);
}
mat3 rotX(float a) { float c = cos(a), s = sin(a); return mat3(1, 0, 0, 0, c, -s, 0, s, c); }
mat3 rotY(float a) { float c = cos(a), s = sin(a); return mat3(c, 0, s, 0, 1, 0, -s, 0, c); }
mat3 rotZ(float a) { float c = cos(a), s = sin(a); return mat3(c, -s, 0, s, c, 0, 0, 0, 1); }

#define MAXR 6

void main() {
    vec2 res = RENDERSIZE.xy;
    vec2 uv = (gl_FragCoord.xy - 0.5 * res) / res.y;
    float t = TIME * speed;
    float ar = audioReact;
    float bass = sqrt(clamp(audioBass, 0.0, 1.0)) * ar;
    float high = clamp(audioHigh, 0.0, 1.0) * ar;
    float lvl  = clamp(audioLevel, 0.0, 1.0) * ar;

    int nR = int(clamp(floor(rings + 0.5), 1.0, 6.0));
    float R0 = 0.68 * ringSize;
    float w  = 0.012 * thickness * (1.0 + 0.8 * bass);       // core half-width
    float wg = 0.09 * thickness * (1.0 + 1.2 * bass);        // glow width

    // each ring: its own orientation, slowly precessing; spin turns the
    // pulses around the ring
    mat3 M[MAXR];
    float Rr[MAXR];
    vec3 C[MAXR];
    for (int i = 0; i < MAXR; i++) {
        float fi = float(i);
        float tl = tilt * (0.9 + 0.5 * hash11(fi * 7.3 + 1.0));
        float pre = t * 0.07 * (0.6 + 0.6 * hash11(fi * 3.1)) + fi * 2.1;
        // rings face the camera (xy plane); tilt leans them into 3D
        M[i] = rotX(1.5708 + 1.1 * tl * cos(pre) + (fi - 0.5) * 0.45 * tilt) * rotZ(0.8 * tl * sin(pre * 0.8 + fi) + fi * 0.4 * tilt) * rotY(fi * 1.3 + t * 0.05 * spin);
        Rr[i] = R0 * (1.0 + 0.17 * fi);
        C[i] = hsv(hue - hueSpread * (fi / 5.0), 0.9, 1.0);
    }

    // camera: slow drift so the bands read as 3D from the first second
    vec3 ro = vec3(0.35 * sin(t * 0.11), 0.25 * sin(t * 0.083 + 1.0), -3.4);
    vec3 ta = vec3(0.0);
    vec3 fw = normalize(ta - ro), rt = normalize(cross(vec3(0, 1, 0), fw)), up = cross(fw, rt);
    vec3 rd = normalize(uv.x * rt + uv.y * up + 1.7 * fw);

    // eclipse disc: a black sphere at the centre that hides what's behind it
    float sR = eclipse * 0.62 * R0;
    float tHit = 1e9;
    if (sR > 0.001) {
        float b = dot(ro, rd), c = dot(ro, ro) - sR * sR, h = b * b - c;
        if (h > 0.0) tHit = -b - sqrt(h);
    }

    // march through the volume, accumulating each ring's core + glow.
    // Adaptive steps: tiny near a ring (no grain on the thin core), long
    // in empty space.
    vec3 col = vec3(0.0);
    float lightSum = 0.0;
    float tt = 0.6 + hash21(gl_FragCoord.xy + fract(t) * 17.0) * 0.02;
    for (int s = 0; s < 140; s++) {
        if (tt > 6.6 || tt > tHit) break;
        vec3 p = ro + rd * tt;
        float dmin = 1e9;
        vec3 sc = vec3(0.0); float sl = 0.0;
        for (int i = 0; i < MAXR; i++) {
            if (i >= nR) break;
            vec3 q = M[i] * p;
            float rq = length(q.xz);
            float d = length(vec2(rq - Rr[i], q.y));
            dmin = min(dmin, d);
            float a = atan(q.z, q.x);
            // light pulses racing around the ring (alternate rings go opposite ways)
            float dir = (mod(float(i), 2.0) < 0.5) ? 1.0 : -1.0;
            float ph = a * 2.0 - dir * t * (0.8 + spin * 1.6) + float(i) * 1.7;
            float pulse = pow(0.5 + 0.5 * cos(ph), 14.0) * pulses * (1.0 + 2.0 * bass);
            float shimmer = 0.75 + 0.25 * vnoise(vec2(a * 6.0 + float(i) * 9.0, t * 0.6));
            float core = exp(-d * d / (w * w));
            float halo = exp(-d / wg) ;
            vec3 rc = C[i] * (0.75 + 0.25 * cos(a + t * 0.2 + float(i)));
            vec3 hot = mix(rc, vec3(1.0, 0.98, 0.95), whiteCore);
            float cE = core * (1.0 + 3.0 * pulse) * 30.0 * shimmer;
            float hE = halo * 0.8 * glow * (1.0 + 1.5 * pulse) * shimmer;
            sc += hot * cE + rc * hE;
            sl += cE * 0.05 + hE;
        }
        float dt = clamp(dmin * 0.35, 0.002, 0.09);
        col += sc * dt;
        lightSum += sl * dt;
        tt += dt;
    }

    float discMask = 1.0;
    // eclipse: the disc stays black, with a thin bright limb and corona rays
    if (sR > 0.001) {
        // screen-space disc radius at the centre's depth
        float distC = length(ro);
        float rScr = sR / distC * 1.7;
        vec3 cDir = normalize(-ro);
        vec2 cScr = vec2(dot(cDir, rt), dot(cDir, up)) / dot(cDir, fw) * 1.7;
        vec2 d2 = uv - cScr;
        float rr = length(d2), ang = atan(d2.y, d2.x);
        float out1 = max(rr - rScr, 0.0);
        vec3 cc = hsv(hue + 0.02, 0.55, 1.0);
        float limb = exp(-out1 * out1 / 0.00004) * step(rScr, rr);
        float u = ang / 6.28318 + 0.5;
        float rays = pnoise(vec2(u * 57.0, t * 0.25), 57.0) * 0.6 + pnoise(vec2(u * 144.0, -t * 0.4 + 3.0), 144.0) * 0.4;
        rays = pow(rays, 2.2) * corona * (1.0 + 1.5 * bass);
        float fall = exp(-out1 * (4.0 - 1.5 * rays)) * step(rScr, rr);
        col += cc * (limb * 1.6 + fall * (0.12 + 0.6 * rays) * eclipse);
        // (the march already stopped at the disc, so rings behind it are hidden
        // and rings in front of it still cross it)
        discMask = smoothstep(rScr - 0.004, rScr + 0.002, rr);
    } else if (corona > 0.0) {
        // no disc: a faint starburst around the centre instead
        float rr = length(uv), ang = atan(uv.y, uv.x);
        float rays = pnoise(vec2((ang / 6.28318 + 0.5) * 44.0, t * 0.2), 44.0);
        col += hsv(hue, 0.6, 1.0) * pow(rays, 3.0) * corona * 0.05 * exp(-rr * 2.2) * (1.0 + bass);
    }

    // dust drifting through the light: lit by how much ring light is nearby
    if (dust > 0.0) {
        for (int L = 0; L < 2; L++) {
            float sc = (L == 0) ? 34.0 : 61.0;
            vec2 g = uv * sc + vec2(t * 0.15, t * 0.05) * (1.0 + float(L));
            vec2 id = floor(g), f = fract(g) - 0.5;
            vec2 o = hash22(id + float(L) * 13.0) - 0.5;
            float present = step(0.72, hash21(id * 1.7 + float(L)));
            float dd = length(f - o * 0.7);
            float tw = 0.5 + 0.5 * cos(t * (1.5 + 3.0 * hash21(id)) + hash21(id + 4.0) * 6.28);
            float spark = smoothstep(0.09, 0.0, dd) * present * (0.35 + 0.65 * tw) * (1.0 + 2.5 * high);
            col += mix(vec3(1.0), C[0], 0.4) * spark * discMask * dust * (0.04 + 1.6 * clamp(lightSum * 0.5, 0.0, 1.0));
        }
    }

    // gentle level lift, then filmic tonemap on black
    col *= 1.0 + 0.35 * lvl;
    col = 1.0 - exp(-col * 1.1);
    col = pow(col, vec3(0.95));
    gl_FragColor = vec4(col, 1.0);
}
