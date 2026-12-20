#version 440

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec2 v_localDp;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float dpr;
    float hasBackdrop;
    float dark;

    vec4 sizeAndParams;    // xy = item size (dp), z = bezelWidth (dp), w = thickness (dp)
    vec4 radii;            // TL, TR, BR, BL (dp)
    vec4 optical;          // x = strength, y = rim, z = splay, w = dispersion
    vec4 tintColor;        // rgb = tint color, a = body alpha
    vec4 tintParams;       // x = tintMix (backdrop), y = saturation, z = grain, w = cornerCurve (1=continuous, 0=circular)
    vec4 lightAndPointer;  // xy = normalized lightDir, zw = pointerPos (dp)
    vec4 pointerAndState;  // x = pointerActive, y = hoverFactor, z = pressFactor, w = backdropFlipY
    vec4 backdropRect;     // xy = UV origin in backdropTex, zw = UV size in backdropTex
    vec4 neighborMeta;     // x = neighborCount (0..6), y = bleedStrength
    vec4 neighborGeom[6];  // xy = center (local dp), zw = halfSize (dp)
    vec4 neighborColor[6]; // rgb = neighbor color, a = emission weight
};

layout(binding = 1) uniform sampler2D backdropTex;

const vec3  kRimCol        = vec3(0.97, 0.98, 1.0);
const vec2  kDefaultLight  = vec2(-0.70710678, -0.70710678);
const float kGlassEta      = 1.0 / 1.52;
const float kOpticalScale  = 1.35;

float liquidHash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec3 liquidUnpremul(vec4 c) {
    return c.rgb / max(c.a, 1e-3);
}

vec3 liquidApplyTint(vec3 refracted, float tintAmt, float sat, out float luma, out vec3 vivid) {
    luma           = dot(refracted, vec3(0.2126, 0.7152, 0.0722));
    vivid          = mix(vec3(luma), refracted, sat);
    float sdrLuma  = clamp(luma, 0.0, 1.0);
    float contrast = mix(1.0 - sdrLuma, sdrLuma, dark);
    float tintGate = smoothstep(0.0, 0.05, tintAmt);
    float effTint  = clamp(tintAmt + 0.06 * contrast * tintGate, 0.0, 0.90);
    return mix(vivid, tintColor.rgb, effTint) + mix(0.025, 0.0, dark) * tintGate;
}

vec3 liquidApplyGrain(vec3 col, float grainAmt) {
    if (grainAmt > 1e-4) {
        col += (liquidHash(gl_FragCoord.xy) + liquidHash(gl_FragCoord.xy * 1.7 + 17.0) - 1.0) * grainAmt;
    }
    return col;
}

