/*{
  "DESCRIPTION": "AVA — the base visual for the AVA sound experience. Drawn on the real AVA bed grid (Octagon: centre + 4 rings of 8 sections; or the Circle bed: 4 inner + 4 outer quarters), every section vibrating out from its own transducer. Lines of audio stream in from both sides; the moment they reach the bed they split into five separate vibrating layers, one per body zone: FEET = a gradient that swells in small bursts with the sub, ROOT = the audio lines rolling on as waves, BELLY = water drops landing on every snare, HEART = a soft bloom breathing with the mids, HEAD = film noise and grain riding the highs. Zone Split puts each layer in its own ring; Layer Solo shows one layer alone.",
  "CREDIT": "ShaderClaw3",
  "CATEGORIES": [
    "Generator",
    "Audio Reactive",
    "AVA"
  ],
  "INPUTS": [
    { "NAME": "bedLayout",  "LABEL": "Bed",            "TYPE": "long",  "DEFAULT": 0, "VALUES": [0, 1], "LABELS": ["AVA Octagon", "Circle bed"] },
    { "NAME": "solo",       "LABEL": "Layer Solo",     "TYPE": "long",  "DEFAULT": 0, "VALUES": [0, 1, 2, 3, 4, 5], "LABELS": ["All layers", "FEET · Gradient", "ROOT · Waves", "BELLY · Drops", "HEART · Bloom", "HEAD · Film"] },
    { "NAME": "zoneSplit",  "LABEL": "Zone Split",     "TYPE": "float", "DEFAULT": 0.7,  "MIN": 0.0, "MAX": 1.0 },
    { "NAME": "bedSize",    "LABEL": "Bed Size",       "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.5, "MAX": 1.4 },
    { "NAME": "speed",      "LABEL": "Speed",          "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 3.0 },
    { "NAME": "audioLines", "LABEL": "Audio Lines",    "TYPE": "float", "DEFAULT": 1.0,  "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "noiseColor", "LABEL": "Noise Colors",   "TYPE": "float", "DEFAULT": 1.0, "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "vibration",  "LABEL": "Section Vibration", "TYPE": "float", "DEFAULT": 0.5, "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "gridGlow",   "LABEL": "Grid",           "TYPE": "float", "DEFAULT": 0.45,  "MIN": 0.0, "MAX": 1.5 },
    { "NAME": "lvlGradient","LABEL": "FEET Gradient",  "TYPE": "float", "GROUP": "Layers", "DEFAULT": 1.0, "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "lvlWaves",   "LABEL": "ROOT Waves",     "TYPE": "float", "GROUP": "Layers", "DEFAULT": 1.0, "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "lvlDrops",   "LABEL": "BELLY Drops",    "TYPE": "float", "GROUP": "Layers", "DEFAULT": 1.0, "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "lvlBloom",   "LABEL": "HEART Bloom",    "TYPE": "float", "GROUP": "Layers", "DEFAULT": 1.0, "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "lvlFilm",    "LABEL": "HEAD Film",      "TYPE": "float", "GROUP": "Layers", "DEFAULT": 1.0, "MIN": 0.0, "MAX": 2.0 },
    { "NAME": "hueShift",   "LABEL": "Color",          "TYPE": "float", "DEFAULT": 0.0,  "MIN": 0.0, "MAX": 1.0 },
    { "NAME": "audioReact", "LABEL": "Audio Reactivity", "TYPE": "float", "GROUP": "Audio Reactivity", "DEFAULT": 0.7, "MIN": 0.0, "MAX": 1.0 }
  ]
}*/

#define PI  3.14159265
#define TAU 6.28318531

// sin-free hashes (TIME runs to thousands of seconds in Easel)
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
float fbm(vec2 p) {
    float a = 0.5, s = 0.0;
    for (int i = 0; i < 4; i++) { s += a * vnoise(p); p = p * 2.03 + vec2(1.7, 9.2); a *= 0.5; }
    return s;
}
// AVA glass palette (as AVA OS lights the bed): peach → magenta → violet → blue → sky
vec3 glassPal(float u) {
    u = clamp(u, 0.0, 1.0) * 4.0;
    vec3 c0 = vec3(1.00, 0.81, 0.63), c1 = vec3(1.00, 0.27, 0.59), c2 = vec3(0.65, 0.31, 1.00),
         c3 = vec3(0.27, 0.47, 1.00), c4 = vec3(0.47, 0.78, 1.00);
    if (u < 1.0) return mix(c0, c1, u);
    if (u < 2.0) return mix(c1, c2, u - 1.0);
    if (u < 3.0) return mix(c2, c3, u - 2.0);
    return mix(c3, c4, u - 3.0);
}
float fft(float x) { return texture2D(audioFFT, vec2(clamp(x, 0.0, 1.0), 0.5)).r; }

