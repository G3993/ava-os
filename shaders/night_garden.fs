/*{
  "DESCRIPTION": "Night Garden — a real 3D garden at night, lit only by what moves through it. Small winged sprites of light fly between the flowers, leaving sparkle dust that hangs and falls; every flower they pass lights up from inside and slowly dims again. A spider web strung with hundreds of dew drops catches their light, pollen lanterns drift down through the dark, and a cluster of red mushrooms sits on the ground. Bass swells the glow, highs make the dew twinkle.",
  "CREDIT": "ShaderClaw3",
  "CATEGORIES": [
    "Generator",
    "3D",
    "Audio Reactive"
  ],
  "INPUTS": [
    { "NAME": "speed",      "LABEL": "Speed",            "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 3.0 },
    { "NAME": "sprites",    "LABEL": "Sprites",          "TYPE": "float", "DEFAULT": 4.0,  "MIN": 1.0, "MAX": 6.0 },
    { "NAME": "trail",      "LABEL": "Sparkle Trail",    "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "glow",       "LABEL": "Glow",             "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 2.5 },
    { "NAME": "flowers",    "LABEL": "Flowers",          "TYPE": "float", "DEFAULT": 0.7,  "MIN": 0.0, "MAX": 1.0 },
    { "NAME": "bloom",      "LABEL": "Flower Light",     "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 2.5 },
    { "NAME": "web",        "LABEL": "Web",              "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "dew",        "LABEL": "Dew",              "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 2.5 },
    { "NAME": "mushrooms",  "LABEL": "Mushrooms",        "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "pollen",     "LABEL": "Pollen Lanterns",  "TYPE": "float", "DEFAULT": 0.7,  "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "camOrbit",   "LABEL": "Camera Orbit",     "TYPE": "float", "DEFAULT": 0.0,  "MIN": 0.0, "MAX": 1.0 },
    { "NAME": "camDrift",   "LABEL": "Camera Drift",     "TYPE": "float", "DEFAULT": 0.6,  "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "camHeight",  "LABEL": "Camera Height",    "TYPE": "float", "DEFAULT": 0.35, "MIN": 0.0, "MAX": 1.0 },
    { "NAME": "zoom",       "LABEL": "Zoom",             "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.5, "MAX": 2.5 },
    { "NAME": "hue",        "LABEL": "Color",            "TYPE": "float", "DEFAULT": 0.62, "MIN": 0.0, "MAX": 1.0 },
    { "NAME": "hueSpread",  "LABEL": "Color Spread",     "TYPE": "float", "DEFAULT": 0.5,  "MIN": 0.0, "MAX": 1.0 },
    { "NAME": "night",      "LABEL": "Night Blue",       "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "audioReact", "LABEL": "Audio Reactivity", "TYPE": "float", "GROUP": "Audio Reactivity", "DEFAULT": 0.5, "MIN": 0.0, "MAX": 1.0 }
  ]
}*/

