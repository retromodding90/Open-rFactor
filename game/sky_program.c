/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The sky's program text (written once; the backends wrap it): the dome, the clouds, the layers and the effects. */

#include "sky.h"

#include "lights.h"
#include "rainfx.h"
#include "sky_internal.h"
#include "splash.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t put(char *out, size_t cap, size_t at, const char *fmt, ...) __attribute__((format(printf, 4, 5)));

/* ---- the program's text (written once; the backends wrap it) ---- */

static size_t put(char *out, size_t cap, size_t at, const char *fmt, ...) {
    va_list ap;
    int n;
    if (at >= cap) return at;
    va_start(ap, fmt);
    n = vsnprintf(out + at, cap - at, fmt, ap);
    va_end(ap);
    if (n < 0) return at;
    return at + (size_t)n < cap ? at + (size_t)n : cap - 1;
}

static const char k_funcs[] =
    "#define kSun SKY_ROW(0)\n#define kMoon SKY_ROW(1)\n#define kKey SKY_ROW(2)\n#define kKeyC SKY_ROW(3)\n#define kCam SKY_ROW(4)\n"
    "#define kWind SKY_ROW(5)\n#define kCloud SKY_ROW(6)\n#define kLayer SKY_ROW(7)\n#define kScale SKY_ROW(8)\n#define kAmbT SKY_ROW(9)\n"
    "#define kAmbB SKY_ROW(10)\n#define kHaze SKY_ROW(11)\n#define kBolt SKY_ROW(12)\n#define kBolt2 SKY_ROW(13)\n#define kPole SKY_ROW(14)\n"
    "#define kEast SKY_ROW(15)\n#define kMoonC SKY_ROW(16)\n#define kMisc SKY_ROW(17)\n#define kAtmo SKY_ROW(18)\n#define kFlash SKY_ROW(19)\n#define kThr SKY_ROW(20)\n#define kThr2 SKY_ROW(21)\n"
    "#define kMap SKY_ROW(22)\n#define kMapL SKY_ROW(23)\n#define kDrop SKY_ROW(22)\n#define kView SKY_ROW(23)\n#define kRain SKY_ROW(22)\n"
    "#define kRain2 SKY_ROW(23)\n#define kMid SKY_ROW(24)\n#define kHigh SKY_ROW(25)\n#define kOff2 SKY_ROW(26)\n#define kDir2 SKY_ROW(27)\n"
    "#define kQv SKY_ROW(28)\n#define kQc SKY_ROW(29)\n#define kQh SKY_ROW(30)\n"
    "#define kShear SKY_ROW(32)\n#define kPannus SKY_ROW(33)\n#define kField SKY_ROW(34)\n"
    "#define SK_RE 6360000.0\n#define SK_RA 6460000.0\n"
    /* A hash of a 2D point, 0..1. */
    "float sk_hash(float2 p) { return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }\n"
    /* The noise volume at p (voxels; tiling every 64): two slices of the atlas, linear between them. */
    "float4 sk_noise(float3 p) {\n"
    " float3 q = p - floor(p * 0.015625) * 64.0;\n"
    " float z0 = floor(q.z);\n"
    " float fz = q.z - z0;\n"
    " float z1 = z0 + 1.0;\n"
    " if (z1 > 63.5) z1 = 0.0;\n"
    " float2 t0 = float2(z0 - floor(z0 * 0.125) * 8.0, floor(z0 * 0.125)) * 66.0;\n"
    " float2 t1 = float2(z1 - floor(z1 * 0.125) * 8.0, floor(z1 * 0.125)) * 66.0;\n"
    " float4 a = SKY_TEX((t0 + q.xy + 1.5) * float2(1.0 / 528.0, 1.0 / 600.0));\n"
    " float4 b = SKY_TEX((t1 + q.xy + 1.5) * float2(1.0 / 528.0, 1.0 / 600.0));\n"
    " return lerp(a, b, fz);\n"
    "}\n"
    "float2 sk_sphere(float3 o, float3 d, float r) {\n"
    " float b = dot(o, d);\n"
    " float h = b * b - (dot(o, o) - r * r);\n"
    " if (h < 0.0) return float2(-1.0, -1.0);\n"
    " h = sqrt(h);\n"
    " return float2(-b - h, -b + h);\n"
    "}\n"
    "float3 sk_dens(float hgt) { return float3(exp(-hgt / 8000.0), exp(-hgt / 1200.0), max(0.0, 1.0 - abs(hgt - 25000.0) / 15000.0)); }\n"
    "float3 sk_ext(float3 od) {\n"
    " return float3(5.802e-6, 13.558e-6, 33.1e-6) * od.x + float3(13.3e-6, 13.3e-6, 13.3e-6) * (od.y * kAtmo.y) + float3(0.650e-6, 1.881e-6, 0.085e-6) * od.z;\n"
    "}\n"
    /* The air's transmittance from p toward L (0 behind the planet), read in the atlas's table (lut_fill). */
    "float3 sk_sunlight(float3 p, float3 L) {\n"
    " float r = length(p);\n"
    " float u = sqrt(saturate((dot(p, L) / r + 0.25) / 1.25));\n"
    " float v = sqrt(saturate((r - SK_RE) / 60000.0));\n"
    " return SKY_TEX(float2(0.5 + u * 127.0, 532.5 + v * 63.0) * float2(1.0 / 528.0, 1.0 / 600.0)).rgb;\n"
    "}\n"
    /* ~Sky Haze: the orders of scattering after the first (ms_fill's table of Psi: the root of Psi / kAtmo.z in the
       atlas, four hazes side by side, the weather's haze between two by its log). */
    "float3 sk_ms(float3 p, float3 L) {\n"
    " float r = length(p);\n"
    " float u = saturate(dot(p, L) / r * 0.5 + 0.5);\n"
    " float v = sqrt(saturate((r - SK_RE) / 60000.0));\n"
    " float hz = clamp(log2(max(kAtmo.y, 1.0)), 0.0, 3.0);\n"
    " float z = min(floor(hz), 2.0);\n"
    " float2 uv = float2(128.5 + z * 32.0 + u * 31.0, 532.5 + v * 31.0);\n"
    " float3 a = SKY_TEX(uv * float2(1.0 / 528.0, 1.0 / 600.0)).rgb;\n"
    " float3 b = SKY_TEX((uv + float2(32.0, 0.0)) * float2(1.0 / 528.0, 1.0 / 600.0)).rgb;\n"
    " float3 m = lerp(a, b, hz - z);\n"
    " return m * m * kAtmo.z;\n"
    "}\n"
    /* Single scattering of the air (Rayleigh, Mie, ozone) along d, lit by L at intensity I (and ~Sky Haze's orders after
       it). */
    "float3 sk_atmo(float3 d, float3 L, float I) {\n"
    " float3 o = float3(0.0, SK_RE + kAtmo.x, 0.0);\n"
    " float2 ta = sk_sphere(o, d, SK_RA);\n"
    " float tmax = ta.y;\n"
    " float2 tg = sk_sphere(o, d, SK_RE);\n"
    " if (tg.x > 0.0) tmax = tg.x;\n"
    " float ds = tmax / 12.0;\n"
    " float mu = dot(d, L);\n"
    " float pr = 0.0596831 * (1.0 + mu * mu);\n"
    " float pm = 0.1193662 * 0.4224 * (1.0 + mu * mu) / (2.5776 * pow(max(1.5776 - 1.52 * mu, 1e-4), 1.5));\n"
    " float3 od = float3(0.0, 0.0, 0.0);\n"
    " float3 sr = float3(0.0, 0.0, 0.0);\n"
    " float3 sm = float3(0.0, 0.0, 0.0);\n"
    " float3 ms = float3(0.0, 0.0, 0.0);\n"
    " for (int i = 0; i < 12; i++) {\n"
    "  float3 p = o + d * (ds * (float(i) + 0.5));\n"
    "  float3 dn = sk_dens(length(p) - SK_RE) * ds;\n"
    "  od += dn * 0.5;\n"
    "  float3 tv = exp(-sk_ext(od));\n"
    "  float3 tr = tv * sk_sunlight(p, L);\n"
    "  od += dn * 0.5;\n"
    "  sr += tr * dn.x;\n"
    "  sm += tr * (dn.y * kAtmo.y);\n"
    "  if (kAtmo.w > 0.5) ms += tv * sk_ms(p, L) * (float3(5.802e-6, 13.558e-6, 33.1e-6) * dn.x + 12.0e-6 * (dn.y * kAtmo.y));\n"
    " }\n"
    " return I * (sr * float3(5.802e-6, 13.558e-6, 33.1e-6) * pr + sm * 12.0e-6 * pm + ms);\n"
    "}\n"
    /* The threshold of a coverage, between the five the processor measured on the volume. */
    "float sk_thr(float cov) {\n"
    " float x = saturate(cov) * 4.0;\n"
    " if (x < 1.0) return lerp(kThr2.x, kThr.x, x);\n"
    " if (x < 2.0) return lerp(kThr.x, kThr.y, x - 1.0);\n"
    " if (x < 3.0) return lerp(kThr.y, kThr.z, x - 2.0);\n"
    " return lerp(kThr.z, kThr.w, x - 3.0);\n"
    "}\n"
    "float sk_hg(float mu, float g) { return 0.0795775 * (1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * mu, 1e-4), 1.5); }\n"
    /* The height profile of a kind of cloud (0 stratus, 0.5 cumulus, 1 cumulonimbus), h 0..1 in the layer, at most 1
       (sky_clouds.c hgrad: the anvil's raise divided out). */
    "float sk_hgrad(float h, float kind) {\n"
    " float st = saturate(h / 0.1) * saturate((0.3 - h) / 0.1);\n"
    " float cu = saturate(h / 0.25) * saturate((0.65 - h) / 0.25);\n"
    " float cb = saturate(h / 0.1) * saturate((1.0 - h) / lerp(0.3, 0.06, kThr2.y)) * (1.0 + 0.9 * kThr2.y * smoothstep(0.68, 0.86, h));\n"
    " float b = saturate(kind * 2.0 - 1.0);\n"
    " return lerp(lerp(st, cu, saturate(kind * 2.0)), cb, b) / (1.0 + 0.9 * kThr2.y * b);\n"
    "}\n"
    /* The volume's base read turned 28 degrees about the height (sky_clouds.c shape_base_u). */
    "float3 sk_rb(float3 w) { return float3(w.x * 0.88295 - w.z * 0.46947, w.y, w.x * 0.46947 + w.z * 0.88295); }\n"
    /* Fields without a period (0..1 about 0.5): reads of the volume's Perlin (A) each on its own plane, turned 28, 110
       and -47 degrees, at scales 1, 1.7321 and 0.5774 (ratios of roots: no common multiple), each displaced by the one
       before (the domain's warp); weighted by the root of their share, so the sum keeps one read's spread. */
    "float2 sk_r2(float2 p, float c, float s) { return float2(p.x * c - p.y * s, p.x * s + p.y * c); }\n"
    "float sk_field2(float2 xz, float s, float z) {\n"
    " float a = sk_noise(float3(sk_r2(xz, 0.88295, 0.46947) * s, z)).a;\n"
    " float b = sk_noise(float3(sk_r2(xz, -0.34202, 0.93969) * (s * 1.7321) + (a - 0.5) * 24.0, z + 21.0)).a;\n"
    " return 0.5 + (a + b - 1.0) * 0.70711;\n"
    "}\n"
    "float sk_field(float2 xz, float s, float z) {\n"
    " float ab = sk_field2(xz, s, z);\n"
    " float c = sk_noise(float3(sk_r2(xz, 0.68200, -0.73135) * (s * 0.5774) + (ab - 0.5) * 24.0, z + 40.0)).a;\n"
    " return 0.5 + (ab - 0.5) * 0.81650 + (c - 0.5) * 0.57735;\n"
    "}\n"
    /* The cloud's density 0..1 at w (world, wind applied), h in the layer; detail 1: eroded by the small noise. */
    /* Its parts: the shape (the volume carried by the profile), the threshold of the weather map's coverage at w, the cut. */
    "float sk_shape(float3 w, float h) {\n"
    " float4 n = sk_noise(sk_rb(w) * kScale.x);\n"
    " float fbm = n.g * 0.625 + n.b * 0.25 + n.a * 0.125;\n"
    " return saturate((n.r - (fbm - 1.0)) / (2.0 - fbm)) * sk_hgrad(saturate(h - (n.a - 0.5) * 0.3), kCloud.y);\n"
    "}\n"
    "float sk_thrat(float3 w) {\n"
    " float4 m = sk_noise(float3((w.x * 0.45399 - w.z * 0.89101) * kScale.y, (w.x * 0.89101 + w.z * 0.45399) * kScale.y, 31.5));\n"
    " return sk_thr(saturate(kCloud.x + (m.a - 0.5) * kLayer.z * 2.0));\n"
    "}\n"
    "float sk_cut(float s, float thr) { return saturate((s - thr) / max(1.0 - thr, 1e-3)); }\n"
    "float sk_cloud(float3 w, float h) { return sk_cut(sk_shape(w, h), sk_thrat(w)); }\n"
    /* ~Sky Cloud Volume's density for the light (the sun's and the sky's through the cloud): the cut's share steepened, full
       at a quarter of the room (a cumulus' water rises within tens of metres of its edge, not over the noise's hundreds:
       its inside is dense), the cloud's extent unchanged. */
    "float sk_dv(float s, float thr) { return saturate(sk_cut(s, thr) * 4.0); }\n"
    /* The small noise's erosion of a density c (wisps at the base, billows above). */
    "float sk_erode(float3 w, float h, float c) {\n"
    " float4 dd = sk_noise(float3(w.x * 0.68200 + w.z * 0.73135, w.y, w.z * 0.68200 - w.x * 0.73135) * kScale.z);\n"
    " float hf = dd.g * 0.625 + dd.b * 0.25 + dd.a * 0.125;\n"
    " hf = lerp(1.0 - hf, hf, saturate(h * 3.0));\n"
    " return saturate((c - hf * kLayer.w) / max(1.0 - hf * kLayer.w, 0.05));\n"
    "}\n"
    /* A point of the clouds' march, local (camera at x = z = 0 over a planet of radius SK_RE) to the volume's world; the
       layer leaning with its height over the base (kShear, sky.c shear_update). */
    "float3 sk_world(float3 p) { float r = length(p); float hb = max(r - SK_RE - kLayer.x, 0.0); return float3(kCam.x + p.x + kWind.x - kShear.x * hb * hb, r - SK_RE + kWind.z, kCam.z + p.z + kWind.y - kShear.y * hb * hb); }\n"
    /* The middle and high layers (~Sky Variety; sky_clouds.c mid_field, high_field: the same functions): a coverage's
       threshold between the measured quantiles, the middle layer's veil or cells, the high layer's cirrus along the
       high wind. */
    "float sk_q(float cov, float4 q) {\n"
    " float x = saturate(cov) * 4.0;\n"
    " if (x < 1.0) return lerp(1.02, q.x, x);\n"
    " if (x < 2.0) return lerp(q.x, q.y, x - 1.0);\n"
    " if (x < 3.0) return lerp(q.y, q.z, x - 2.0);\n"
    " return lerp(q.z, q.w, x - 3.0);\n"
    "}\n"
    "float sk_mid(float2 xz) {\n"
    " float s = 64.0 / 9000.0;\n"
    " float4 a = sk_noise(float3(xz * s, 5.5));\n"
    " float4 b = sk_noise(float3(xz * (s * 3.1) + 17.0, 9.5));\n"
    " float veil = a.a * 0.7 + b.a * 0.3;\n"
    " float cells = b.b * (0.45 + 1.1 * a.a);\n"
    " float tv = sk_q(kMid.x, kQv);\n"
    " float tc = sk_q(kMid.x, kQc);\n"
    " return lerp(smoothstep(tv - 0.08, tv + 0.08, veil), smoothstep(tc - 0.05, tc + 0.05, cells), kMid.y);\n"
    "}\n"
    "float sk_high(float2 xz) {\n"
    " float u = dot(xz, kDir2.xy);\n"
    " float v = xz.y * kDir2.x - xz.x * kDir2.y;\n"
    " float s = 64.0 / 12000.0;\n"
    " float st = lerp(1.0, 0.2, kHigh.y);\n"
    " float4 w = sk_noise(float3(u * s * 0.25, v * s * 0.6, 3.5));\n"
    " v += (w.a - 0.5) * 2500.0;\n"
    " float n = sk_noise(float3(u * s * st, v * s, 21.5)).a * 0.6 + sk_noise(float3(u * s * st * 2.3 + 11.0, v * s * 3.7, 27.5)).a * 0.4;\n"
    " float t = sk_q(kHigh.x, kQh);\n"
    " return smoothstep(t - 0.04, t + 0.12, n);\n"
    "}\n";