// AVA glass palette per zone (FEET, ROOT, BELLY, HEART, HEAD), shifted by Color
vec3 zoneCol(int z) {
    float h = (z == 0) ? 0.93 : (z == 1) ? 0.76 : (z == 2) ? 0.55 : (z == 3) ? 0.97 : 0.09;
    float s = (z == 4) ? 0.35 : 0.75;
    return hsv(h + hueShift, s, 1.0);
}

// ── the bed ─────────────────────────────────────────────────────────────
// For a point: which zone (0 FEET … 4 HEAD), which cell (id), the cell's
// centre, distance to the nearest pad edge and whether it is on the bed.
struct Bed { float zone; vec2 id; vec2 tp; float edge; float inside; float f; };

// AVA Octagon (from the build drawing): a centre pad (FEET, one big
// transducer) and four rings of eight sections, ROOT → BELLY → HEART → HEAD
// outward, one transducer in the middle of every section. Flat edges face
// up/down/left/right; sections are split along the vertex lines.
// f = fraction of the apothem (1 = outer edge).
Bed bedOct(vec2 p, float R) {
    Bed b;
    float apo = R;
    float d = length(p), th = atan(p.y, p.x);
    float seg = PI * 0.25;
    float delta = th - floor(th / seg + 0.5) * seg;            // from a flat edge's middle
    float f = d * cos(delta) / apo;
    float dv = (th - PI / 8.0) - floor((th - PI / 8.0) / seg + 0.5) * seg;   // from a vertex line
    float k = mod(floor((th - PI / 8.0) / seg), 8.0);
    // ring edges at the middle of each gap: 0.37 0.525 0.685 0.845 1.0
    float ring = (f < 0.37) ? 0.0 : (f < 0.525) ? 1.0 : (f < 0.685) ? 2.0 : (f < 0.845) ? 3.0 : 4.0;
    float lo = (ring == 0.0) ? -1.0 : (ring == 1.0) ? 0.37 : (ring == 2.0) ? 0.525 : (ring == 3.0) ? 0.685 : 0.845;
    float hi = (ring == 0.0) ? 0.37 : (ring == 1.0) ? 0.525 : (ring == 2.0) ? 0.685 : (ring == 3.0) ? 0.845 : 1.0;
    float tr = (ring == 1.0) ? 0.453 : (ring == 2.0) ? 0.607 : (ring == 3.0) ? 0.765 : 0.925;
    float eR = min(f - lo, hi - f) * apo;
    float eA = (ring == 0.0) ? 1e3 : d * abs(sin(dv));
    if (ring == 0.0) {   // centre pad: its own octagon, edges against ring 1
        eR = (0.37 - f) * apo;
    }
    b.zone = ring;
    b.id = vec2(ring, ring == 0.0 ? 0.0 : k);
    float am = PI / 4.0 + k * seg;                                  // section middle = flat-edge direction
    b.tp = (ring == 0.0) ? vec2(0.0) : tr * apo * vec2(cos(am), sin(am));
    b.edge = min(eR, eA);
    b.inside = step(f, 1.0);
    b.f = f;
    return b;
}

// Circle bed (from the build drawing): a disc split by a straight cross into
// four inner quarters (to 0.6 R) and four outer quarter-rings, a transducer
// on each diagonal: inner at 0.335 R, outer at 0.81 R. Inner pieces carry
// FEET · ROOT · BELLY, outer pieces HEART · HEAD (as in AVA OS).
Bed bedCirc(vec2 p, float R) {
    Bed b;
    float d = length(p), th = atan(p.y, p.x);
    float f = d / R;
    const float split = 0.605;
    bool outer = f > split;
    float q = mod(floor(th / (PI * 0.5)), 4.0);
    float eA = min(abs(p.x), abs(p.y));
    float eR = outer ? min(f - split, (1.0 - f)) * R : (split - f) * R;
    float am = PI * 0.25 + q * PI * 0.5;
    b.tp = (outer ? 0.81 : 0.335) * R * vec2(cos(am), sin(am));
    float dt = length(p - b.tp) / R;
    // which layer-zone this point belongs to: inner = FEET/ROOT/BELLY by
    // distance from its transducer, outer = HEART/HEAD
    b.zone = outer ? ((dt < 0.13) ? 3.0 : 4.0) : ((dt < 0.10) ? 0.0 : (dt < 0.2) ? 1.0 : 2.0);
    b.id = vec2(outer ? 1.0 : 0.0, q);
    b.edge = min(eA, eR);
    b.inside = step(f, 1.0);
    b.f = f;
    return b;
}