// Analytical rounded-rect / Apple continuous squircle SDF ported from hyprlerp liquidEffect.glsl.
void liquidShapeSdf(vec2 ext, vec4 r4, vec2 pos, float bezel, float pxScale, float continuousCurve,
                    out float sdOut, out float t, out float tS, out vec2 g) {
    vec2 halfSz = 0.5 * ext;
    vec2 p      = pos - halfSz;
    // radii = (TL, TR, BR, BL) -> top row (TL, TR), bottom row (BL, BR)
    vec2 row    = mix(r4.xy, r4.wz, step(0.0, p.y));
    float minH  = min(halfSz.x, halfSz.y);
    float r     = clamp(mix(row.x, row.y, step(0.0, p.x)), 0.0, minH);
    vec2 b      = max(halfSz - vec2(r), vec2(0.0));
    vec2 q      = abs(p) - b;

    // Continuous squircle shoulder (superellipse n=3.2) for non-capsule rectangular shapes;
    // smoothly falls back to true circular arc as r -> min(halfSz).
    float capsuleFactor = smoothstep(minH * 0.80, minH * 0.98, r);
    float sqBlend = continuousCurve * (1.0 - capsuleFactor);
    float sdCirc = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
    float sd = sdCirc;
    if (sqBlend > 1e-3 && q.x > 0.0 && q.y > 0.0 && r > 1.0) {
        vec2 uq = q / r;
        float lp = pow(pow(uq.x, 3.2) + pow(uq.y, 3.2), 1.0 / 3.2);
        float sdSq = (lp - 1.0) * r;
        sd = mix(sdCirc, sdSq, sqBlend);
    }

    sdOut = sd;
    t     = max(-sd, 0.0);

    vec2 sgn = vec2(p.x < 0.0 ? -1.0 : 1.0, p.y < 0.0 ? -1.0 : 1.0);
    if (q.x > 0.0 && q.y > 0.0) {
        tS = t;
        if (sqBlend > 1e-3 && r > 1.0) {
            vec2 gCirc = normalize(q);
            vec2 gSq   = normalize(pow(max(q / r, vec2(1e-5)), vec2(2.2)));
            g = sgn * normalize(mix(gCirc, gSq, sqBlend));
        } else {
            g = sgn * normalize(q);
        }
    } else {
        float k  = clamp(bezel * 0.4, 4.0 * pxScale, 12.0 * pxScale);
        float h  = clamp(0.5 + 0.5 * (q.x - q.y) / k, 0.0, 1.0);
        float sm = mix(q.y, q.x, h) + k * h * (1.0 - h);
        tS       = max(r - sm, 0.0);
        g        = normalize(vec2(h * sgn.x, (1.0 - h) * sgn.y));
    }
}