static const char k_body[] =
    " float3 dw = normalize(float3(dot(fW0, vE), dot(fW1, vE), dot(fW2, vE)));\n"
    /* The air: the sun's light, the moon's at night, the airglow. */
    " float3 sky = sk_atmo(dw, kSun.xyz, kSun.w);\n"
    " if (kMoon.w > 0.0) sky += sk_atmo(dw, kMoon.xyz, kMoon.w);\n"
    " sky += float3(0.6, 0.8, 1.6) * kMisc.z;\n"
    " float3 o0 = float3(0.0, SK_RE + kAtmo.x, 0.0);\n"
    /* The stars, turning about the world's axis with the hour, under the airglow and the sky's light. */
    " float3 back = float3(0.0, 0.0, 0.0);\n"
    " if (kAmbB.w > 0.0 && dw.y > -0.02) {\n"
    "  float3 nth = cross(kPole.xyz, kEast.xyz);\n"
    "  float ca = cos(kPole.w);\n"
    "  float sa = sin(kPole.w);\n"
    "  float3 e2 = kEast.xyz * ca + nth * sa;\n"
    "  float3 n2 = nth * ca - kEast.xyz * sa;\n"
    "  float3 c = float3(dot(dw, e2), dot(dw, n2), dot(dw, kPole.xyz));\n"
    "  float lat = asin(clamp(c.z, -1.0, 1.0));\n"
    "  float2 g = float2(atan2(c.y, c.x), lat) * 57.29578 / 0.9;\n"
    "  float2 cell = floor(g);\n"
    "  float hs = sk_hash(cell);\n"
    "  if (hs > 0.90) {\n"
    "   float2 sp = cell + 0.15 + 0.7 * float2(sk_hash(cell + 7.13), sk_hash(cell + 3.71));\n"
    "   float2 dd = (g - sp) * float2(cos(lat), 1.0);\n"
    "   float r2 = dot(dd, dd);\n"
    "   float mag = pow(sk_hash(cell + 1.37), 6.0) * 0.9 + 0.1;\n"
    "   float tw = 0.75 + 0.25 * sin(kWind.w * (2.0 + 6.0 * hs) + hs * 40.0);\n"
    "   float t3 = sk_hash(cell + 9.1);\n"
    "   float3 tint = lerp(float3(1.0, 0.82, 0.65), float3(0.75, 0.85, 1.0), t3);\n"
    "   back += tint * (kAmbB.w * mag * tw * exp(-r2 * 900.0) * smoothstep(-0.02, 0.15, dw.y));\n"
    "  }\n"
    " }\n"
    /* The sun's disc (limb-darkened) through the air. */
    " float cs = dot(dw, kSun.xyz);\n"
    /* The sun's corona, a narrow glow about its disc (the eye's and the haze's). */
    " back += sk_sunlight(o0, kSun.xyz) * (kSun.w * 0.004 * exp((min(cs, 1.0) - 1.0) * 3000.0));\n"
    " if (cs > cos(kMisc.x * 1.5)) {\n"
    "  float a = sqrt(max(1.0 - cs * cs, 0.0)) / kMisc.x;\n"
    "  if (a < 1.0) back += sk_sunlight(o0, kSun.xyz) * (kSun.w * kMisc.y * (1.0 - 0.6 * (1.0 - sqrt(1.0 - a * a))));\n"
    " }\n"
    /* The moon: its phase lit by the sun, its seas from the noise. */
    " float cm = dot(dw, kMoon.xyz);\n"
    " if (cm > 0.0 && kMoonC.x > 0.0) {\n"
    "  float3 mx = normalize(cross(kMoon.xyz, float3(0.0001, 1.0, 0.0)));\n"
    "  float3 my = cross(mx, kMoon.xyz);\n"
    "  float2 q = float2(dot(dw, mx), dot(dw, my)) / kMoonC.w;\n"
    "  float rq = dot(q, q);\n"
    "  if (rq < 1.0) {\n"
    "   float3 nrm = mx * q.x + my * q.y - kMoon.xyz * sqrt(1.0 - rq);\n"
    "   float lit = saturate(dot(nrm, kSun.xyz) * 4.0);\n"
    "   float4 mn = sk_noise(float3(q.x * 9.0 + 20.0, q.y * 9.0 + 20.0, 12.5));\n"
    "   float alb = 0.55 + 0.9 * (mn.a - 0.35);\n"
    "   back = back * 0.0 + kMoonC.rgb * (lit * alb * smoothstep(1.0, 0.92, rq)) * sk_sunlight(o0, kMoon.xyz);\n"
    "   sky += kMoonC.rgb * 0.002 * smoothstep(1.0, 0.92, rq);\n"
    "  }\n"
    " }\n"
    /* The clouds: a march through the layer's shell between its base and its top. */
    " float camh = kCam.y - kCam.w;\n"
    " float3 org = float3(0.0, SK_RE + camh, 0.0);\n"
    " float rb = SK_RE + kLayer.x;\n"
    " float rt = SK_RE + kLayer.y;\n"
    " float t0 = 0.0;\n"
    " float t1 = -1.0;\n"
    " float2 ib = sk_sphere(org, dw, rb);\n"
    " float2 it = sk_sphere(org, dw, rt);\n"
    " float2 ig = sk_sphere(org, dw, SK_RE);\n"
    /* The high and the middle layers (~Sky Variety) over the air, the sun and the stars: lit by the clouds' key light
       (forward scattering about it) and the zenith's light, faded with their distance. */
    " float3 bg = sky + back;\n"
    " if (kDir2.w > 0.5 && !(ig.x > 0.0)) {\n"
    "  float mu2 = dot(dw, kKey.xyz);\n"
    "  if (kHigh.x > 0.002 && camh < kHigh.z) {\n"
    "   float2 ih = sk_sphere(org, dw, SK_RE + kHigh.z);\n"
    "   float3 ph = org + dw * ih.y;\n"
    "   float dh = sk_high(kCam.xz + ph.xz + kOff2.zw);\n"
    "   float ah = dh * kHigh.w * exp(-ih.y / (kHaze.z * 4.0));\n"
    "   float3 ch = kKeyC.rgb * (sk_hg(mu2, 0.7) * 1.4 + 0.18) + kAmbT.rgb * 1.3;\n"
    "   bg = lerp(bg, ch, ah);\n"
    "  }\n"
    "  if (kMid.x > 0.002 && camh < kMid.z) {\n"
    "   float2 im = sk_sphere(org, dw, SK_RE + kMid.z);\n"
    "   float3 pm = org + dw * im.y;\n"
    "   float dm = sk_mid(kCam.xz + pm.xz + kOff2.xy);\n"
    "   float thm = dm * (1.0 + 1.5 * (1.0 - kMid.y));\n"
    "   float am = saturate(dm * kMid.w) * exp(-im.y / (kHaze.z * 3.0));\n"
    "   float3 cm = kKeyC.rgb * (sk_hg(mu2, 0.6) * 0.9 + 0.12) * exp(-thm * 1.2) * (0.7 + 0.45 * dm * kMid.y) + kAmbT.rgb * (1.1 - 0.5 * kCloud.w);\n"
    "   bg = lerp(bg, cm, am);\n"
    "  }\n"
    " }\n"
    " if (camh < kLayer.x) {\n"
    "  if (!(ig.x > 0.0)) { t0 = ib.y; t1 = it.y; }\n"
    " } else if (camh < kLayer.y) {\n"
    "  t0 = 0.0;\n"
    "  t1 = (ib.x > 0.0) ? ib.x : it.y;\n"
    " } else if (it.x > 0.0) {\n"
    "  t0 = it.x;\n"
    "  t1 = (ib.x > 0.0) ? ib.x : it.y;\n"
    " }\n"
    " t1 = min(t1, t0 + 60000.0);\n"
    " float T = 1.0;\n"
    " float3 cl = float3(0.0, 0.0, 0.0);\n"
    " float tw0 = 0.0;\n"
    " float tw1 = 0.0;\n"
    " if (kCloud.x > 0.002 && t1 > t0) {\n"
    "  bool vol = kThr2.z > 0.5;\n"
    "  int n = int(kScale.w);\n"
    "  float st = (t1 - t0) / kScale.w;\n"
    "  float t = t0 + st * sk_hash(dw.xz * 4093.0 + float2(dw.y * 37.0, 0.0));\n"
    "  float te = t0;\n"
    "  float mu = dot(dw, kKey.xyz);\n"
    "  float ls = (kLayer.y - kLayer.x) * 0.07;\n"
    "  for (int i = 0; i < 256; i++) {\n"
    "   if (i >= n || T < 0.01 || t > t1) break;\n"
    "   float3 p = org + dw * t;\n"
    "   float hp = (length(p) - rb) / (rt - rb);\n"
    "   float3 w = sk_world(p);\n"
    "   float thr = sk_thrat(w);\n"
    "   float sh = sk_shape(w, hp);\n"
    "   float d = sk_cut(sh, thr);\n"
    "   if (d <= 0.0) { te = t; t += st * 2.0; continue; }\n"
    "   d = sk_erode(w, hp, d);\n"
    "   if (d > 0.003) {\n"
    "    float sig = d * kCloud.z;\n"
    "    float od = 0.0;\n"
    "    float3 q = p;\n"
    "    float3 pl = p;\n"
    "    float hl = hp;\n"
    "    float vu = 1.0;\n"
    "    if (vol) {\n"
    /* ~Sky Cloud Volume. The cloud's light is taken at its surface, where the eye sees it, not up to a step (100 m to
       1 km) inside it, where the sun's light is gone on the lit side as on the other: where the march enters a cloud, its
       surface is found between the last empty sample and this one (the step halved four times, then the crossing read
       between the two last points), and the light read half a mean free path inside it. The coverage's threshold is the
       sample's for the reads about it (the weather's map moves over tens of kilometres). */
    "     if (te >= 0.0) {\n"
    "      float ta = te;\n"
    "      float tb = t;\n"
    "      float fa = -2.0;\n"
    "      float fb = d - 0.003;\n"
    "      for (int b = 0; b < 4; b++) {\n"
    "       float tc = (ta + tb) * 0.5;\n"
    "       float3 pc = org + dw * tc;\n"
    "       float3 wc = sk_world(pc);\n"
    "       float hc = (length(pc) - rb) / (rt - rb);\n"
    "       float fc = sk_erode(wc, hc, sk_cut(sk_shape(wc, hc), thr)) - 0.003;\n"
    "       if (fc > 0.0) { tb = tc; fb = fc; }\n"
    "       else { ta = tc; fa = fc; }\n"
    "      }\n"
    "      float ts = fa > -1.5 ? ta + (tb - ta) * (-fa) / max(fb - fa, 1e-6) : ta;\n"
    "      pl = org + dw * min(ts + 0.5 / max(saturate(d * 4.0) * kCloud.z, 1e-4), t);\n"
    "      hl = (length(pl) - rb) / (rt - rb);\n"
    "     }\n"
    /* The sun's light marched from there in six doubling steps from 25 m (to 1.6 km), each read at its middle: the first
       tens of metres, where a lit side gets its light, are resolved. */
    "     float lj = 25.0;\n"
    "     float lt = 0.0;\n"
    "     for (int j = 0; j < 6; j++) {\n"
    "      q = pl + kKey.xyz * (lt + lj * 0.5);\n"
    "      float hq = (length(q) - rb) / (rt - rb);\n"
    "      if (hq > 1.0) break;\n"
    "      float3 wq = sk_world(q);\n"
    "      float cq = sk_cut(sk_shape(wq, hq), thr);\n"
    "      if (j < 3) cq = sk_erode(wq, hq, cq);\n"
    "      od += saturate(cq * 4.0) * kCloud.z * lj;\n"
    "      lt += lj;\n"
    "      lj *= 2.0;\n"
    "     }\n"
    /* The sky's light from above through the cloud over the point (its depth read 50, 275 and 725 m up), the diffuse
       light's transmission through a slab 1 / (1 + 0.11 depth) (forward scattering, g about 0.85): lit tops, grey
       bases and hollows. */
    "     float3 up = normalize(pl);\n"
    "     float h1 = 1.0 / (rt - rb);\n"
    "     float ou = sk_dv(sk_shape(sk_world(pl + up * 50.0), hl + 50.0 * h1), thr) * 100.0 + sk_dv(sk_shape(sk_world(pl + up * 275.0), hl + 275.0 * h1), thr) * 350.0\n"
    "              + sk_dv(sk_shape(sk_world(pl + up * 725.0), hl + 725.0 * h1), thr) * 550.0;\n"
    "     vu = 1.0 / (1.0 + 0.11 * ou * kCloud.z);\n"
    "    } else {\n"
    "     for (int j = 0; j < 5; j++) {\n"
    "      float lj = ls * (1.0 + float(j));\n"
    "      q += kKey.xyz * lj;\n"
    "      float hq = (length(q) - rb) / (rt - rb);\n"
    "      if (hq > 1.0) break;\n"
    "      od += sk_cloud(sk_world(q), hq) * kCloud.z * lj;\n"
    "     }\n"
    "    }\n"
    "    te = -1.0;\n"
    "    float3 lum = float3(0.0, 0.0, 0.0);\n"
    "    float ao = 1.0;\n"
    "    float bo = 1.0;\n"
    "    float co = 1.0;\n"
    /* The octaves of the multiple scattering and the powder term (the light builds up past a lit surface's first
       depths). With ~Sky Cloud Volume the octaves' extinction is halved at each as their weight (the light deep inside
       no brighter than the energy that reaches it: the shaded side and the base darker than the lit side), and the
       light diffused through the cloud is added, the slab's transmission 1 / (1 + 0.11 depth) at a quarter of an even
       phase (the share of it the seen side gives back): sunlight's grey in the shade rather than the sky's blue. */
    "    for (int k = 0; k < 3; k++) {\n"
    "     lum += kKeyC.rgb * (ao * exp(-od * bo) * lerp(sk_hg(mu, -0.3 * co), sk_hg(mu, 0.8 * co), 0.7));\n"
    "     ao *= 0.5;\n"
    "     bo *= vol ? 0.5 : 0.35;\n"
    "     co *= 0.5;\n"
    "    }\n"
    "    lum *= 2.0 * (1.0 - exp(-od * 2.0 - sig * 60.0)) + 0.25;\n"
    "    if (vol) lum += kKeyC.rgb * (0.0198944 / (1.0 + 0.11 * od));\n"
    /* The ambient: with ~Sky Cloud Volume the sky's from above as it comes through the cloud over the point, the ground's
       from below; else brighter where denser and dimmed with the sun's depth. */
    "    if (vol) lum += lerp(kAmbB.rgb, kAmbT.rgb * vu, saturate(hl + 0.2)) * (1.0 - 0.5 * kCloud.w);\n"
    "    else lum += lerp(kAmbB.rgb, kAmbT.rgb, saturate(hp + 0.2)) * (1.0 - 0.5 * kCloud.w) * (0.35 + 0.65 * d) * (0.15 + 0.85 * exp(-sqrt(od) * (0.22 + 0.55 * kDir2.z)));\n"
    "    if (kFlash.w > 0.0) lum += kFlash.rgb * (exp(-length(w - float3(kBolt.x + kWind.x, kBolt.y - kCam.w + kWind.z, kBolt.z + kWind.y)) / kFlash.w) + 0.02);\n"
    "    float e = exp(-sig * st);\n"
    "    cl += T * (lum - lum * e);\n"
    "    tw0 += T * (1.0 - e) * t;\n"
    "    tw1 += T * (1.0 - e);\n"
    "    T *= e;\n"
    "   } else te = t;\n"
    "   t += st;\n"
    "  }\n"
    "  float tm = tw1 > 0.0 ? tw0 / tw1 : t1;\n"
    "  float fa = exp(-tm / kHaze.z);\n"
    "  float3 hz = lerp(sky, (kAmbT.rgb * 0.8 + kAmbB.rgb * 0.5) * (1.0 - 0.4 * kCloud.w) * 1.2, max(smoothstep(0.55, 0.95, kCloud.x), 0.8 * kDir2.z));\n"
    "  cl = lerp(hz * (1.0 - T), cl, fa);\n"
    " }\n"
    " float3 col = bg * T + cl;\n"
    /* A deck's base seen from under it: the light through it follows its depth, which varies by about a fifth in soft
       undulations of kilometres (a field without a period, 5 to 16 km); the diffuse light through a slab of depth tau,
       1 / (1 + 0.11 tau) (forward scattering, g about 0.85), the deck's mean depth half its extinction over its
       thickness: a low contrast, as a raining sky's (WMO: nimbostratus "diffuse", no cells). Fading with the distance. */
    " if (kCloud.w > 0.0 && camh < kLayer.x && ib.y > 0.0 && !(ig.x > 0.0)) {\n"
    "  float3 pq = sk_world(org + dw * min(ib.y, 25000.0));\n"
    "  float fq = sk_field(pq.xz, kScale.y * 5.3333, 13.5);\n"
    "  float qd = clamp(1.0 + (fq - 0.5) * kField.x, 0.5, 1.5);\n"
    "  float td = kCloud.z * (kLayer.y - kLayer.x) * 0.5 * 0.11;\n"
    "  col *= lerp(1.0, (1.0 + td) / (1.0 + td * qd), smoothstep(0.6, 0.95, kCloud.x) * (1.0 - T) * exp(-ib.y / 12000.0));\n"
    /* ~Sky Variety: a storm's base, low and nearly black, its masses sharply contrasted (a field without a period of
       about 8 km and a finer read of 750 m warped by it, the same spread as before), lit from below by a flash. */
    "  if (kDir2.z > 0.0) {\n"
    "   float fs = sk_field(pq.xz, kScale.y * 6.0, 51.5);\n"
    "   float fm = sk_noise(float3(sk_r2(pq.xz, 0.25882, 0.96593) * (kScale.y * 64.0) + (fs - 0.5) * 24.0, 29.5)).a;\n"
    "   float mass = smoothstep(0.36, 0.64, 0.5 + (fs - 0.5) * 0.58 + (fm - 0.5) * 0.2);\n"
    "   float rim = smoothstep(0.55, 0.75, sk_noise(float3(sk_r2(pq.xz, -0.80902, 0.58779) * (kScale.y * 48.0) + (fs - 0.5) * 24.0, 65.5)).a);\n"
    "   float3 bc = (kAmbB.rgb * 0.7 + kAmbT.rgb * 0.5) * (0.04 + 1.3 * mass * mass + 0.25 * rim * mass);\n"
    "   if (kFlash.w > 0.0) bc += kFlash.rgb * 0.3 * exp(-length(pq.xz - (kBolt.xz + kWind.xy)) / 2500.0);\n"
    "   col = lerp(col, bc, kDir2.z * smoothstep(0.6, 0.95, kCloud.x) * (1.0 - T) * exp(-ib.y / 30000.0));\n"
    "  }\n"

    " }\n"
    /* The pannus under a raining deck (kPannus): dark ragged shreds a few hundred metres under the base, drifting with
       the wind at their height; a field without a period at about 2 km, frayed by the volume's Perlin at 500 m, over the
       threshold of its share; a shred's depth its extinction over 150 m, lit by the deck over it (the colour behind it)
       through itself, 1 / (1 + 0.11 tau); fading with the distance. */
    " if (kPannus.w > 0.0 && camh < kPannus.z && !(ig.x > 0.0)) {\n"
    "  float2 ip = sk_sphere(org, dw, SK_RE + kPannus.z);\n"
    "  if (ip.y > 0.0 && ip.y < 20000.0) {\n"
    "   float2 xp = kCam.xz + dw.xz * ip.y + kPannus.xy;\n"
    "   float fp = sk_field(xp, kScale.y * 21.333, 33.5);\n"
    "   float ep = sk_noise(float3(sk_r2(xp, 0.97030, 0.24192) * (kScale.y * 96.0) + (fp - 0.5) * 24.0, 58.5)).a;\n"
    "   float dp = smoothstep(kField.y, kField.y + kField.z, fp + (ep - 0.5) * 0.6);\n"
    "   float tp = kCloud.z * 150.0 * dp;\n"
    "   col = lerp(col, col / (1.0 + 0.11 * tp), (1.0 - exp(-tp)) * kPannus.w * exp(-ip.y / 12000.0));\n"
    "  }\n"
    " }\n"
    /* The rain under the clouds: veils along the way to the base, thicker in its shafts (the weather's map at the base). */
    " if (kMisc.w > 0.0 && kDir2.w > 0.5 && camh < kLayer.x && !(ig.x > 0.0)) {\n"
    /* ~Sky Variety: the rain hangs in curtains under the clouds: along the eye's ray to the base (or 30 km), twelve
       samples of the rain's columns, dense in the weather map's shafts (cells of about 2 km), streaked by a fine noise
       (the falling veils), thinner near the base; lit by the deck's light below and above, a flash about the bolt. */
    "  float tbr = ib.y > 0.0 ? min(ib.y, 30000.0) : 30000.0;\n"
    "  float dtr = tbr / 12.0;\n"
    "  float trr = 1.0;\n"
    "  float3 rl = float3(0.0, 0.0, 0.0);\n"
    "  float3 rcc = (kAmbB.rgb * 0.9 + kAmbT.rgb * 0.45) * (1.0 - 0.3 * kCloud.w);\n"
    "  for (int i = 0; i < 12; i++) {\n"
    "   float3 pr = org + dw * (dtr * (float(i) + 0.5));\n"
    "   float hr = length(pr) - SK_RE;\n"
    "   if (hr > kLayer.x) break;\n"
    "   float2 xr = kCam.xz + pr.xz + kWind.xy;\n"
    "   float fc = sk_field2(xr, kScale.y * 6.0, 7.5);\n"
    "   float cr = smoothstep(0.5, 0.66, fc);\n"
    "   float fr = lerp(sk_noise(float3(sk_r2(xr, 0.95106, -0.30902) * (kScale.y * 40.0) + (fc - 0.5) * 24.0, 45.5)).a, 0.5, saturate(dtr * float(i) / 15000.0));\n"
    "   float dr = kMisc.w * (0.12 + 2.6 * cr) * (0.3 + 1.4 * fr) * smoothstep(0.0, 0.2, (kLayer.x - hr) / max(kLayer.x, 1.0)) * 0.00011;\n"
    "   float er = exp(-dr * dtr);\n"
    "   float3 lr = rcc + kFlash.rgb * 0.08 * exp(-length(xr - (kBolt.xz + kWind.xy)) / 3000.0);\n"
    "   rl += trr * (1.0 - er) * lr;\n"
    "   trr *= er;\n"
    "  }\n"
    "  col = col * trr + rl;\n"
    " } else if (kMisc.w > 0.0 && camh < kLayer.x && ib.y > 0.0 && !(ig.x > 0.0)) {\n"
    "  float tb = min(ib.y, 25000.0);\n"
    "  float3 pb = sk_world(org + dw * tb);\n"
    "  float shaft = 0.35 + 1.3 * smoothstep(0.4, 0.7, sk_field2(pb.xz, kScale.y * 6.0, 7.5));\n"
    "  float rv = 1.0 - exp(-tb * kMisc.w * 0.00011 * shaft);\n"
    "  float3 rc = (kAmbB.rgb * 0.9 + kAmbT.rgb * 0.35) * (1.0 - 0.35 * kCloud.w) + kFlash.rgb * 0.05;\n"
    "  col = lerp(col, rc, rv);\n"
    " }\n"
    /* ~Sky Variety: under a storm the light beyond its edge leaves a paler band low on the sky. */
    " if (kDir2.z > 0.0 && camh < kLayer.x && !(ig.x > 0.0)) col = lerp(col, (kAmbT.rgb * 0.9 + kAmbB.rgb * 0.6) * 1.5, kDir2.z * 0.45 * exp(-max(dw.y, 0.0) * 22.0));\n"
    /* The bolt under the clouds' base, from it to the ground: jagged, with its glow (added over the scene's fog, seen
       through the rain at the share kBolt2.w). */
    " float bc = 0.0;\n"
    " if (kBolt.w > 0.0) {\n"
    "  float2 bx = kBolt.xz - kCam.xz;\n"
    "  float dh = max(dot(dw.xz, dw.xz), 1e-6);\n"
    "  float tb = dot(bx, dw.xz) / dh;\n"
    "  if (tb > 0.0) {\n"
    "   float y = kCam.y + dw.y * tb;\n"
    "   float ytop = kBolt.y;\n"
    "   float ybot = kCam.w - 30.0;\n"
    "   if (y < ytop && y > ybot) {\n"
    "    float s = kBolt2.x * 100.0;\n"
    "    float u = (ytop - y) / max(ytop - ybot, 1.0);\n"
    "    float jag = (sin(y * 0.011 + s) * 0.55 + sin(y * 0.037 + s * 1.7) * 0.3 + sin(y * 0.13 + s * 2.3) * 0.15) * 90.0 * (0.4 + u);\n"
    "    float2 side = normalize(float2(-dw.z, dw.x));\n"
    "    float2 pt = kCam.xz + dw.xz * tb;\n"
    "    float off = dot(pt - kBolt.xz, side) - jag;\n"
    "    float wpx = tb * 0.0008 + 1.5;\n"
    "    float core = exp(-(off * off) / (wpx * wpx));\n"
    "    float glow = exp(-abs(off) / (tb * 0.015 + 25.0)) * 0.12;\n"
    "    bc = kBolt.w * (core + glow * (1.0 - u * 0.5));\n"
    "   }\n"
    "  }\n"
    " }\n"
    /* The exposure, the tone curve, the display's gamma. */
    " float3 x = col * (kAmbT.w * 1.3);\n"
    " float3 m = x / (float3(1.0, 1.0, 1.0) + x);\n"
    "#ifdef RFV_HDR\n m = sk_hdr_knee(x);\n#endif\n"
    " m = pow(max(m, float3(0.0, 0.0, 0.0)), float3(0.4545, 0.4545, 0.4545));\n"
    /* The game's veil of the dome by the scene's fog, whole at the horizon (where the far scenery meets the sky). */
    " float band = smoothstep(0.0, kHaze.x, max(dw.y, 0.0));\n"
    " float veil = saturate(kHaze.w * lerp(1.0, kHaze.y, band));\n"
    " if (SKY_FOG.w > 0.5) m = lerp(m, fFog, veil);\n"
    /* (~Tone Mapping: the bolt passes white too) */
    "#ifdef RFV_HDR\n"
    " m = max(m + float3(0.85, 0.9, 1.0) * (saturate(bc * 1.6) * kBolt2.w), float3(0.0, 0.0, 0.0));\n"
    "#else\n"
    " m = saturate(m + float3(0.85, 0.9, 1.0) * (saturate(bc * 1.6) * kBolt2.w));\n"
    "#endif\n"
    " float4 o = float4(m, 1.0);\n";