void main() {
    vec2 res = RENDERSIZE.xy;
    vec2 p = (gl_FragCoord.xy - 0.5 * res) / res.y;
    float t = TIME * speed;
    float ar = audioReact;
    // each zone listens to its own part of the sound (compressed, capped)
    float aSub   = clamp(max(audioSub, audioBass * 0.8), 0.0, 1.0) * ar;
    float aBass  = clamp(audioBass, 0.0, 1.0) * ar;
    float aBHit  = clamp(audioBassHit, 0.0, 1.0) * ar;
    float aMid   = clamp(audioMid, 0.0, 1.0) * ar;
    float aSnare = clamp(max(audioMidHit, audioHighHit), 0.0, 1.0) * ar;
    float aHigh  = clamp(max(audioHigh, audioTreble), 0.0, 1.0) * ar;
    float aLvl   = clamp(audioLevel, 0.0, 1.0) * ar;

    float R = 0.44 * bedSize;
    int lay = int(bedLayout + 0.5);
    Bed b = (lay == 1) ? bedCirc(p, R) : bedOct(p, R);
    int zone = int(b.zone + 0.5);
    int so = int(solo + 0.5);

    // how much each layer shows here: everywhere (split 0) → only in its own
    // zone (split 1); Solo = that one layer over the whole bed
    float w[5];
    for (int L = 0; L < 5; L++) {
        float own = (L == zone) ? 1.0 : 0.0;
        w[L] = (so == 0) ? mix(1.0, own, zoneSplit) : ((so - 1 == L) ? 1.0 : 0.0);
    }

    // pad shape: rounded gap between pads, like the AVA glass
    float gap = 0.0065 * bedSize;
    float pad = smoothstep(gap, gap + 0.004, b.edge) * b.inside;
    // a thin light along each pad's own edge; the gaps stay black, as on the bed
    float edgeLine = pad * exp(-max(b.edge - gap, 0.0) / 0.0025);
    float cellRnd = hash21(b.id + 3.7);

    vec3 col = vec3(0.0);

    // ── outside: the lines of audio, flowing in from both sides ─────────
    {
        float ax = abs(p.x);
        float xe = 0.5 * res.x / res.y;
        float xb = R * ((lay == 1) ? 1.0 : 1.0 / cos(PI / 8.0) * 0.96);
        float s = clamp((ax - xb) / max(xe - xb, 0.05), 0.0, 1.0);    // 0 at the bed, 1 at the screen edge
        float outside = smoothstep(0.99, 1.02, b.f);
        for (int i = 0; i < 5; i++) {
            float fi = float(i);
            float band = fft(0.02 + fi * fi * 0.035 + fi * 0.03);
            float yBase = mix((fi - 2.0) * 0.055 * bedSize, (fi - 2.0) * 0.16, s);
            // travels inward on both sides; louder band = taller wave
            float ph = ax * (18.0 + fi * 5.0) + t * (3.0 + fi * 0.7);
            float amp = (0.006 + 0.05 * band * ar) * (0.35 + 0.65 * s);
            float y = yBase + amp * sin(ph) + 0.4 * amp * sin(ph * 2.3 + fi);
            float dl = abs(p.y - y);
            vec3 lc = zoneCol(i);
            float line = exp(-dl * dl / 0.000004) + 0.25 * exp(-dl / 0.008);
            col += lc * line * outside * audioLines * (0.55 + 0.9 * band * ar);
            // where a line meets the bed it lights the edge: the hand-off
            float entry = exp(-pow((ax - xb) / 0.03, 2.0)) * exp(-dl / 0.01);
            col += lc * entry * audioLines * (0.4 + band * ar);
        }
    }

    // ── inside: the bed, built from five layers ──────────────────────────
    if (b.inside > 0.0) {
        vec3 bed = vec3(0.012, 0.012, 0.02);     // dark glass

        // each section vibrates out from its own transducer, driven by its
        // zone's part of the sound (circle bed: inner pieces = low zones,
        // outer = high zones)
        float zE[5];
        zE[0] = aSub; zE[1] = aBass; zE[2] = clamp(max(audioLowMid, audioMidHit), 0.0, 1.0) * ar;
        zE[3] = aMid; zE[4] = aHigh;
        float secZone = (lay == 1) ? (b.id.x > 0.5 ? 3.0 : 0.0) : b.zone;
        float E = 0.0;
        for (int z = 0; z < 5; z++) if (float(z) == secZone) E = zE[z];
        if (lay == 1) E = (b.id.x > 0.5) ? max(zE[3], zE[4]) : max(zE[0], max(zE[1], zE[2]));
        float dT = length(p - b.tp);
        float fq = 60.0 + 25.0 * secZone;                // higher zones vibrate finer
        float wave = 0.5 + 0.5 * sin(dT * fq - t * (6.0 + 2.0 * secZone) + cellRnd * 6.28);
        float reach = (0.05 + 0.22 * E) * bedSize;
        float vib = wave * exp(-dT / reach) * (0.03 + 0.35 * E);
        float sectionGlow = (0.05 + 0.35 * E) * exp(-dT / (0.25 * bedSize));
        bed += zoneCol(int(secZone + 0.5)) * (vib + sectionGlow * 0.3) * vibration;

        // NOISE COLORS: a slow, colourful noise gradient flowing through each
        // section — every section its own drift, brighter as its zone plays
        {
            vec2 q = p / R * 1.6 + cellRnd * 11.0;
            vec2 wv = vec2(fbm(q + t * 0.05), fbm(q + vec2(5.2, 1.3) - t * 0.04));
            float n = fbm(q + 1.6 * wv + t * 0.03);
            float hueN = hueShift + n * 1.15 + secZone * 0.07 + 0.06 * sin(t * 0.05 + cellRnd * 6.28);
            // vivid cosine palette: blue → violet → magenta → coral → gold, no mud
            float u = abs(fract(hueN * 0.9) * 2.0 - 1.0);       // ping-pong: no seams
            vec3 nc = glassPal(u);
            float lit = (0.22 + 0.45 * smoothstep(0.2, 0.85, n)) * (0.65 + 0.8 * E);
            bed += nc * lit * noiseColor;
        }

        // FEET · Gradient — a slow two-colour gradient that swells, and
        // small bursts of colour blooming out of single pads on the sub
        {
            float ga = t * 0.06;
            vec2 gd = vec2(cos(ga), sin(ga));
            float g = 0.5 + 0.5 * dot(p / R, gd);
            vec3 gcol = mix(zoneCol(0), zoneCol(2), g) * (0.10 + 0.30 * aSub);
            // bursts: each pad fires every few seconds, bigger with the bass hit
            float slot = floor(t * 0.45 + cellRnd * 7.0);
            float age = fract(t * 0.45 + cellRnd * 7.0);
            float fire = step(0.55, hash21(b.id + slot * 1.37));
            float rad = (0.02 + 0.09 * age) * (0.7 + 0.8 * aBHit + 0.4 * aSub);
            float dd = length(p - b.tp);
            float burst = fire * exp(-dd / max(rad, 0.005)) * (1.0 - age) * (1.0 - age);
            vec3 L0 = gcol * 0.25 + zoneCol(0) * burst * (0.25 + 0.8 * aSub);
            bed += L0 * lvlGradient * w[0];
        }

        // ROOT · Waves — the audio lines keep going inside the bed as
        // rolling waves, each pad bending them a little differently
        {
            vec3 L1 = vec3(0.0);
            for (int i = 0; i < 5; i++) {
                float fi = float(i);
                float band = fft(0.02 + fi * fi * 0.035 + fi * 0.03);
                float yb = (fi - 2.0) * 0.055 * bedSize;
                float ph = abs(p.x) * (18.0 + fi * 5.0) + t * (3.0 + fi * 0.7) + cellRnd * 2.0;
                float amp = 0.006 + (0.03 + 0.06 * aBass) * band * ar + 0.012 * aBass;
                float y = yb + amp * sin(ph) + 0.5 * amp * sin(ph * 0.47 + t);
                float dl = abs(p.y - y);
                L1 += zoneCol(1) * (exp(-dl * dl / 0.0000060) * 1.1 + 0.18 * exp(-dl / 0.012)) * (0.5 + 1.2 * band * ar);
            }
            bed += L1 * 0.35 * lvlWaves * w[1];
        }

        // BELLY · Drops — water drops land in the pads on every snare:
        // a bright crest that rings outward and fades
        {
            float L2 = 0.0;
            for (int k = 0; k < 2; k++) {
                float rate = 0.9 + 0.5 * float(k);
                float off = cellRnd * 5.0 + float(k) * 0.37;
                float slot = floor(t * rate + off);
                float age = fract(t * rate + off);
                vec2 jit = (hash22(b.id + slot * 0.71 + float(k)) - 0.5) * 0.06 * bedSize;
                float on = step(0.35, hash21(b.id * 1.3 + slot));
                float dd = length(p - b.tp - jit * 0.4);
                float rr = age * 0.09 * bedSize;
                float crest = exp(-pow((dd - rr) / 0.004, 2.0));
                float trail = 0.35 * exp(-pow((dd - rr * 0.6) / 0.003, 2.0));
                float splash = exp(-dd / 0.006) * smoothstep(0.15, 0.0, age);
                L2 += on * (crest + trail + splash * 1.5) * (1.0 - age) * (0.3 + 2.2 * aSnare);
            }
            bed += zoneCol(2) * L2 * 0.3 * lvlDrops * w[2];
        }

        // HEART · Bloom — soft light breathing up through the glass with
        // the mids, pooling at the pad edges
        {
            float breathe = 0.35 + 0.65 * aMid;
            float pool = exp(-max(b.edge - gap, 0.0) / 0.03);
            float core = exp(-length(p - b.tp) / (0.07 * bedSize)) * (0.5 + 0.5 * sin(t * 0.8 + cellRnd * 6.28));
            vec3 L3 = zoneCol(3) * (pool * 0.2 + core * 0.12 + 0.02) * breathe;
            bed += L3 * lvlBloom * w[3];
        }

        // HEAD · Film — grain, flicker, the odd scratch: the air on top,
        // riding the highs
        {
            float fr = floor(t * 24.0);
            float grain = hash21(gl_FragCoord.xy + fr * 13.1) - 0.5;
            float flick = 0.85 + 0.15 * hash11(fr * 0.37);
            float scratchX = hash11(floor(t * 3.0) * 1.7);
            float scratch = exp(-abs(p.x / R - (scratchX * 2.0 - 1.0)) * 700.0) * step(0.6, hash11(floor(t * 3.0) + 9.0));
            float specks = step(0.9985 - 0.002 * aHigh, hash21(floor(gl_FragCoord.xy / 2.0) + fr));
            float amt = 0.02 + 0.08 * aHigh;
            vec3 L4 = zoneCol(4) * (grain * amt * 2.2 + scratch * 0.12 + specks * 0.25 + 0.03 * flick);
            bed += L4 * lvlFilm * w[4];
            bed *= mix(1.0, flick, 0.25 * lvlFilm * w[4]);
        }

        // the glass: pads lit from inside, thin lines between them
        col = mix(col, bed, pad);
        col += zoneCol(zone) * edgeLine * gridGlow * (0.18 + 0.35 * aLvl);
        // the transducers: small steel beads, lit by what they are playing
        {
            float br = (length(b.tp) < 1e-4 ? 0.016 : 0.0075) * bedSize;
            float dB = length(p - b.tp);
            float bead = smoothstep(br, br - 0.0015, dB);
            float spec = smoothstep(br * 0.55, 0.0, length(p - b.tp - vec2(-0.3, 0.3) * br));
            vec3 steel = vec3(0.16, 0.17, 0.19) + 0.5 * spec;
            col = mix(col, steel, bead * pad);
            col += zoneCol(int(b.zone + 0.5)) * exp(-dB / (0.012 * bedSize)) * (0.05 + 0.4 * E) * vibration * pad;
        }
        // bed rim
        float rim = 0.0;
        col += vec3(0.8, 0.85, 1.0) * rim * 0.25 * gridGlow;
    }

    // whole-frame finish: a touch of level lift, filmic tonemap on black
    col *= 1.0 + 0.25 * aLvl;
    col = 1.0 - exp(-col * 1.25);
    gl_FragColor = vec4(col, 1.0);
}