// sin-free hashes: TIME runs to thousands of seconds in Easel
float hash11(float p) { p = fract(p * 0.1031); p *= p + 33.33; p *= p + p; return fract(p); }
float hash21(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }
vec2  hash22(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973)); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.xx + p3.yz) * p3.zy); }
vec3  hash31(float p) { vec3 p3 = fract(vec3(p) * vec3(0.1031, 0.1030, 0.0973)); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.xxy + p3.yzz) * p3.zyx); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21(i), hash21(i + vec2(1, 0)), f.x), mix(hash21(i + vec2(0, 1)), hash21(i + vec2(1, 1)), f.x), f.y);
}
vec3 hsv(float h, float s, float v) {
    vec3 k = clamp(abs(fract(h + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
    return v * mix(vec3(1.0), k, s);
}
float sdCapsule(vec3 p, vec3 a, vec3 b, float r) {
    vec3 pa = p - a, ba = b - a;
    return length(pa - ba * clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0)) - r;
}

#define NS 6          // sprites (max)
#define NT 16         // sparkles left behind each sprite
#define NM 7          // mushrooms
#define NP 14         // pollen lanterns
#define CS 1.1        // flower cell size
#define TAU 6.2831853

const vec3 MUSH = vec3(1.45, 0.0, 1.05);     // where the mushrooms grow
const vec3 WEBC = vec3(-1.35, 1.05, -0.45);  // web centre
const float WEBR = 1.05;

// each sprite's flight: a slow looping weave through the garden, never the same pass twice
vec3 spritePos(float i, float t) {
    float a = 0.31 + 0.07 * i, b = 0.23 + 0.05 * i, c = 0.27 + 0.06 * i, ph = i * 2.399;
    return vec3(sin(t * a + ph) * 2.1 + sin(t * a * 2.3 + ph * 1.7) * 0.5,
                0.72 + 0.42 * sin(t * b + ph * 2.0) + 0.14 * sin(t * b * 3.1 + ph),
                cos(t * c + ph * 1.3) * 1.9 + cos(t * c * 1.9 + ph) * 0.5);
}
vec3 spriteCol(float i, float n) { return hsv(hue + hueSpread * (i / max(n, 1.0)) + 0.02 * i, 0.72, 1.0); }

float gMat;   // 0 ground, 1 stem, 2 petal, 3 mushroom cap, 4 mushroom stem
vec2  gCell;  // which flower

float map(vec3 p) {
    if (p.y > 1.25) { gMat = 0.0; return p.y - 1.05; }   // nothing solid stands this high: cross the empty air in one step
    float d = p.y - 0.06 * vnoise(p.xz * 1.3); gMat = 0.0;
    // flowers: one per cell, a stem and an open cup of five petals
    vec2 id = floor(p.xz / CS), f = (fract(p.xz / CS) - 0.5) * CS;
    float h1 = hash21(id + 7.3);
    vec2 cc = (id + 0.5) * CS;
    if (h1 < flowers && length(cc - MUSH.xz) > 0.95) {
        vec2 j = (hash22(id) - 0.5) * 0.4;
        float fh = 0.32 + 0.45 * hash21(id + 3.1), R = 0.11 + 0.05 * hash21(id + 9.7);
        vec3 q = vec3(f.x - j.x, p.y, f.y - j.y);
        float st = sdCapsule(q, vec3(0.0), vec3(0.0, fh, 0.0), 0.012);
        vec3 hq = q - vec3(0.0, fh + R * 0.6, 0.0);
        float Rp = R * (1.0 + 0.13 * cos(atan(hq.z, hq.x) * 5.0 + h1 * 20.0));
        float cup = max(abs(length(hq) - Rp) - 0.008, hq.y - R * 0.45);
        if (st < d) { d = st; gMat = 1.0; gCell = id; }
        if (cup < d) { d = cup; gMat = 2.0; gCell = id; }
    }
    d = min(d, 0.5 * CS - max(abs(f.x), abs(f.y)) + 0.1);   // never step past the next cell's flower
    // mushrooms: a small cluster of domed caps
    float dm = length(p.xz - MUSH.xz);
    if (mushrooms > 0.01) {
        if (dm > 0.9) d = min(d, dm - 0.55);
        else for (int m = 0; m < NM; m++) {
            float fm = float(m);
            vec2 off = vec2(cos(fm * 2.4), sin(fm * 2.4)) * 0.17 * sqrt(fm);
            float h = (0.16 + 0.13 * hash11(fm + 1.0)) * mushrooms, r = (0.085 + 0.05 * hash11(fm + 5.0)) * mushrooms;
            vec3 q = p - vec3(MUSH.x + off.x, 0.0, MUSH.z + off.y);
            float st = sdCapsule(q, vec3(0.0), vec3(0.0, h, 0.0), 0.02 * mushrooms);
            vec3 qc = q - vec3(0.0, h, 0.0);
            float cap = max((length(qc / vec3(r, r * 0.75, r)) - 1.0) * r * 0.75, -qc.y - 0.012);
            if (st < d) { d = st; gMat = 4.0; }
            if (cap < d) { d = cap; gMat = 3.0; gCell = vec2(fm, 0.0); }
        }
    }
    return d;
}
vec3 calcN(vec3 p) {
    vec2 e = vec2(0.002, -0.002);
    return normalize(e.xyy * map(p + e.xyy) + e.yyx * map(p + e.yyx) + e.yxy * map(p + e.yxy) + e.xxx * map(p + e.xxx));
}

void main() {
    vec2 res = RENDERSIZE.xy;
    vec2 uv = (gl_FragCoord.xy - 0.5 * res) / res.y;
    float t = TIME * speed;
    float ar = audioReact;
    float bass = sqrt(clamp(audioBass, 0.0, 1.0)) * ar;
    float high = clamp(audioHigh, 0.0, 1.0) * ar;
    float lvl  = clamp(audioLevel, 0.0, 1.0) * ar;
    float G = glow * (1.0 + 0.6 * bass);
    float ns = floor(clamp(sprites, 1.0, float(NS)) + 0.5);

    // camera: a slow orbit round the garden, low among the flowers
    float oa = camOrbit * TAU + 0.6 + t * 0.045 * camDrift;
    vec3 ta = vec3(-0.1, 0.62, 0.0);
    vec3 ro = ta + vec3(sin(oa) * 4.3, 0.25 + camHeight * 2.4 + 0.12 * sin(t * 0.21), cos(oa) * 4.3);
    vec3 fw = normalize(ta - ro), rt = normalize(cross(fw, vec3(0.0, 1.0, 0.0))), up = cross(rt, fw);
    vec3 rd = normalize(fw * 1.6 * zoom + rt * uv.x + up * uv.y);

    // sprite positions and colours, once
    vec3 sp[NS]; vec3 sc[NS];
    for (int i = 0; i < NS; i++) { float fi = float(i); sp[i] = spritePos(fi, t); sc[i] = spriteCol(fi, ns); }

    // march the solid garden
    float tH = 0.0; bool hit = false;
    for (int i = 0; i < 56; i++) {
        float d = map(ro + rd * tH);
        if (d < 0.002 * (1.0 + tH * 0.3)) { hit = true; break; }
        tH += d * 0.8;
        if (tH > 16.0 || (rd.y > 0.0 && ro.y + rd.y * tH > 1.25)) break;
    }
    float tMax = hit ? tH : 40.0;

    // the night behind everything: deep blue sinking to black, with darker masses of leaves
    vec3 nightC = vec3(0.012, 0.03, 0.10) * night;
    float lf = vnoise(rd.xy * 5.0 + vec2(oa * 2.0, 0.0)) * 0.6 + vnoise(rd.xy * 13.0 + 3.0) * 0.4;
    vec3 col = nightC * (0.25 + 0.9 * smoothstep(-0.2, 0.5, rd.y)) * (0.35 + 0.65 * smoothstep(0.35, 0.7, lf));

    if (hit) {
        vec3 p = ro + rd * tH;
        float mat = gMat; vec2 cell = gCell;
        vec3 n = calcN(p);
        vec3 alb = vec3(0.05, 0.09, 0.07) * (0.6 + 0.8 * vnoise(p.xz * 9.0));   // ground: dark moss
        vec3 emi = vec3(0.0);
        if (mat == 1.0) alb = vec3(0.04, 0.10, 0.05);
        if (mat == 4.0) alb = vec3(0.55, 0.50, 0.42);
        if (mat == 3.0) {   // red caps with pale flecks, a little light of their own so they read on black
            float fl = smoothstep(0.62, 0.7, vnoise(p.xz * 60.0 + cell.x * 9.0)) * smoothstep(0.2, 0.8, n.y);
            alb = mix(vec3(0.75, 0.05, 0.03), vec3(0.95, 0.85, 0.75), fl);
            emi = vec3(0.16, 0.01, 0.006) * (0.6 + 0.6 * n.y) * (1.0 + bass);
        }
        if (mat == 2.0) {   // petals: lit from inside for a while after a sprite has passed
            vec3 fc = hsv(0.04 + 0.13 * hash21(cell + 1.7) + (hash21(cell + 5.5) > 0.7 ? 0.82 : 0.0), 0.55 + 0.3 * hash21(cell + 2.9), 1.0);
            vec2 cc = (cell + 0.5) * CS + (hash22(cell) - 0.5) * 0.4;
            float lit = 0.0;
            for (int i = 0; i < NS; i++) {
                if (float(i) >= ns) break;
                for (int k = 0; k < 5; k++) {
                    float age = float(k) * 0.7;
                    vec3 q = spritePos(float(i), t - age);
                    vec2 dd = q.xz - cc;
                    lit += exp(-age * 0.55) * exp(-(dot(dd, dd) + q.y * q.y * 0.4) / 0.55);
                }
            }
            lit = min(lit, 1.6);
            alb = fc * 0.5;
            emi = fc * (0.035 + 1.5 * lit * bloom) * (1.0 + 0.7 * bass) * (0.55 + 0.45 * smoothstep(-0.6, 0.6, -n.y));
        }
        // light: a breath of moonlight from above, then every sprite is a small lamp
        vec3 lig = nightC * 1.6 * (0.5 + 0.5 * n.y) + vec3(0.02, 0.035, 0.07) * night * max(n.y, 0.0);
        for (int i = 0; i < NS; i++) {
            if (float(i) >= ns) break;
            vec3 l = sp[i] - p; float d2 = dot(l, l);
            lig += sc[i] * max(dot(n, l) * inversesqrt(d2), 0.0) * 0.55 * G / (0.15 + d2 * 2.2);
        }
        vec3 sCol = alb * lig + emi;
        col = mix(col, sCol, exp(-tH * tH * 0.006));   // far ground sinks into the night
    }

    vec3 add = vec3(0.0);

    // the web: spokes, sagging rings, and a dew drop at every crossing and all along the threads
    if (web > 0.01) {
        vec3 wn = normalize(vec3(0.45, 0.12, 1.0));
        float den = dot(rd, wn);
        float tw = dot(WEBC - ro, wn) / (abs(den) > 1e-4 ? den : 1e-4);
        vec3 wp0 = ro + rd * tw - WEBC;
        if (tw > 0.0 && tw < tMax && dot(wp0, wp0) < WEBR * WEBR) {
            vec3 wp = wp0;
            vec3 wx = normalize(cross(vec3(0.0, 1.0, 0.0), wn)), wy = cross(wn, wx);
            vec2 w = vec2(dot(wp, wx), dot(wp, wy));
            float r = length(w), an = atan(w.y, w.x) / TAU + 0.5;
            float px = tw * 1.4 / (res.y * zoom);                    // one pixel, in metres on the web
            float SPK = 15.0;
            float fa = fract(an * SPK) - 0.5;
            float dSp = abs(fa) * TAU / SPK * r;
            float rr = r * (1.0 + 0.07 * (1.0 - 4.0 * fa * fa)) + 0.012 * sin(an * TAU * 3.0);   // rings sag between spokes
            float RD = 11.0;
            float ri = floor(rr * RD), fr = fract(rr * RD) - 0.5;
            float dRi = abs(fr) / RD;
            float mask = smoothstep(WEBR, WEBR - 0.06, r) * smoothstep(0.02, 0.08, r);
            float th = max(px * 0.9, 0.0025);
            float thread = (smoothstep(th, 0.0, dSp) + smoothstep(th, 0.0, dRi) * step(1.0, ri)) * mask;
            // drops along the rings (evenly spaced along the arc) and along the spokes
            float nb = floor(ri * 7.0 + 9.0);
            float bi = floor(an * nb), bl = (fract(an * nb) - 0.5) * TAU * r / nb;
            float s = max(px * 1.3, 0.011);
            float h = hash21(vec2(ri, bi) + 13.0);
            float dropR = exp(-(bl * bl + dRi * dRi) / (s * s)) * step(1.0, ri);
            float si = floor(r * 26.0), sl = (fract(r * 26.0) - 0.5) / 26.0;
            float h2 = hash21(vec2(floor(an * SPK), si) + 41.0);
            float dropS = exp(-(sl * sl + dSp * dSp) / (s * s));
            // each drop twinkles on its own clock, and flares when a sprite comes near
            float near = 0.0; vec3 nearC = vec3(0.0);
            vec3 wpos = wp + WEBC;
            for (int i = 0; i < NS; i++) {
                if (float(i) >= ns) break;
                vec3 l = sp[i] - wpos; float e = exp(-dot(l, l) * 1.6);
                near += e; nearC += sc[i] * e;
            }
            float tw1 = 0.35 + 0.65 * pow(0.5 + 0.5 * sin(t * (1.0 + 2.0 * h) + h * 60.0), 3.0);
            float tw2 = 0.35 + 0.65 * pow(0.5 + 0.5 * sin(t * (1.0 + 2.0 * h2) + h2 * 60.0), 3.0);
            vec3 dewC = mix(vec3(0.55, 0.7, 1.0), vec3(1.0, 0.75, 0.85), h) * (0.5 + 1.2 * high);
            vec3 wcol = vec3(0.25, 0.35, 0.6) * thread * 0.12
                      + (dewC * (0.28 + 0.1 * lvl) + nearC * 2.2) * (dropR * tw1 * step(0.25, h) + dropS * tw2 * step(0.4, h2)) * dew;
            add += wcol * mask * web * (0.75 + 0.6 * near) * exp(-tw * 0.04);
        }
    }

    // the sprites: a white-hot core, two beating wings, a soft halo, and dust left hanging behind
    float dtE = 0.105;
    for (int i = 0; i < NS; i++) {
        float fi = float(i);
        if (fi >= ns) break;
        vec3 c = sc[i];
        vec3 v = sp[i] - ro; float tc = dot(v, rd);
        if (tc > 0.0) {
            vec3 off = ro + rd * tc - sp[i];
            float occ = smoothstep(tMax + 0.25, tMax - 0.05, tc);
            float x = dot(off, rt), y = dot(off, up), d2 = x * x + y * y;
            float flap = 0.45 + 0.55 * abs(sin(t * 17.0 + fi * 2.0));
            float ax = abs(x) - 0.05 * flap;
            float wing = exp(-(ax * ax / (0.0009 * flap + 0.0001) + (y - 0.025) * (y - 0.025) / 0.0022));
            float body = exp(-(x * x / 0.00016 + y * y / 0.0026));
            float core = 0.0011 / (d2 + 0.0009);
            float halo = exp(-sqrt(d2) * 5.5) * 0.5;
            add += (c * (halo + core * 0.6 + wing * 0.9) + vec3(1.0) * (body * 1.3 + core * 0.35)) * G * occ;
        }
        vec3 mid = spritePos(fi, t - 0.85); float tm = max(dot(mid - ro, rd), 0.0); vec3 om = ro + rd * tm - mid;
        if (trail > 0.01 && dot(om, om) < 2.6) {   // only where the ray passes near this sprite's recent path
            float n0 = floor(t / dtE);
            for (int k = 1; k <= NT; k++) {
                float n = n0 - float(k), te = n * dtE, age = t - te;
                vec3 hj = hash31(n * 1.37 + fi * 17.0);
                float life = age / (float(NT) * dtE);
                // dust is shed where the sprite was, then hangs, drifts a little and falls
                vec3 q = spritePos(fi, te) + (hj - 0.5) * 0.1 * (0.4 + life) * trail - vec3(0.0, 0.32 * age * age * 0.35, 0.0);
                vec3 vq = q - ro; float tq = dot(vq, rd);
                if (tq > 0.0 && tq < tMax) {
                    vec3 o = ro + rd * tq - q;
                    float tk = pow(0.5 + 0.5 * sin(t * (9.0 + 9.0 * hj.x) + hj.y * 50.0), 2.0);
                    float f = (1.0 - life) * (1.0 - life);
                    add += mix(c, vec3(1.0, 0.92, 0.75), 0.45 + 0.4 * hj.z) * (0.00009 / (dot(o, o) + 0.00006)) * f * (0.25 + tk) * trail * G * (1.0 + 1.5 * high);
                }
            }
        }
    }

    // pollen lanterns: warm dots drifting down through the dark, wrapping back to the top
    if (pollen > 0.01) {
        for (int k = 0; k < NP; k++) {
            float fk = float(k);
            vec3 h = hash31(fk * 3.71 + 2.0);
            float fall = fract(h.y + t * (0.018 + 0.02 * h.z));
            vec3 q = vec3((h.x - 0.5) * 6.0 + 0.25 * sin(t * 0.3 + fk), 2.6 - fall * 2.5, (h.z - 0.5) * 6.0 + 0.25 * cos(t * 0.23 + fk * 1.7));
            vec3 vq = q - ro; float tq = dot(vq, rd);
            if (tq > 0.0 && tq < tMax) {
                vec3 o = ro + rd * tq - q; float d2 = dot(o, o);
                vec3 pc = hsv(0.03 + 0.1 * h.x + (h.z > 0.66 ? 0.86 : 0.0), 0.75, 1.0);
                float fade = smoothstep(0.0, 0.12, fall) * smoothstep(1.0, 0.85, fall);
                add += pc * (0.0006 / (d2 + 0.0007) + exp(-sqrt(d2) * 9.0) * 0.25) * fade * pollen * (0.6 + 0.5 * bass) * (0.75 + 0.25 * sin(t * 1.3 + fk * 2.0));
            }
        }
    }

    col += add;
    col = 1.0 - exp(-col * 1.25);
    col = pow(col, vec3(0.88));
    col *= 1.0 - 0.35 * dot(uv, uv);   // the edges fall away into the dark
    gl_FragColor = vec4(col, 1.0);
}