/* The clouds' shadow map (GfxProgFeat.sky 2): each texel a point of the ground (kMap: the map's centre x, z and span;
   its row 0 at v = 0, the quad's y -1), the clouds' optical depth along the sun (kMapL) through the layer, as the
   camera's sun is found (sun_visibility: the forward scattering lets 0.7 of the depth through), with the detail's
   erosion. */
static const char k_cloudmap[] =
    " float2 q = vE.xy * 0.5 + 0.5;\n"
    " float X = kMap.x + (q.x - 0.5) * kMap.z;\n"
    " float Z = kMap.y + (q.y - 0.5) * kMap.z;\n"
    " float3 L = kMapL.xyz;\n"
    " float t0 = kLayer.x / L.y;\n"
    " float t1 = min(kLayer.y / L.y, t0 + 20000.0);\n"
    " float st = (t1 - t0) / 24.0;\n"
    " float od = 0.0;\n"
    " if (kCloud.x > 0.002) {\n"
    "  for (int i = 0; i < 24; i++) {\n"
    "   float t = t0 + st * (float(i) + 0.5);\n"
    "   float hgt = L.y * t;\n"
    "   float hb = max(hgt - kLayer.x, 0.0);\n"
    "   float3 w = float3(X + L.x * t + kWind.x - kShear.x * hb * hb, hgt + kWind.z, Z + L.z * t + kWind.y - kShear.y * hb * hb);\n"
    "   float hp = (hgt - kLayer.x) / (kLayer.y - kLayer.x);\n"
    "   float d = sk_cloud(w, hp);\n"
    "   if (d > 0.0) d = sk_erode(w, hp, d);\n"
    "   od += d * kCloud.z * st;\n"
    "  }\n"
    " }\n"
    " float T = exp(-od * 0.7);\n"
    " if (kDir2.w > 0.5 && kMid.x > 0.002) T *= 1.0 - 0.85 * saturate(sk_mid(float2(X, Z) + L.xz * (kMid.z / L.y) + kOff2.xy) * kMid.w);\n"
    " if (kDir2.w > 0.5 && kHigh.x > 0.002) T *= 1.0 - 0.45 * sk_high(float2(X, Z) + L.xz * (kHigh.z / L.y) + kOff2.zw) * kHigh.w;\n"
    " float4 o = float4(T, T, T, 1.0);\n";