void main() {
    float pxScale = max(dpr, 1.0);
    vec2  ext     = sizeAndParams.xy * pxScale;
    if (ext.x < 1.0 || ext.y < 1.0) {
        fragColor = vec4(0.0);
        return;
    }

    vec2  pos      = v_localDp * pxScale;
    vec4  rPx      = radii * pxScale;
    float minDim   = min(ext.x, ext.y);
    float shapeSc  = clamp(minDim / (180.0 * pxScale), 0.45, 1.0);
    float bz       = max(sizeAndParams.z * pxScale * shapeSc, 4.0 * pxScale);
    float strength = clamp(optical.x, 0.0, 1.0);

    float sd, t, tS;
    vec2  g;
    liquidShapeSdf(ext, rPx, pos, bz, pxScale, tintParams.w, sd, t, tS, g);

    // Derivative-aware smoothstep outer AA (exact across 1.0x/1.25x/1.5x/2.0x DPR & press scale).
    float aa        = max(fwidth(sd) * 0.72, 0.65);
    float edgeAlpha = 1.0 - smoothstep(-aa, aa, sd);
    if (edgeAlpha <= 1e-4) {
        fragColor = vec4(0.0);
        return;
    }

    // Curved bezel dome normal + Snell's law refraction (IOR = 1.52, exact hyprlerp math).
    float u     = clamp(tS / bz, 0.0, 1.0);
    float om    = 1.0 - u;
    float slope = min((om * sqrt(om)) / sqrt(max(u * (2.0 - u), 1e-4)), 4.0);
    vec3  n     = normalize(vec3(g * slope, 1.0));
    vec3  rd    = refract(vec3(0.0, 0.0, -1.0), n, kGlassEta);
    vec2  disp  = (rd.xy / max(-rd.z, 0.30)) * (sizeAndParams.w * pxScale * shapeSc) * kOpticalScale * strength;

    vec2 light = dot(lightAndPointer.xy, lightAndPointer.xy) > 1e-4 ? lightAndPointer.xy : kDefaultLight;

    vec3  col;
    vec3  vivid;
    float luma;
    float bodyAlpha = tintColor.a;

    if (hasBackdrop > 0.5) {
        vec2 uvSample = v_uv;
        if (pointerAndState.w > 0.5) {
            uvSample.y = 1.0 - uvSample.y;
        }
        vec2 baseUV = backdropRect.xy + uvSample * backdropRect.zw;
        vec2 dx     = dFdx(baseUV);
        vec2 dy     = dFdy(baseUV);
        vec2 uvPad  = max(1.5 * (abs(dx) + abs(dy)), vec2(0.001));
        vec2 uvMin  = uvPad;
        vec2 uvMax  = vec2(1.0) - uvPad;

        float disperse = clamp(optical.w, 0.0, 0.5) * strength;
        vec3  refracted;
        float bgAlpha;
        if (strength <= 1e-4 || (tS >= bz && t > 2.2 * pxScale)) {
            vec4 c    = texture(backdropTex, clamp(baseUV, uvMin, uvMax));
            refracted = liquidUnpremul(c);
            bgAlpha   = c.a;
        } else if (disperse <= 1e-3 || dot(disp, disp) < 0.25) {
            vec2 uv   = clamp(baseUV + disp.x * dx + disp.y * dy, uvMin, uvMax);
            vec4 c    = texture(backdropTex, uv);
            refracted = liquidUnpremul(c);
            bgAlpha   = c.a;
        } else {
            vec2 uvR  = clamp(baseUV + disp.x * (1.0 - disperse) * dx + disp.y * (1.0 - disperse) * dy, uvMin, uvMax);
            vec2 uvG  = clamp(baseUV + disp.x * dx + disp.y * dy, uvMin, uvMax);
            vec2 uvB  = clamp(baseUV + disp.x * (1.0 + disperse) * dx + disp.y * (1.0 + disperse) * dy, uvMin, uvMax);
            vec4 s0   = texture(backdropTex, uvR);
            vec4 s2   = texture(backdropTex, uvG);
            vec4 s4   = texture(backdropTex, uvB);
            refracted = vec3(liquidUnpremul(s0).r, liquidUnpremul(s2).g, liquidUnpremul(s4).b);
            bgAlpha   = s2.a;
        }

        col       = liquidApplyTint(refracted, tintParams.x, tintParams.y, luma, vivid);
        bodyAlpha = max(bgAlpha, tintColor.a);
    } else {
        // Apple WWDC25 Liquid Glass interior: ultra-clean, flat, modern glass fill
        // (zero heavy 2008 glossy dome/caustic gradients; pure optical rim + interactive hover).
        col   = tintColor.rgb;
        luma  = dot(col, vec3(0.2126, 0.7152, 0.0722));
        vivid = mix(vec3(luma), col, tintParams.y);

        float hoverL = pointerAndState.y * mix(0.04, 0.07, dark);
        float pressL = pointerAndState.z * mix(0.06, 0.11, dark);
        float ptrGlow = 0.0;
        if (pointerAndState.x > 0.5) {
            float pdDp = length(v_localDp - lightAndPointer.zw);
            float prDp = max(min(sizeAndParams.x, sizeAndParams.y) * 0.72, 28.0);
            ptrGlow = exp(-(pdDp * pdDp) / (prDp * prDp)) * pointerAndState.y * mix(0.04, 0.065, dark);
        }
        col = clamp(col + vec3(hoverL + pressL + ptrGlow), 0.0, 1.0);
    }

    // ── Physical Grazing-Ray Neighbor Reflection (LiquidGlassGroup / GlassEffectContainer) ──
    // Casts a curved-bezel grazing ray along outward normal g to test whether this edge
    // optically sees a neighboring glass element — producing Apple's tight, jewel-like
    // focused reflection (~±22° arc, ~2.2dp bevel depth) rather than a smeared fog gradient.
    float tDp = t / pxScale;
    vec3  neighborBleedRgb = vec3(0.0);
    float neighborBleedW   = 0.0;
    int   nCount           = int(neighborMeta.x + 0.5);
    if (nCount > 0 && strength > 1e-4 && tDp < 4.5) {
        float bleedGain = max(neighborMeta.y, 0.0);
        for (int i = 0; i < 6; ++i) {
            if (i >= nCount) break;
            vec2  nc   = neighborGeom[i].xy;
            vec2  nh   = neighborGeom[i].zw;
            float nr   = min(nh.x, nh.y);
            vec2  dv   = v_localDp - nc;
            vec2  bN   = max(nh - vec2(nr), vec2(0.0));
            vec2  qN   = abs(dv) - bN;
            float dist = length(max(qN, vec2(0.0))) + min(max(qN.x, qN.y), 0.0) - nr;
            if (dist > 28.0) continue;

            // Analytic grazing-ray intersection along outward bevel normal g:
            vec2  rel  = nc - v_localDp;
            float proj = dot(rel, g);
            if (proj <= 0.0 || proj > 64.0) continue;

            vec2  hitPt   = v_localDp + g * max(proj - nr * 0.25, 0.0);
            vec2  hv      = hitPt - nc;
            vec2  hq      = abs(hv) - bN;
            float rayMiss = length(max(hq, vec2(0.0))) + min(max(hq.x, hq.y), 0.0) - nr;
            // Smooth Gaussian-like grazing focus: peaks at 0° center of gap, pinches organically at ±22° tips.
            float hitCone = 1.0 - smoothstep(-10.0, 3.0, rayMiss);
            if (hitCone <= 1e-3) continue;

            float prox     = exp(-max(dist, 0.0) / 9.0);
            vec3  nCol     = neighborColor[i].rgb;
            float nEmit    = neighborColor[i].a;
            float nLuma    = dot(nCol, vec3(0.2126, 0.7152, 0.0722));
            float nChroma  = max(max(nCol.r, nCol.g), nCol.b) - min(min(nCol.r, nCol.g), nCol.b);
            float lumaDiff = max(nLuma - luma, 0.0);
            float power    = nEmit * bleedGain * (nChroma * 2.45 + lumaDiff * 0.65 + nLuma * 0.08);
            float w        = hitCone * prox * power;
            neighborBleedRgb += nCol * w;
            neighborBleedW   += w;
        }
    }

    // ── Physical Studio-Environment Liquid-Drop Glass Meniscus ─────────────────
    float rimAmt = 0.0;
    if (strength > 1e-4) {
        float rim = clamp(optical.y, 0.0, 2.0) * strength * (1.0 + pointerAndState.y * 0.16 + pointerAndState.z * 0.24);
        float sp  = clamp(optical.z, 0.0, 1.0);
        float lDot = dot(g, light);

        // Non-linear physical softbox reflection curve: broad luminous studio catch across
        // L-TL-T and R-BR-B arcs, pinching cleanly to dark ambient refraction at 315° & 135°.
        float litPos    = smoothstep(0.08, 0.78, max(lDot, 0.0));
        float litNeg    = smoothstep(0.08, 0.78, max(-lDot, 0.0)) * 0.94;
        float envSpec   = litPos + litNeg;
        float shadowArc = 1.0 - clamp(envSpec, 0.0, 1.0);

        // Variable-thickness exponential liquid meniscus: swells subtly where light catches
        // strongest and pinches razor-thin toward unlit arcs, dissolving with zero hard inner edge.
        float rimDepth = mix(0.50, 1.25, clamp(envSpec, 0.0, 1.0));
        float hairline = exp(-pow(tDp / rimDepth, 1.45));
        float rimCore  = exp(-pow(tDp / 0.80, 1.6));

        // Universal luma-adaptive refractive edge definition:
        // - Dark glass: subtle ambient refraction dip on unlit arcs (315°/135°).
        // - Light / high-key glass (luma > 0.65): crisp cool outer refractive contact shadow
        //   so bright glass pills never vanish into white backgrounds or bright skies.
        float highKey    = smoothstep(0.62, 0.92, luma);
        float outerLip   = exp(-pow(tDp / 0.70, 1.8));
        float darkDip    = rimCore * shadowArc * (hasBackdrop > 0.5 ? mix(0.14, 0.20, dark) : mix(0.11, 0.14, dark));
        float lightEdge  = outerLip * highKey * (1.0 - dark * 0.45) * mix(0.11, 0.17, shadowArc);
        col *= 1.0 - clamp(darkDip + lightEdge, 0.0, 0.28);

        float rimMask = hairline * envSpec;
        if (hasBackdrop > 0.5) {
            float fresnel    = pow(1.0 - clamp(n.z, 0.0, 1.0), mix(2.6, 1.8, sp));
            float splayDp    = mix(2.2, max(sizeAndParams.z * 0.36, 5.5), sp);
            float bevelSplay = exp(-max(tDp, 0.0) / splayDp) * fresnel;
            rimMask = hairline * (0.12 + envSpec * 0.88) + bevelSplay * (0.04 + envSpec * mix(0.10, 0.42, sp));
        }

        if (pointerAndState.x > 0.5) {
            float pdDp = length(v_localDp - lightAndPointer.zw);
            float prDp = max(62.0, min(sizeAndParams.x, sizeAndParams.y) * 0.82);
            rimMask   += exp(-(pdDp * pdDp) / (prDp * prDp)) * hairline * 0.30;
        }

        float rimHeadroom = mix(1.0, 0.72, smoothstep(0.74, 0.98, luma));
        float chroma      = max(max(col.r, col.g), col.b) - min(min(col.r, col.g), col.b);
        float spillMix    = mix(0.22, 0.78, smoothstep(0.08, 0.45, chroma));
        vec3  spillRim    = mix(kRimCol, clamp(vivid * 1.40 + 0.14, 0.0, 1.0), spillMix);

        // Variable-thickness liquid-droplet neighbor reflection:
        // Works physically in BOTH Dark mode (additive luminous bounce) and Light mode
        // (chromatic glass transmission), swelling to ~3.0dp at the belly and tapering cleanly.
        if (neighborBleedW > 1e-4) {
            vec3  bleedHue  = neighborBleedRgb / max(neighborBleedW, 1e-4);
            float bw        = clamp(neighborBleedW, 0.0, 1.0);
            float dropShape = pow(bw, 1.35);
            float dropDepth = mix(0.55, 3.05, dropShape);
            float dropBody  = exp(-pow(tDp / dropDepth, 1.35));
            float dropLip   = exp(-pow(tDp / mix(0.45, 1.25, dropShape), 1.45));

            // Keep pure optical refraction chroma (zero chalky white washout!)
            float bLuma  = dot(bleedHue, vec3(0.2126, 0.7152, 0.0722));
            vec3  bVivid = clamp(mix(vec3(bLuma), bleedHue, 1.50), 0.0, 1.0);
            vec3  darkTarget  = max(col * 0.62 + bVivid * 0.74, bVivid * 0.86);
            vec3  lightTarget = mix(col, bVivid, 0.52);
            vec3  dropTarget  = mix(darkTarget, lightTarget, highKey);
            col = mix(col, dropTarget, dropBody * dropShape * 0.70);

            vec3 bleedRim = clamp(bVivid * 1.26 + 0.06, 0.0, 1.0);
            spillRim = mix(spillRim, bleedRim, clamp(dropShape * 1.20, 0.0, 0.97));
            rimMask  = max(rimMask, dropLip * dropShape * 1.05);
        }

        // On high-key light glass, shift the crisp white specular highlight slightly inward
        // (~0.6dp) so it pairs cleanly inside the hairline refractive contact edge.
        float litRimMask = mix(rimMask, rimMask * smoothstep(0.0, 0.55, tDp), highKey * (1.0 - dark));
        rimAmt = clamp(litRimMask * rim * rimHeadroom, 0.0, 0.92);
        col    = mix(col, spillRim, rimAmt * 0.42)
               + spillRim * (rimAmt * 0.54) * (1.0 - clamp(col, 0.0, 1.0) * 0.34);
    }

    col = liquidApplyGrain(col, tintParams.z);

    // Specular glass rim stays luminous even on ultra-clear translucent glass pills.
    float finalAlpha = clamp(max(bodyAlpha, rimAmt * 0.88), 0.0, 1.0) * edgeAlpha * qt_Opacity;
    fragColor = vec4(max(col, vec3(0.0)) * finalAlpha, finalAlpha);
}