/* The drops on the screen (GfxProgFeat.sky 3): the view's picture (its copy on T0; kView: the view's place in it, row 0
   the screen's top) seen through drops laid out in three grids of cells (18, 32 and 46 a view's height): each cell has
   a drop for a while (2 to 6 s, its place and size drawn again at each turn of its cycle by the cell's hash) with the
   chance of the screen's wetness (kDrop.y); a drop grows in 0.12 s, the air pushes it up and outward with the speed
   (kDrop.z, the share of 60 m/s; slowly down when standing), stretched along its way, gone past a cell; inside, a lens:
   the picture behind it turned over and smaller, darker at its rim, a highlight of the sky. Out of focus (the eye looks
   at the road): soft edges. The alpha is the drops' cover (blended over the picture). */
static const char k_drops[] =
    " float2 q = vE.xy * 0.5 + 0.5;\n"
    " float asp = kDrop.w;\n"
    " float2 p = float2(q.x * asp, q.y);\n"
    " float spd = kDrop.z;\n"
    " float2 vel = float2((q.x - 0.5) * 1.6 * spd, 3.0 * spd - 0.18 * (1.0 - spd));\n"
    " float2 off = float2(0.0, 0.0);\n"
    " float cover = 0.0;\n"
    " float shade = 1.0;\n"
    " float hl = 0.0;\n"
    " for (int l = 0; l < 3; l++) {\n"
    "  float sc = 18.0 + 14.0 * float(l);\n"
    "  float2 g = p * sc;\n"
    "  float2 base = floor(g);\n"
    "  for (int j = 0; j < 9; j++) {\n"
    "   float2 cell = base + float2(float(j - (j / 3) * 3) - 1.0, float(j / 3) - 1.0);\n"
    "   float h0 = sk_hash(cell + float2(float(l) * 17.31, 3.7));\n"
    "   float life = 2.0 + 4.0 * h0;\n"
    "   float cyc = (kDrop.x + h0 * 97.0) / life;\n"
    "   float turn = floor(cyc);\n"
    "   float age = (cyc - turn) * life;\n"
    "   float2 hc = cell + float2(turn * 0.618, turn * 1.414);\n"
    "   if (sk_hash(hc + float2(5.1, float(l))) > kDrop.y * (0.16 + 0.1 * float(l))) continue;\n"
    "   float2 c = cell + 0.2 + 0.6 * float2(sk_hash(hc + 1.3), sk_hash(hc + 2.9));\n"
    "   float2 dsp = vel * (age * age * (0.6 + 0.8 * sk_hash(hc + 7.7)));\n"
    "   float run = length(dsp);\n"
    "   if (run > 1.6) continue;\n"
    "   c += dsp;\n"
    "   float r = (0.08 + 0.3 * pow(sk_hash(hc + 4.4), 2.0)) * smoothstep(0.0, 0.12, age) * (1.0 - smoothstep(0.75, 1.0, age / life));\n"
    "   if (r <= 0.0) continue;\n"
    "   float2 dd = g - c;\n"
    "   float2 dir = run > 1e-4 ? dsp / run : float2(0.0, 1.0);\n"
    "   float along = dot(dd, dir);\n"
    "   float2 dl = float2(along / (1.0 + 2.5 * min(run, 1.0)), dot(dd, float2(-dir.y, dir.x))) / r;\n"
    "   float rr = dot(dl, dl);\n"
    "   if (rr >= 1.0) continue;\n"
    "   float m = (1.0 - smoothstep(0.35, 1.0, rr)) * (1.0 - smoothstep(1.0, 1.6, run));\n"
    "   if (m <= cover) continue;\n"
    "   cover = m;\n"
    "   float z = sqrt(1.0 - rr);\n"
    "   off = -dl * (r / sc) * 1.6;\n"
    "   shade = 1.0 - 0.18 * smoothstep(0.35, 1.0, rr);\n"
    "   float3 nrm = normalize(float3(dl, z));\n"
    "   hl = pow(saturate(dot(nrm, float3(-0.35, 0.55, 0.76))), 60.0) * 0.25;\n"
    "  }\n"
    " }\n"
    " float2 uv = q + float2(off.x / asp, off.y);\n"
    " uv = saturate(uv);\n"
    " float2 cu = float2(kView.x + uv.x * kView.z, kView.y + (1.0 - uv.y) * kView.w);\n"
    " float3 seen = SKY_TEX(cu).rgb * shade + float3(hl, hl, hl);\n"
    "#ifdef RFV_HDR\n"
    " float4 o = float4(max(seen, float3(0.0, 0.0, 0.0)), cover * 0.85);\n"
    "#else\n"
    " float4 o = float4(saturate(seen), cover * 0.85);\n"
    "#endif\n";

/* The port's rain (GfxProgFeat.sky 4): on a cylinder about the eye (vE: its point, radius 1, z along the drops' way;
   kRain: its radius and half height, the clock, the rain's strength; kRain2: the drops' speed, the layer, its share of
   the drops, the streak's length), columns of streaks moving down the axis at the drops' speed (the pattern
   at sv - speed t): in each column's turn of length, a
   drop with the chance of the strength, at a place of its own; a streak as wide as a drop (1.5 mm) or as a pixel, its
   alpha shared over the pixel's width; fading in and out along its length; none under a roof (~Rain Shelter,
   SKY_SHELTER at the streak's point: row 24 the eye's place in the world). Lit by row 0 (rgb, the alpha's scale). */
static const char k_rain[] =
    " float ang = atan2(vE.y, vE.x);\n"
    " float sx = ang * kRain.x;\n"
    " float sv = vE.z * kRain.y;\n"
    " float fw = max(fwidth(sx), 1e-5);\n"
    " float colw = 0.07 + 0.035 * kRain2.y;\n"
    " float a = 0.0;\n"
    " for (int i = 0; i < 2; i++) {\n"
    "  float ci = floor(sx / colw - float(i) * 0.5) + float(i) * 0.5;\n"
    "  float h = sk_hash(float2(ci, kRain2.y * 13.7 + float(i) * 3.1));\n"
    "  float per = kRain2.w + 0.5 + 2.2 * sk_hash(float2(ci * 1.37, 7.0 + kRain2.y));\n"
    "  float vv = sv - kRain.z * kRain2.x * (0.85 + 0.3 * h) + h * 37.0;\n"
    "  float cell = floor(vv / per);\n"
    "  if (sk_hash(float2(ci + 0.71, cell)) > kRain.w * kRain2.z) continue;\n"
    "  float x0 = (ci + 0.15 + 0.7 * sk_hash(float2(cell, ci + 3.3))) * colw;\n"
    "  float wid = max(0.0015, fw);\n"
    "  float cover = (1.0 - smoothstep(0.35 * wid, 0.75 * wid, abs(sx - x0))) * (0.0015 / wid);\n"
    "  float along = (vv - cell * per) / kRain2.w;\n"
    "  cover *= smoothstep(0.0, 0.2, along) * (1.0 - smoothstep(0.65, 1.0, along));\n"
    "  a = max(a, cover);\n"
    " }\n"
    " float3 pwo = SKY_ROW(17).xyz * (vE.x * kRain.x) + SKY_ROW(18).xyz * (vE.y * kRain.x) + SKY_ROW(19).xyz * (vE.z * kRain.y);\n"
    " a *= SKY_SHELTER(SKY_ROW(24).xyz + pwo);\n"
    " float3 lit = SKY_ROW(0).rgb;\n"
    " float3 glow = float3(0.0, 0.0, 0.0);\n"
    " float3 pl = float3(0.0, 0.0, 0.0);\n"
    " float3 pg = float3(0.0, 0.0, 0.0);\n"
    " if (SKY_ROW(19).w > 0.5) {\n"
    /* ~Headlights In Rain: the drop's place from the eye; each lamp's light on it in its cone (a tail lamp: its half
       space), falling off with the distance; the streak brighter, and the mist of the rain glowing in the beam over the
       cylinder's slab (its radius' share of the eye's ray) */
    "  float3 pw = SKY_ROW(17).xyz * (vE.x * kRain.x) + SKY_ROW(18).xyz * (vE.y * kRain.x) + SKY_ROW(19).xyz * (vE.z * kRain.y);\n"
    "  for (int i = 0; i < 8; i++) {\n"
    "   if (float(i) >= SKY_ROW(19).w) break;\n"
    "   float4 lp = SKY_ROW(1 + 2 * i);\n"
    "   float4 ld = SKY_ROW(2 + 2 * i);\n"
    /* one lamp, or a pair: the second at row 32 + i (w 1); a head lamp's light at row 40 + i (its car's colour) */
    "   for (int e = 0; e < 2; e++) {\n"
    "   if (e == 1 && SKY_ROW(32 + i).w < 0.5) break;\n"
    "   float3 lpos = e == 0 ? lp.xyz : SKY_ROW(32 + i).xyz;\n"
    "   float4 lq = SKY_ROW(40 + i);\n"
    /* with ~Beam Light a lamp as a light (lk_drop): a drop takes twice its phase's share (extinction efficiency 2); the
       mist's glow over the slab (its optical depth 0.0025 x the rain x the radius) once, without the beams in the air */
    "   if (lq.w != 0.0) {\n"
    "    float x = lk_drop(lpos, lp, ld, lq.w, pw);\n"
    "    float3 col = lp.w > 0.0 ? lq.rgb : float3(1.0, 0.05, 0.02);\n"
    "    pl += col * (2.0 * x);\n"
    "    pg += col * (x * kRain.w * kRain.x * 0.0025 * (1.0 - SKY_ROW(21).x));\n"
    "    continue;\n"
    "   }\n"
    "   float3 dv = pw - lpos;\n"
    "   float dl = max(length(dv), 0.05);\n"
    "   float cs = dot(dv / dl, ld.xyz);\n"
    "   float cone = lp.w > 0.0 ? smoothstep(ld.w - 0.03, ld.w + 0.1, cs) : smoothstep(-0.1, 0.6, cs);\n"
    "   float rg = abs(lp.w);\n"
    "   float att = cone / (1.0 + dl * dl / (rg * rg * 0.06));\n"
    "   float3 lc = lp.w > 0.0 ? SKY_ROW(40 + i).rgb : float3(1.0, 0.05, 0.02) * 2.0;\n"
    "   lit += lc * att;\n"
    "   glow += lc * ((lp.w > 0.0 ? smoothstep(0.9, 0.985, cs) : 0.0) * att * kRain.w * kRain.x * 0.0025 * (1.0 - SKY_ROW(21).x));\n"
    "   }\n"
    "  }\n"
    " }\n"
    /* the lamps' light on a streak (~Beam Light): the drop's radiance x the time it stays on the streak's points, its
       diameter over the streak's length (pi / 4 of it averaged over the drop's disc: Garg and Nayar, "Photorealistic
       rendering of rain streaks", 2006), through the fog and the picture's curve, on the streak's cover of the pixel */
    " float ts = 0.785398 * 0.0015 / max(kRain2.w, 0.01);\n"
    " float3 lpix = (float3(1.0, 1.0, 1.0) - exp(-pl * ts)) * SKY_ROW(24).w;\n"
    " float4 o = float4(lit * (a * SKY_ROW(0).w) + lpix * a + glow + (float3(1.0, 1.0, 1.0) - exp(-pg)) * SKY_ROW(24).w, 1.0);\n";

/* The PC's tone mapping (~Tone Mapping, docs/PORTING_PC.md "Tone mapping (port choice)"): a sky drawn into the world's
   picture of floating point (the program's text defines RFV_HDR, and RFV_HDR_KNEE, where the GT7 curve's linear section
   ends in the game's light). The sky's own display curve (Reinhard's x / (1 + x) of its exposed radiance) is kept up to
   that knee, where the tone curve keeps the game's values as they are; past it the radiance goes on at Reinhard's slope
   there instead of folding under 1, and the tone curve's shoulder brings it to white: the sun's disc and the light about
   it pass white, the rest of the sky is the same picture. The light sky's table holds the display value: its radiance
   found again from it (sk_hdr_disp). */
static const char k_hdr_funcs[] =
    "#ifdef RFV_HDR\n"
    "float3 sk_hdr_knee(float3 x) {\n"
    " float k = RFV_HDR_KNEE;\n"
    " float xk = k / (1.0 - k);\n"
    " return lerp(x / (float3(1.0, 1.0, 1.0) + x), k + (x - xk) * ((1.0 - k) * (1.0 - k)), step(float3(xk, xk, xk), x));\n"
    "}\n"
    "float3 sk_hdr_disp(float3 m) {\n"
    " float3 r = pow(clamp(m, 0.0, 1.0), float3(2.2, 2.2, 2.2));\n"
    " return pow(sk_hdr_knee(r / max(float3(1.0, 1.0, 1.0) - r, float3(1e-4, 1e-4, 1e-4))), float3(0.4545, 0.4545, 0.4545));\n"
    "}\n"
    "#endif\n";

/* The light sky (GfxProgFeat.sky 8, ~Light Sky; sky_lite_params gives its rows): the dome's direction reads the table
   (SKY_TEX) by its angle from the key light's azimuth and its height; the sun's corona and limb-darkened disc, the
   moon's disc lit by the sun; the game's veil by the scene's fog. */
static const char k_lite[] =
    " float3 dw = normalize(float3(dot(fW0, vE), dot(fW1, vE), dot(fW2, vE)));\n"
    " float ca = dot(dw.xz, SKY_ROW(0).xy) / max(length(dw.xz), 0.0001);\n"
    " float2 uv = float2(sqrt(saturate(0.5 - 0.5 * ca)), sqrt(saturate(dw.y)));\n"
    " float3 m = SKY_TEX(uv * float2(0.984375, 0.96875) + float2(0.0078125, 0.015625)).rgb;\n"
    " float cs = dot(dw, SKY_ROW(1).xyz);\n"
    " m += SKY_ROW(3).rgb * exp((min(cs, 1.0) - 1.0) * 3000.0);\n"
    " float a = sqrt(max(1.0 - cs * cs, 0.0)) * SKY_ROW(1).w;\n"
    " if (cs > 0.0 && a < 1.0) m = max(m, SKY_ROW(2).rgb * (1.0 - 0.6 * (1.0 - sqrt(1.0 - a * a))));\n"
    " float cm = dot(dw, SKY_ROW(4).xyz);\n"
    " if (cm > 0.0 && SKY_ROW(5).w > 0.0) {\n"
    "  float3 q = (dw - SKY_ROW(4).xyz * cm) * SKY_ROW(4).w;\n"
    "  float rq = dot(q, q);\n"
    "  if (rq < 1.0) {\n"
    "   float3 nrm = q - SKY_ROW(4).xyz * sqrt(1.0 - rq);\n"
    "   m = max(m, SKY_ROW(5).rgb * (saturate(dot(nrm, SKY_ROW(1).xyz) * 4.0) * smoothstep(1.0, 0.92, rq)));\n"
    "  }\n"
    " }\n"
    "#ifdef RFV_HDR\n m = sk_hdr_disp(m);\n#endif\n"
    " float band = smoothstep(0.0, SKY_ROW(6).x, max(dw.y, 0.0));\n"
    " float veil = saturate(SKY_ROW(6).w * lerp(1.0, SKY_ROW(6).y, band));\n"
    " if (SKY_FOG.w > 0.5) m = lerp(m, fFog, veil);\n"
    "#ifdef RFV_HDR\n"
    " float4 o = float4(max(m, float3(0.0, 0.0, 0.0)), 1.0);\n"
    "#else\n"
    " float4 o = float4(saturate(m), 1.0);\n"
    "#endif\n";

/* ~Sky Cloud Map in the program's text (written when the choice is on, read once a run): the first `from` of out (n
   bytes) made `to`; n's new length (unchanged when it is not there or does not fit). */
static size_t text_sub(char *out, size_t cap, size_t n, const char *from, const char *to) {
    char *at = strstr(out, from);
    size_t lf = strlen(from), lt = strlen(to);
    if (!at || n - lf + lt + 1 > cap) return n;
    memmove(at + lt, at + lf, n - (size_t)(at - out) - lf + 1);
    memcpy(at, to, lt);
    return n - lf + lt;
}

/* Its functions: the map at the point before the warp (gM, kept for the shape and the threshold read after it), the
   warp; the shape with the map's kind, height and unevenness; the threshold of the map's coverage; the world's point
   warped. */
static const char k_map_funcs[] =
    "#define kCM SKY_ROW(31)\n"
    "float4 gM = float4(0.5, 0.5, 0.5, 0.5);\n"
    "float3 sk_warp(float3 w) {\n"
    " gM = SKY_MAP(w.xz * kCM.y);\n"
    " return float3(w.x + (gM.b - 0.5) * kCM.z, w.y, w.z + (gM.a - 0.5) * kCM.z);\n"
    "}\n"
    "float sk_shape(float3 w, float h) {\n"
    " float4 n = sk_noise(sk_rb(w) * kScale.x + float3(0.0, (gM.b + gM.a - 1.0) * 32.0, 0.0));\n"
    " float fbm = n.g * 0.625 + n.b * 0.25 + n.a * 0.125;\n"
    " float k = saturate(kCloud.y + (gM.g - 0.5) * kCM.w);\n"
    " float u = lerp(0.3, 0.06, saturate(1.0 - abs(k * 2.0 - 1.0) * 2.0));\n"
    " return saturate((n.r - (fbm - 1.0)) / (2.0 - fbm)) * sk_hgrad(saturate(h / lerp(0.7, 1.3, gM.g) - (n.a - 0.5) * u), k);\n"
    "}\n"
    "float sk_thrat(float3 w) {\n"
    " return sk_thr(saturate(kCloud.x + (gM.r - 0.5) * kLayer.z * 2.0 * 1.25));\n"
    "}\n";

static size_t map_text(int part, char *out, size_t cap, size_t n) {
    if (!sky_cloud_map_on()) return n;
    if (part == 0) {
        /* the cumulus's profile (hgrad), the functions before the shape, the world's point warped, the middle layer's */
        n = text_sub(out, cap, n, " float cu = saturate(h / 0.25) * saturate((0.65 - h) / 0.25);\n",
                     " float cu = saturate(h / 0.06) * saturate((0.65 - h) / 0.3);\n");
        {
            const char *a = strstr(out, "float sk_shape(float3 w, float h) {\n"), *b = strstr(out, "float sk_cut(float s, float thr)");
            if (a && b && b > a) {
                char old[1024];
                size_t l = (size_t)(b - a);
                if (l < sizeof(old)) {
                    memcpy(old, a, l);
                    old[l] = 0;
                    n = text_sub(out, cap, n, old, k_map_funcs);
                }
            }
        }
        n = text_sub(out, cap, n,
                     "float3 sk_world(float3 p) { float r = length(p); float hb = max(r - SK_RE - kLayer.x, 0.0); return float3(kCam.x + p.x + kWind.x - kShear.x * hb * hb, r - SK_RE + kWind.z, kCam.z + p.z + kWind.y - kShear.y * hb * hb); }\n",
                     "float3 sk_world(float3 p) { float r = length(p); float hb = max(r - SK_RE - kLayer.x, 0.0); return sk_warp(float3(kCam.x + p.x + kWind.x - kShear.x * hb * hb, r - SK_RE + kWind.z, kCam.z + p.z + kWind.y - kShear.y * hb * hb)); }\n");
        n = text_sub(out, cap, n, "float sk_mid(float2 xz) {\n", "float sk_mid(float2 xz) {\n xz = sk_warp(float3(xz.x, 0.0, xz.y)).xz;\n");
    } else if (part == 1) {
        /* the clouds' extinction steepened as their light's (sk_dv): a cumulus's edge sharp; the rain's shafts through the
           warp */
        n = text_sub(out, cap, n, "    float sig = d * kCloud.z;\n", "    float sig = saturate(d * 3.0) * kCloud.z;\n");
        n = text_sub(out, cap, n, "   float2 xr = kCam.xz + pr.xz + kWind.xy;\n",
                     "   float2 xr = sk_warp(float3(kCam.x + pr.x + kWind.x, 0.0, kCam.z + pr.z + kWind.y)).xz;\n");
    } else if (part == 2) {
        /* the shadow map through the same warped volume */
        n = text_sub(out, cap, n, "   float3 w = float3(X + L.x * t + kWind.x - kShear.x * hb * hb, hgt + kWind.z, Z + L.z * t + kWind.y - kShear.y * hb * hb);\n",
                     "   float3 w = sk_warp(float3(X + L.x * t + kWind.x - kShear.x * hb * hb, hgt + kWind.z, Z + L.z * t + kWind.y - kShear.y * hb * hb));\n");
    }
    return n;
}

/* ~Sky Cloud Layers in the program's text (written when the choice is on, read once a run; sky_clouds.c lay_veil,
   lay_cells, lay_cirrus, mid_tau, high_tau: the same fields). Part 0: sk_mid and sk_high remade. A layer's point is
   warped by the weather's map (~Sky Cloud Map; gLm the map there: its coverage's share spreads the regime's, less
   toward a full cover, its cells' strength takes the depth from 0.8 to 1.25 times); the middle layer's map, coverage,
   patches and veil are read once at the point the eye's ray meets it (sk_mid_at), its cells at each sample about it.
   sk_lprof: the share of the middle layer's height a sample finds full (a veil fills it from a density of 0.5, a cell
   is a lens, thicker where denser); sk_midtau, sk_hightau: the layers' optical depth straight across; sk_llum: a
   sample's light as the low clouds' (the sun's three octaves through the depth toward it, the powder term, the light
   diffused through it, the sky's from above through the depth over it, the ground's from below). */
static const char k_layer_funcs[] =
    "float2 sk_lr(float2 p, float c, float s) { return float2(p.x * c - p.y * s, p.x * s + p.y * c); }\n"
    "float4 gLm = float4(0.5, 0.5, 0.5, 0.5);\n"
    "float gLk = 1.0;\n"
    "float gLc = 0.0;\n"
    "float gLp = 0.5;\n"
    "float gLv = 0.0;\n"
    "float2 sk_lwarp(float2 xz) {\n"
    "#ifdef SK_LMAP\n"
    " float3 w = sk_warp(float3(xz.x, 0.0, xz.y));\n"
    " gLm = gM;\n"
    " return w.xz;\n"
    "#else\n"
    " gLm = float4(0.5, 0.5, 0.5, 0.5);\n"
    " return xz;\n"
    "#endif\n"
    "}\n"
    "float sk_lveil(float2 xz) {\n"
    " float s = 64.0 / 9000.0;\n"
    " float a = sk_noise(float3(sk_lr(xz, 0.8196, 0.5729) * s, 5.5)).a;\n"
    " float b = sk_noise(float3(sk_lr(xz, -0.4447, 0.8957) * (s * 2.43) + 17.0, 9.5)).a;\n"
    " return a * 0.62 + b * 0.38;\n"
    "}\n"
    "float sk_lcells(float2 xz) {\n"
    " float s = 64.0 / 9000.0;\n"
    " float a = sk_noise(float3(sk_lr(xz, 0.61566, 0.78801) * (s * 3.1), 9.5)).b;\n"
    " float b = sk_noise(float3(sk_lr(xz, 0.3902, 0.9208) * (s * 2.17) + 29.0, 37.5)).b;\n"
    " return max(a, b * 0.93) * (0.45 + 1.1 * gLp);\n"
    "}\n"
    "float2 sk_mid_at(float2 xz) {\n"
    " xz = sk_lwarp(xz);\n"
    " gLc = saturate(kMid.x + (gLm.r - 0.5) * 1.1 * (1.0 - smoothstep(0.75, 1.0, kMid.x)));\n"
    " gLk = lerp(0.8, 1.25, gLm.g);\n"
    " gLp = sk_noise(float3(sk_lr(xz, 0.9323, -0.3616) * (64.0 / 7300.0), 47.5)).a;\n"
    " gLv = kMid.y < 0.995 ? sk_lveil(xz) : 0.0;\n"
    " return xz;\n"
    "}\n"
    "float sk_mid_cells(float2 xz) { return kMid.y > 0.005 ? sk_lcells(xz) : 0.0; }\n"
    "float sk_mid_d(float cells) {\n"
    " float tv = sk_q(gLc, kQv);\n"
    " float tc = sk_q(gLc, kQc);\n"
    " return lerp(smoothstep(tv - 0.1, tv + 0.1, gLv), smoothstep(tc - 0.06, tc + 0.06, cells), kMid.y);\n"
    "}\n"
    "float sk_mid(float2 xz) { return sk_mid_d(sk_mid_cells(sk_mid_at(xz))); }\n"
    "float sk_lprof(float d, float hf) {\n"
    " float hw = lerp(saturate(d * 2.0), pow(max(d, 0.0), 0.6), kMid.y);\n"
    " return d * smoothstep(0.0, 0.22, hw - abs(hf * 2.0 - 1.0));\n"
    "}\n"
    "float sk_midtau(float d) {\n"
    " float hw = lerp(saturate(d * 2.0), pow(max(d, 0.0), 0.6), kMid.y);\n"
    " return lerp(2.6, 6.0, kMid.y) * kMid.w * gLk * d * (2.0 * smoothstep(0.0, 0.22, hw - 0.6667) + smoothstep(0.0, 0.22, hw)) / 3.0;\n"
    "}\n"
    "float sk_high(float2 xz) {\n"
    " xz = sk_lwarp(xz);\n"
    " float cov = min(saturate(kHigh.x + (gLm.r - 0.5) * 0.7 * (1.0 - smoothstep(0.8, 1.0, kHigh.x))), max(kHigh.x, 0.85));\n"
    " gLk = lerp(0.75, 1.3, gLm.g);\n"
    " float u = dot(xz, kDir2.xy);\n"
    " float v = xz.y * kDir2.x - xz.x * kDir2.y;\n"
    " float s = 64.0 / 12000.0;\n"
    " float st = lerp(1.0, 0.2, kHigh.y);\n"
    " float4 w = sk_noise(float3(u * s * 0.25, v * s * 0.6, 3.5));\n"
    " v += (w.a - 0.5) * 2500.0;\n"
    " float2 q2 = sk_lr(float2(u, v), 0.9872, 0.1593);\n"
    " float2 q3 = sk_lr(float2(u, v), 0.9940, -0.1094);\n"
    " float f = sk_noise(float3(q3.x * s * st * 3.7 + 5.0, q3.y * s * 9.3, 55.5)).a;\n"
    " float n = sk_noise(float3(u * s * st, v * s, 21.5)).a * 0.5 + sk_noise(float3(q2.x * s * st * 2.3 + 11.0, q2.y * s * 3.7, 27.5)).a * 0.32 + f * 0.18;\n"
    " float t = sk_q(cov, kQh);\n"
    " return smoothstep(t - 0.04, t + 0.12, n) * (0.45 + 0.55 * smoothstep(0.3, 0.7, f));\n"
    "}\n"
    "float sk_hightau(float d) { return 0.45 * kHigh.w * gLk * d; }\n"
    "float3 sk_llum(float od, float mu, float vu, float hf) {\n"
    " float3 lum = float3(0.0, 0.0, 0.0);\n"
    " float ao = 1.0;\n"
    " float bo = 1.0;\n"
    " float co = 1.0;\n"
    " for (int k = 0; k < 3; k++) {\n"
    "  lum += kKeyC.rgb * (ao * exp(-od * bo) * lerp(sk_hg(mu, -0.3 * co), sk_hg(mu, 0.8 * co), 0.7));\n"
    "  ao *= 0.5;\n"
    "  bo *= 0.5;\n"
    "  co *= 0.5;\n"
    " }\n"
    " return lum + kKeyC.rgb * (0.0198944 / (1.0 + 0.5 * od)) + lerp(kAmbB.rgb, kAmbT.rgb * vu, saturate(hf + 0.2)) * (1.0 - 0.5 * kCloud.w);\n"
    "}\n";

/* Part 1: the layers drawn over the air, the sun and the stars, the high one first. The high layer (thin: one sample)
   lit through half its depth toward the sun, its opacity its depth along the eye's ray (the ray's cosine to the
   layer's vertical, at least 0.25: thicker toward the horizon, four times at most). The middle layer marched in three
   samples through its thickness (350 m for cells, 900 for a veil) along the eye's ray from where it meets the layer's
   middle (four thicknesses of it at most), each lit through the depth between it and the sun's side of the layer (its
   own density and the one read once toward the sun, a quarter of the thickness away; the sun's height taken at 0.3 at
   least, a cell's side lit by a low sun through the gaps about it), its light given as the low clouds' (Beer-Lambert's
   step). Both faded with their distance as the first version's. */
static const char k_layer_body[] =
    " if (kDir2.w > 0.5 && !(ig.x > 0.0)) {\n"
    "  float mu2 = dot(dw, kKey.xyz);\n"
    "  float ly = max(abs(kKey.y), 0.3);\n"
    "  if (kHigh.x > 0.002 && camh < kHigh.z) {\n"
    "   float2 ih = sk_sphere(org, dw, SK_RE + kHigh.z);\n"
    "   float3 ph = org + dw * ih.y;\n"
    "   float czh = max(dot(dw, normalize(ph)), 0.03);\n"
    "   float dh = sk_high(kCam.xz + ph.xz + kOff2.zw);\n"
    "   if (dh > 0.0) {\n"
    "    float tvh = sk_hightau(dh);\n"
    "    float3 lh = sk_llum(tvh * 0.5 / ly, mu2, 1.0, 0.5);\n"
    "    float ah = (1.0 - exp(-tvh / max(czh, 0.25))) * exp(-ih.y / (kHaze.z * 4.0));\n"
    "    bg = lerp(bg, lh, ah);\n"
    "   }\n"
    "  }\n"
    "  if (kMid.x > 0.002 && camh < kMid.z) {\n"
    "   float hh = lerp(900.0, 350.0, kMid.y);\n"
    "   float2 im = sk_sphere(org, dw, SK_RE + kMid.z);\n"
    "   float3 pm = org + dw * im.y;\n"
    "   float czm = max(dot(dw, normalize(pm)), 0.25);\n"
    "   float lnm = hh / czm;\n"
    "   float2 wc = sk_mid_at(kCam.xz + pm.xz + kOff2.xy);\n"
    "   float sgm = lerp(2.6, 6.0, kMid.y) * kMid.w * gLk / hh;\n"
    "   float dsm = sk_mid_d(sk_mid_cells(wc + kKey.xz * (hh * 0.25 / ly)));\n"
    "   float Tm = 1.0;\n"
    "   float3 Lm = float3(0.0, 0.0, 0.0);\n"
    "   for (int i = 0; i < 3; i++) {\n"
    "    float hf = (float(i) + 0.5) / 3.0;\n"
    "    float dl = sk_mid_d(sk_mid_cells(wc + dw.xz * (lnm * (hf - 0.5))));\n"
    "    float c = sk_lprof(dl, hf);\n"
    "    if (c <= 0.0) continue;\n"
    "    float hs = kKey.y >= 0.0 ? 1.0 - hf : hf;\n"
    "    float up = sgm * 0.5 * (c + sk_lprof(dsm, kKey.y >= 0.0 ? 0.5 + 0.5 * hf : 0.5 * hf)) * hs * hh;\n"
    "    float sgc = sgm * c;\n"
    "    float odm = up / ly;\n"
    "    float3 lum = sk_llum(odm, mu2, 1.0 / (1.0 + 0.5 * up), hf);\n"
    "    float e = exp(-sgc * lnm / 3.0);\n"
    "    Lm += Tm * (lum - lum * e);\n"
    "    Tm *= e;\n"
    "   }\n"
    "   float fdm = exp(-im.y / (kHaze.z * 3.0));\n"
    "   bg = bg * (1.0 - (1.0 - Tm) * fdm) + Lm * fdm;\n"
    "  }\n"
    " }\n";

/* The text from `from` to the end of the first `until` after it made `to`; n's new length (unchanged when either is
   not there or the text does not fit). */
static size_t text_splice(char *out, size_t cap, size_t n, const char *from, const char *until, const char *to) {
    char *a = strstr(out, from), *b;
    size_t lf, lt = strlen(to);
    if (!a || (b = strstr(a, until)) == 0) return n;
    b += strlen(until);
    lf = (size_t)(b - a);
    if (n - lf + lt + 1 > cap) return n;
    memmove(a + lt, b, n - (size_t)(b - out) + 1);
    memcpy(a, to, lt);
    return n - lf + lt;
}

static size_t layers_text(int part, char *out, size_t cap, size_t n) {
    if (!sky_cloud_layers_on()) return n;
    if (part == 0) {
        /* sk_mid and sk_high (with ~Sky Cloud Map the weather's map and its warp) */
        char *t = malloc(sizeof(k_layer_funcs) + 32);
        if (!t) return n;
        snprintf(t, sizeof(k_layer_funcs) + 32, "%s%s", sky_cloud_map_on() ? "#define SK_LMAP\n" : "", k_layer_funcs);
        n = text_splice(out, cap, n, "float sk_mid(float2 xz) {\n", " return smoothstep(t - 0.04, t + 0.12, n);\n}\n", t);
        free(t);
    } else if (part == 1) {
        n = text_splice(out, cap, n, " if (kDir2.w > 0.5 && !(ig.x > 0.0)) {\n  float mu2 = dot(dw, kKey.xyz);\n", "   bg = lerp(bg, cm, am);\n  }\n }\n",
                        k_layer_body);
    } else if (part == 2) {
        /* the clouds' shadow map: the layers' depth along the sun, as the camera's sun (sun_visibility) */
        n = text_sub(out, cap, n,
                     " if (kDir2.w > 0.5 && kMid.x > 0.002) T *= 1.0 - 0.85 * saturate(sk_mid(float2(X, Z) + L.xz * (kMid.z / L.y) + kOff2.xy) * kMid.w);\n",
                     " if (kDir2.w > 0.5 && kMid.x > 0.002) T *= exp(-sk_midtau(sk_mid(float2(X, Z) + L.xz * (kMid.z / L.y) + kOff2.xy)) / max(L.y, 0.1));\n");
        n = text_sub(out, cap, n, " if (kDir2.w > 0.5 && kHigh.x > 0.002) T *= 1.0 - 0.45 * sk_high(float2(X, Z) + L.xz * (kHigh.z / L.y) + kOff2.zw) * kHigh.w;\n",
                     " if (kDir2.w > 0.5 && kHigh.x > 0.002) T *= exp(-sk_hightau(sk_high(float2(X, Z) + L.xz * (kHigh.z / L.y) + kOff2.zw)) / max(L.y, 0.1));\n");
    }
    return n;
}

/* ~True Cloud Shadows in the shadow map's text (part 2, written when the choice is on): 40 samples along the sun, the
   march left once the sun is gone (0.1 % left), with ~Sky Cloud Map the view's extinction (sk_body's sig). */
static size_t tcs_text(int part, char *out, size_t cap, size_t n) {
    if (part != 2 || !sky_true_cloud_shadows_on()) return n;
    n = text_sub(out, cap, n, " float st = (t1 - t0) / 24.0;\n", " float st = (t1 - t0) / 40.0;\n");
    n = text_sub(out, cap, n, "  for (int i = 0; i < 24; i++) {\n", "  for (int i = 0; i < 40; i++) {\n");
    n = text_sub(out, cap, n, "   od += d * kCloud.z * st;\n  }\n",
                 sky_cloud_map_on() ? "   od += saturate(d * 3.0) * kCloud.z * st;\n   if (od > 10.0) break;\n  }\n"
                                    : "   od += d * kCloud.z * st;\n   if (od > 10.0) break;\n  }\n");
    return n;
}

size_t sky_program_text(int part, char *out, size_t cap) {
    size_t n = 0;
    if (!out || !cap) return 0;
    out[0] = 0;
    /* Part 6: the beams in the air (~Beam In Air), written with the beams (lights.c); parts 5 and 7, the splashes and
       their veil, with the splashes (splash.c), whose functions follow part 0's. */
    if (part == 6) return lights_air_text(out, cap);
    if (part == 5 || part == 7 || part == 12 || part == 13) return splash_program_text(part, out, cap);
    /* Part 14: the splashes' half picture laid over the view (~Rain Splash Definition, splash_half.c); 15 the dynamic
       sky's picture laid on the dome (~Sky Cloud Definition, sky_picture.c). */
    if (part == 14) return splash_half_program_text(14, "", out, cap);
    if (part == 15) return sky_picture_program_text(out, cap);
    /* Parts 9 and 10: the drops on the camera's lens and on the rear view's mirror (~Rain Lens Drops, ~Rain Mirror
       Drops, rainfx_lens.c); 11 the drops leaving the cars (~Rain Car Drips, rainfx_drips.c). */
    if (part == 9 || part == 10) return rainfx_lens_program_text(part, out, cap);
    if (part == 11) return rainfx_drips_program_text(out, cap);
    if (part == 8) return put(out, cap, 0, "%s", k_lite);
    /* (part 0: the HDR helpers of ~Tone Mapping first, kept out of every text that does not define RFV_HDR) */
    if (part == 0) n = put(out, cap, n, "%s", k_hdr_funcs);
    n = put(out, cap, n, "%s", part == 0 ? k_funcs : part == 2 ? k_cloudmap : part == 3 ? k_drops : part == 4 ? k_rain : k_body);
    if (part <= 2) n = map_text(part, out, cap, n);
    if (part <= 2) n = layers_text(part, out, cap, n);
    n = tcs_text(part, out, cap, n);
    if (part == 0 && n < cap) n += splash_program_text(0, out + n, cap - n);
    /* the lamps' light on water (lights.c lk_drop: the rain's streaks, the splashes' veil) */
    if (part == 0 && n < cap) n += lights_drop_text(out + n, cap - n);
    return n;
}
