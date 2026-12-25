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
    vec4 neighborMeta;     // x = neighborCount (0..6), y = bleedStrength, z = blurRadius (dp), w = styleMode (0=Regular,1=Clear,2=Control,3=Tinted/Subtle)
    vec4 neighborGeom[6];  // xy = center (local dp), zw = halfSize (dp)
    vec4 neighborColor[6]; // rgb = neighbor color, a = emission weight
};

layout(binding = 1) uniform sampler2D backdropTex;

const vec2 kDefaultLight = vec2(0.0, -1.0);

struct GlassOpticalParams {
    float ovalization;
    float innerAmtDp;
    float innerHeightDp;
    float outerAmtDp;
    float outerHeightDp;
    float refDist0;
    float refDist1;
    float refOpacity;
    float blurFillDarken;
    float blurFillRadiusDp;
    float wallMinBlur;
    bool  isRegular;
    bool  isClear;
    bool  isControl;
    bool  isTinted;
    bool  isLightRegular;
};

// ── Math & Color Utilities ──

float liquidHash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec3 liquidUnpremul(vec4 c) {
    return c.rgb / max(c.a, 1e-3);
}

// Quarter-circle displacement profile: amount at depth=0, smoothly 0 at depth=height.
float liquidQc(float depthDp, float amountDp, float heightDp) {
    if (heightDp <= 1e-4) return 0.0;
    float t = clamp(depthDp / heightDp, 0.0, 1.0);
    return amountDp * (1.0 - sqrt(clamp(t * (2.0 - t), 0.0, 1.0)));
}

// 4-stop piecewise-linear blur radius ramp driven by (disp + signedDist).
float liquidBlurRadius4Stop(float x, float blurRadius, vec4 dists, vec4 alphas) {
    vec3  d0 = dists.xyz;
    vec3  d1 = dists.yzw;
    vec3  w  = clamp((vec3(x) - d0) / max(d1 - d0, vec3(1e-4)), 0.0, 1.0);
    float ba = alphas.x - dot(alphas.yzw, w);
    return max(ba * blurRadius, 0.0);
}

// Degree-5 Gaussian CDF approximation for analytic inner ring shadow falloff.
float liquidGaussianCdf(float x) {
    float t  = clamp(0.25 * x + 0.5, 0.0, 1.0) * 4.0 - 2.0;
    float t2 = t * t;
    return (((0.00295448 * t2 - 0.0344543) * t2 + 0.168213) * t2 - 0.560546) * t + 0.5;
}

// BT.709 YCC tone & saturation composite: algebraic identity Y' + sat * (RGB - Y) (exact to 7 digits).
vec3 liquidYccComposite(vec3 rgb, float whitePt, float blackPt, float sat, vec4 fillCol) {
    float y      = dot(rgb, vec3(0.21260, 0.71520, 0.07220));
    float y2     = (whitePt - blackPt) * y + blackPt;
    vec3  outRgb = vec3(y2) + (rgb - vec3(y)) * sat;
    return outRgb * (1.0 - fillCol.a) + fillCol.rgb * fillCol.a;
}

// Saturation-preserving luminance headroom compression.
vec3 liquidMaxLumaCompress(vec3 rgb, float maxLumaComp) {
    if (maxLumaComp <= 1e-4) return rgb;
    float L = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    float f = clamp(1.0 - L * maxLumaComp, 0.0, 1.0);
    return mix(vec3(f * L), f * rgb, 1.0 + 0.30 * (1.0 - f));
}

// Saturation-boosting rim color matrix.
vec3 liquidVibrantRim(vec3 bg) {
    vec3 v = vec3(
         2.6705 * bg.r - 1.1088 * bg.g - 0.1117 * bg.b + 0.05,
        -0.3295 * bg.r + 1.8914 * bg.g - 0.1119 * bg.b + 0.05,
        -0.3297 * bg.r - 1.1084 * bg.g + 2.8881 * bg.b + 0.05
    );
    return clamp(v, 0.0, 1.25);
}

vec3 liquidApplyGrain(vec3 col, float grainAmt) {
    if (grainAmt > 1e-4) {
        col += (liquidHash(gl_FragCoord.xy) + liquidHash(gl_FragCoord.xy * 1.7 + 17.0) - 1.0) * grainAmt;
    }
    return col;
}

// ── Continuous Supercircle SDF ──

// Rational degree-4 supercircle SDF (1.528665 lead ratio) with smooth circular arc blend.
void liquidSupercircleSdf(vec2 pAbs, vec2 halfSz, float radius, vec2 arg2,
                          out float sdOut, out vec2 gAbsOut) {
    float r = abs(radius);
    if (r <= 1e-4) {
        vec2  q    = pAbs - halfSz;
        vec2  posQ = max(q, vec2(0.0));
        float pLen = length(posQ);
        sdOut      = pLen + min(max(q.x, q.y), 0.0);
        vec2 gCor  = pLen > 1e-6 ? (posQ / pLen) : vec2(0.0);
        vec2 gEdg  = q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
        gAbsOut    = (gCor.x + gCor.y) > 0.0 ? gCor : gEdg;
        return;
    }

    vec2  qBox  = pAbs - halfSz;
    // Exact 3-instruction fast path for circles (keypad/toolbar round glass buttons).
    if (abs(halfSz.x - halfSz.y) < 0.5 && r >= min(halfSz.x, halfSz.y) - 0.5) {
        float pLen = length(pAbs);
        sdOut      = pLen - r;
        gAbsOut    = pLen > 1e-5 ? (pAbs / pLen) : vec2(1.0, 0.0);
        return;
    }
    float rLead = r * 1.528665;
    vec2  qLead = qBox + vec2(rLead);

    // Exact algebraic fast paths for non-corner regions (~90% of a rounded rect/pill).
    if (qLead.x <= 0.0 && qLead.y <= 0.0) {
        sdOut   = max(qBox.x, qBox.y);
        gAbsOut = qBox.x > qBox.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
        return;
    }
    if (qLead.x <= 0.0 && qBox.y >= -r) {
        sdOut   = qBox.y;
        gAbsOut = vec2(0.0, 1.0);
        return;
    }
    if (qLead.y <= 0.0 && qBox.x >= -r) {
        sdOut   = qBox.x;
        gAbsOut = vec2(1.0, 0.0);
        return;
    }

    float rEff  = mix(rLead, r, max(arg2.x, arg2.y));
    vec2  qEff  = qBox + vec2(rEff);
    vec2  qNorm = max(qLead / max(rLead, 1e-5), vec2(0.0));

    float L  = length(qNorm);
    float mx = max(qNorm.x, qNorm.y);
    float mn = min(qNorm.x, qNorm.y);
    float t  = mx > 0.0 ? clamp(mn / mx, 0.0, 1.0) : 0.0;

    float poly   = (((-0.926054 * t + 3.15601) * t - 3.64122) * t + 1.26803) * t + 0.268531;
    float dSuper = (L + 1.0) - 1.0 / max(1.0 - t * t * clamp(L, 0.0, 1.0) * poly, 1e-4);

    vec2  qCirc = max(qNorm * 1.528665 - vec2(0.528665), vec2(0.0));
    float dCirc = length(qCirc) * 0.65416556 + 0.34583443;

    float dBlend;
    if (mx <= 0.0) {
        dBlend = mix(dSuper, dCirc, max(arg2.x, arg2.y)) - 1.0;
    } else {
        float mX = mix(dSuper, dCirc, arg2.x);
        float mY = mix(dSuper, dCirc, arg2.y);
        float s  = qNorm.y > qNorm.x ? 1.0 : -1.0;
        dBlend   = mix(mX, mY, clamp(0.5 - s + s * t, 0.0, 1.0)) - 1.0;
    }

    sdOut = min(max(qEff.x, qEff.y), 0.0) + rLead * dBlend;

    vec2  posQ = max(qEff, vec2(0.0));
    float pLen = length(posQ);
    vec2  gCor = pLen > 1e-6 ? (posQ / pLen) : vec2(0.0);
    vec2  gEdg = qEff.x > qEff.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    gAbsOut    = (gCor.x + gCor.y) > 0.0 ? gCor : gEdg;
}

// Evaluates signed distance (negative inside), pure outward normal gRaw, and ovalized normal gOval.
void liquidShapeSdf(vec2 ext, vec4 r4, vec2 pos, float continuousCurve, float ovalization,
                    out float sdOut, out vec2 gRaw, out vec2 gOval) {
    vec2  halfSz = 0.5 * ext;
    vec2  p      = pos - halfSz;
    vec2  row    = mix(r4.xy, r4.wz, step(0.0, p.y));
    float minH   = min(halfSz.x, halfSz.y);
    float r      = clamp(mix(row.x, row.y, step(0.0, p.x)), 0.0, minH);
    vec2  sgn    = vec2(p.x >= 0.0 ? 1.0 : -1.0, p.y >= 0.0 ? 1.0 : -1.0);
    vec2  arg2   = (continuousCurve > 0.5 && r > 1e-4)
        ? clamp(vec2(2.8915570) - 1.4457785 * (2.0 * halfSz) / (1.528665 * r), vec2(0.0), vec2(1.0))
        : vec2(1.0);

    vec2 gAbs;
    liquidSupercircleSdf(abs(p), halfSz, r, arg2, sdOut, gAbs);
    gRaw = gAbs * sgn;

    // Elliptical gradient ovalization sweeps refracted normals organically around corners.
    vec2  ovalV   = vec2(p.x, p.y * halfSz.x / max(halfSz.y, 1.0));
    float ovalL   = length(ovalV);
    vec2  ovalN   = ovalL > 1e-4 ? (ovalV / ovalL) : gRaw;
    vec2  blended = mix(gRaw, ovalN, clamp(ovalization, 0.0, 1.0));
    float bLen    = length(blended);
    gOval         = bLen > 1e-4 ? (blended / bLen) : gRaw;
}

// ── Backdrop Sampling & Material Stages ──

// 5-tap rotated diamond filter with hardware trilinear mip LOD (smooth isotropic blur at ~2.6x lower bandwidth).
vec4 sampleBackdropBase(vec2 uv, vec2 dx, vec2 dy, vec2 uvMin, vec2 uvMax, float blurPx) {
    if (blurPx <= 0.65) {
        return textureLod(backdropTex, clamp(uv, uvMin, uvMax), 0.0);
    }
    float lod = clamp(log2(max(blurPx * 0.42, 1.0)), 0.0, 4.5);
    vec2  rad = vec2(blurPx * 0.68);
    vec2  d0  = ( 0.92388 * rad.x) * dx + ( 0.38268 * rad.y) * dy;
    vec2  d1  = (-0.38268 * rad.x) * dx + ( 0.92388 * rad.y) * dy;

    vec4 acc = textureLod(backdropTex, clamp(uv, uvMin, uvMax), lod) * 0.28;
    acc += textureLod(backdropTex, clamp(uv + d0, uvMin, uvMax), lod) * 0.18;
    acc += textureLod(backdropTex, clamp(uv - d0, uvMin, uvMax), lod) * 0.18;
    acc += textureLod(backdropTex, clamp(uv + d1, uvMin, uvMax), lod) * 0.18;
    acc += textureLod(backdropTex, clamp(uv - d1, uvMin, uvMax), lod) * 0.18;
    return acc;
}

// Single-tap hardware trilinear mip LOD fetch for secondary optical layers (dispersion R/B, reflection, darken, bleed).
vec4 sampleBackdropTap(vec2 uv, vec2 uvMin, vec2 uvMax, float blurPx) {
    float lod = blurPx <= 0.65 ? 0.0 : clamp(log2(max(blurPx * 0.62, 1.0)), 0.0, 5.0);
    return textureLod(backdropTex, clamp(uv, uvMin, uvMax), lod);
}

GlassOpticalParams glassResolveParams(float styleMode, float minDimDp, float strength) {
    GlassOpticalParams p;
    p.isClear        = (styleMode > 0.5 && styleMode < 1.5);
    p.isControl      = (styleMode >= 1.5 && styleMode < 2.5);
    p.isTinted       = (styleMode >= 2.5);
    p.isRegular      = (!p.isClear && !p.isControl && !p.isTinted);
    p.isLightRegular = (p.isRegular && dark <= 0.5);

    float sizeFrac  = clamp(minDimDp / 200.0, 0.14, 1.0);
    float heightCap = clamp(minDimDp * 0.32 / 20.0, 0.28, 1.0);
    float tileFrac  = clamp(minDimDp / 180.0, 0.26, 1.0);

    if (p.isControl) {
        p.ovalization      = 0.28;
        p.innerAmtDp       = -mix(58.0, 80.0, tileFrac) * strength;
        p.innerHeightDp    =  mix(18.0, 21.0, tileFrac);
        p.outerAmtDp       =  mix(18.0, 30.0, tileFrac) * strength;
        p.outerHeightDp    =  mix(10.0, 16.0, tileFrac);
        p.refDist0         = -15.0 * clamp(minDimDp / 60.0, 0.65, 1.15);
        p.refDist1         = -1.0;
        p.refOpacity       = 0.36;
        p.blurFillDarken   = 0.0;
        p.blurFillRadiusDp = 0.0;
        p.wallMinBlur      = 0.62;
    } else if (p.isClear) {
        p.ovalization      = 0.34;
        p.innerAmtDp       = -mix(24.0, 64.0, tileFrac) * strength;
        p.innerHeightDp    =  mix(12.5, 20.0, tileFrac);
        p.outerAmtDp       =  40.0 * sizeFrac * strength;
        p.outerHeightDp    =  25.0 * sizeFrac;
        p.refDist0         = -8.0 * heightCap;
        p.refDist1         = -1.0;
        p.refOpacity       = 0.24;
        p.blurFillDarken   = 0.0;
        p.blurFillRadiusDp = 0.0;
        p.wallMinBlur      = 0.20;
    } else if (p.isTinted) {
        p.ovalization      = 0.30;
        p.innerAmtDp       = -38.0 * tileFrac * strength;
        p.innerHeightDp    =  14.0 * heightCap;
        p.outerAmtDp       =  12.0 * tileFrac * strength;
        p.outerHeightDp    =   8.0 * heightCap;
        p.refDist0         = -6.0 * heightCap;
        p.refDist1         = -1.0;
        p.refOpacity       = 0.20;
        p.blurFillDarken   = 0.0;
        p.blurFillRadiusDp = 0.0;
        p.wallMinBlur      = 0.58;
    } else {
        p.ovalization      = 0.30;
        p.innerAmtDp       = -mix(28.0, 64.0, tileFrac) * strength;
        p.innerHeightDp    =  mix(13.0, 20.0, tileFrac);
        p.outerAmtDp       =  50.0 * sizeFrac * strength;
        p.outerHeightDp    =  40.0 * sizeFrac;
        p.refDist0         = -8.0 * heightCap;
        p.refDist1         = -1.0;
        p.refOpacity       = 0.42;
        p.blurFillDarken   = dark > 0.5 ? 0.35 : 0.15;
        p.blurFillRadiusDp = 10.0;
        p.wallMinBlur      = p.isLightRegular ? 0.65 : 0.58;
    }
    return p;
}

vec3 liquidApplyFaceMatrix(vec3 refracted, float tintAmt, float sat, GlassOpticalParams p, out float luma) {
    luma       = dot(refracted, vec3(0.2126, 0.7152, 0.0722));
    float sdrL = clamp(luma, 0.0, 1.0);

    if (p.isControl) {
        vec3  comp    = liquidMaxLumaCompress(refracted, 0.12);
        float blackPt = mix(0.065, 0.085, smoothstep(0.35, 0.85, sdrL));
        float effSat  = clamp(max(sat, 1.28), 1.0, 1.42);
        return clamp(liquidYccComposite(comp, 0.84, blackPt, effSat, vec4(1.0, 1.0, 1.0, 0.035)), 0.0, 1.25);
    }

    if (p.isClear) {
        float brightBg = smoothstep(0.60, 0.94, sdrL);
        float whitePt  = mix(1.04, 0.96, brightBg);
        float blackPt  = mix(0.03, 0.08, brightBg);
        vec4  fillCol  = vec4(0.95, 0.96, 0.98, mix(0.02, 0.14, brightBg));
        return clamp(liquidYccComposite(refracted, whitePt, blackPt, clamp(sat, 1.0, 1.22), fillCol), 0.0, 1.25);
    }

    if (p.isTinted) {
        float whitePt = dark > 0.5 ? 0.70 : 0.98;
        float blackPt = dark > 0.5 ? 0.06 : 0.16;
        return clamp(liquidYccComposite(refracted, whitePt, blackPt, sat, vec4(tintColor.rgb, clamp(tintAmt, 0.0, 0.85))), 0.0, 1.25);
    }

    if (dark > 0.5) {
        vec3  comp  = liquidMaxLumaCompress(refracted, 0.25);
        float fillA = clamp(tintAmt * 0.68, 0.22, 0.54);
        return clamp(liquidYccComposite(comp, 0.68, 0.08, clamp(sat, 1.0, 1.26), vec4(tintColor.rgb, fillA)), 0.0, 1.20);
    }

    float fillA = clamp(tintAmt * 0.60 + 0.12 * (1.0 - sdrL), 0.22, 0.52);
    return clamp(liquidYccComposite(refracted, 1.03, 0.24, clamp(sat, 1.0, 1.30), vec4(tintColor.rgb, fillA)), 0.0, 1.15);
}

// Grazing-ray color coupling from sibling surfaces inside a shared LiquidGlassGroup.
void glassCollectNeighborBleed(vec2 gRaw, float depthDp, float luma, float strength,
                               out vec3 bleedRgb, out float bleedW) {
    bleedRgb = vec3(0.0);
    bleedW   = 0.0;
    int nCount = int(neighborMeta.x + 0.5);
    if (nCount <= 0 || strength <= 1e-4 || depthDp >= 14.0) return;

    float bleedGain = max(neighborMeta.y, 0.0);
    for (int i = 0; i < 6; ++i) {
        if (i >= nCount) break;
        vec2  nc   = neighborGeom[i].xy;
        vec2  nh   = neighborGeom[i].zw;
        float nr   = min(nh.x, nh.y);
        vec2  bN   = max(nh - vec2(nr), vec2(0.0));
        vec2  qN   = abs(v_localDp - nc) - bN;
        float dist = length(max(qN, vec2(0.0))) + min(max(qN.x, qN.y), 0.0) - nr;
        if (dist > 34.0) continue;

        vec2  rel    = nc - v_localDp;
        float relLen = length(rel);
        if (relLen <= 1e-4) continue;
        float align = dot(rel / relLen, gRaw);
        if (align <= 0.0) continue;

        // Smooth C-infinity angular lobe + soft distance decay (no hard ray-miss cutoff).
        float angCone  = pow(align, 2.6);
        float prox     = exp(-max(dist, 0.0) / 11.0) * (1.0 - smoothstep(26.0, 34.0, dist));
        vec3  nCol     = neighborColor[i].rgb;
        float nEmit    = neighborColor[i].a;
        float nLuma    = dot(nCol, vec3(0.2126, 0.7152, 0.0722));
        float nChroma  = max(max(nCol.r, nCol.g), nCol.b) - min(min(nCol.r, nCol.g), nCol.b);
        float lumaDiff = max(nLuma - luma, 0.0);
        float w        = angCone * prox * nEmit * bleedGain * (nChroma * 2.50 + lumaDiff * 0.60 + nLuma * 0.08);
        bleedRgb += nCol * w;
        bleedW   += w;
    }
}

// Studio-environment diagonal liquid-drop meniscus + neighbor optics for self-lit glass controls
// (keypad buttons, toolbar orbs, primary pills with no live backdrop texture).
vec3 glassApplySelfLitMeniscus(vec3 col, vec2 gRaw, vec2 light, float depthDp,
                               float minDimDp, float luma, float strength,
                               vec3 neighborBleedRgb, float neighborBleedW, out float rimAmt) {
    rimAmt = 0.0;
    if (strength <= 1e-4 || depthDp > 14.0) return col;

    const vec3 kRimCol = vec3(0.95, 0.97, 1.0);
    float rim  = clamp(optical.y, 0.0, 2.0) * strength * (1.0 + pointerAndState.y * 0.16 + pointerAndState.z * 0.24);
    float lDot = dot(gRaw, light);

    // Broad studio catch across 10:30 (TL) and 4:30 (BR) arcs, pinching cleanly to dark ambient refraction at 315° & 135°.
    float litPos    = smoothstep(0.08, 0.78, max(lDot, 0.0));
    float litNeg    = smoothstep(0.08, 0.78, max(-lDot, 0.0)) * 0.94;
    float envSpec   = litPos + litNeg;
    float shadowArc = 1.0 - clamp(envSpec, 0.0, 1.0);

    // Variable-thickness exponential liquid meniscus dissolving inward with zero hard edge.
    float rimDepth = mix(0.50, 1.25, clamp(envSpec, 0.0, 1.0));
    float hairline = exp(-pow(depthDp / rimDepth, 1.45));
    float rimCore  = exp(-pow(depthDp * 1.25, 1.6));

    float highKey   = smoothstep(0.62, 0.92, luma);
    float outerLip  = exp(-pow(depthDp * 1.4285714, 1.8));
    float darkDip   = rimCore * shadowArc * mix(0.11, 0.14, dark);
    float lightEdge = outerLip * highKey * (1.0 - dark * 0.45) * mix(0.11, 0.17, shadowArc);
    col *= 1.0 - clamp(darkDip + lightEdge, 0.0, 0.28);

    float rimMask = hairline * envSpec;
    if (pointerAndState.x > 0.5 && hairline > 1e-4) {
        vec2  pdDp = v_localDp - lightAndPointer.zw;
        float prDp = max(62.0, minDimDp * 0.82);
        rimMask   += exp(-dot(pdDp, pdDp) / (prDp * prDp)) * hairline * 0.30;
    }

    vec3  vivid       = mix(vec3(luma), col, tintParams.y);
    float rimHeadroom = mix(1.0, 0.72, smoothstep(0.74, 0.98, luma));
    float chroma      = max(max(col.r, col.g), col.b) - min(min(col.r, col.g), col.b);
    float spillMix    = mix(0.22, 0.78, smoothstep(0.08, 0.45, chroma));
    vec3  spillRim    = mix(kRimCol, clamp(vivid * 1.40 + 0.14, 0.0, 1.0), spillMix);

    // Smooth optical neighbor color bleed with soft-knee compression (no flat plateau or radial cliff).
    if (neighborBleedW > 1e-4) {
        vec3  bleedHue  = neighborBleedRgb / max(neighborBleedW, 1e-4);
        float bw        = neighborBleedW / (0.85 + neighborBleedW);
        float dropShape = pow(bw, 1.15);
        float dropDepth = mix(1.20, 4.40, dropShape);
        float radTail   = 1.0 - smoothstep(10.0, 14.0, depthDp);
        float dropBody  = exp(-pow(depthDp / dropDepth, 1.45)) * radTail;
        float dropLip   = exp(-pow(depthDp / mix(0.55, 1.65, dropShape), 1.50)) * radTail;

        float bLuma       = dot(bleedHue, vec3(0.2126, 0.7152, 0.0722));
        vec3  bVivid      = clamp(mix(vec3(bLuma), bleedHue, 1.40), 0.0, 1.0);
        vec3  darkTarget  = mix(col, max(col * 0.70 + bVivid * 0.58, bVivid * 0.65), 0.85);
        vec3  lightTarget = mix(col, bVivid, 0.44);
        col = mix(col, mix(darkTarget, lightTarget, highKey), dropBody * dropShape * 0.58);

        vec3 bleedRim = clamp(bVivid * 1.24 + 0.06, 0.0, 1.0);
        spillRim = mix(spillRim, bleedRim, clamp(dropShape * 1.10, 0.0, 0.92));
        rimMask  = max(rimMask, dropLip * dropShape * 0.95);
    }

    float litRimMask = mix(rimMask, rimMask * smoothstep(0.0, 0.55, depthDp), highKey * (1.0 - dark));
    rimAmt = clamp(litRimMask * rim * rimHeadroom, 0.0, 0.92);
    return mix(col, spillRim, rimAmt * 0.42)
         + spillRim * (rimAmt * 0.54) * (1.0 - clamp(col, 0.0, 1.0) * 0.34);
}

// Analytic Gaussian-ERF inner ring shadow masked inside the tile.
vec3 glassApplyRingShadow(vec3 col, vec2 gRaw, float depthDp, float strength, GlassOpticalParams p) {
    // Gaussian CDF is identically zero beyond depthDp >= 21.2 dp.
    if (strength <= 1e-4 || p.isClear || depthDp > 21.5) return col;
    // First-order SDF projection along outward normal avoids a 2nd per-pixel supercircle SDF evaluation.
    float dRingDp = -depthDp - 3.0 * gRaw.y;
    if (dRingDp <= -18.15) return col;
    float ringOpacity = p.isControl ? 0.065 : (p.isLightRegular ? 0.05 : 0.06);
    float ringRadius  = 5.0;
    float ringStroke  = 4.0;
    float invR        = 0.70710678 / ringRadius;
    float ringBand    = clamp(liquidGaussianCdf(dRingDp * invR) - liquidGaussianCdf((dRingDp + ringStroke) * invR), 0.0, 1.0);
    float ringA       = ringBand * ringOpacity * strength * smoothstep(0.55, 1.45, depthDp);
    return col * (1.0 - ringA);
}

// Dual-lobe rational key-fill highlight, Hermite bevel wall bias, and specular rim.
vec3 glassApplyKeyFillRim(vec3 col, vec2 gRaw, vec2 light, float depthDp, float aaDp,
                          float minDimDp, float luma, float strength, GlassOpticalParams p,
                          vec3 neighborBleedRgb, float neighborBleedW, out float rimAmt) {
    rimAmt = 0.0;
    if (strength <= 1e-4 || (depthDp > 9.5 && neighborBleedW <= 1e-4)) return col;

    float rim     = clamp(optical.y, 0.0, 2.0) * strength * (1.0 + pointerAndState.y * 0.16 + pointerAndState.z * 0.24);
    float highKey = smoothstep(0.62, 0.92, clamp(luma, 0.0, 1.0));

    float dp           = dot(light, gRaw);
    float spreadCos    = p.isClear ? 0.24817545 : 0.25881606;
    float invSpreadDen = p.isClear ? 1.3300974 : 1.3491927;
    vec2  rawLobes     = clamp((vec2(dp, -dp) - vec2(spreadCos)) * invSpreadDen, 0.0, 1.0);
    vec2  curvLobes    = rawLobes / (vec2(1.0) + vec2(0.40) * (vec2(1.0) - rawLobes));
    float dirLit       = clamp(curvLobes.x + curvLobes.y, 0.0, 1.0);

    // Subtle recessed bevel wall on unlit flanks just inside the outer rim.
    float unlitRaw = clamp(1.0 - dirLit * 1.45, 0.0, 1.0);
    if (depthDp > 0.55 && depthDp < 8.5 && unlitRaw > 1e-4) {
        float unlitFlank  = unlitRaw * sqrt(sqrt(unlitRaw));
        float troughRise  = smoothstep(0.55, 1.15, depthDp);
        float troughDecay = exp(-pow(max(depthDp - 1.20, 0.0) * 0.6451613, 1.30));
        float negH        = troughRise * troughDecay * unlitFlank * strength;
        float negBias     = p.isControl ? -0.115 : (p.isClear ? -0.065 : -0.055);
        col = max(col * (1.0 + (negBias * negH) * (3.0 - 2.0 * clamp(col, 0.0, 1.0))), vec3(0.0));
    }

    // Anti-aliased specular rim band + lit 12:00/6:00 Hermite highlight shoulder.
    float fwDp      = max(aaDp, 0.40);
    float rimW      = max(mix(0.98, 1.48, dirLit), fwDp * 1.45);
    float tRim      = clamp(depthDp / rimW, 0.0, 1.0);
    float innerEdge = 1.0 - smoothstep(rimW - fwDp * 0.85, rimW + fwDp * 0.65, depthDp);
    float bandFall  = mix(innerEdge, 1.0 - smoothstep(0.0, 1.0, tRim), 0.72);
    float razorLip  = bandFall * innerEdge;
    float shoulder  = 0.0;
    if (dirLit > 1e-4 && depthDp > 0.02) {
        shoulder = smoothstep(0.02, 0.35, depthDp)
                 * exp(-pow(max(depthDp - 0.50, 0.0) * 0.5128205, 1.35))
                 * pow(dirLit, 1.35) * 0.24;
        col = col * (1.0 + (0.30 * shoulder * strength) * (3.0 - 2.0 * clamp(col, 0.0, 1.0)));
    }

    float flankRim = p.isControl ? 0.22 : (p.isClear ? 0.18 : 0.14);
    float rimMask  = razorLip * (flankRim + dirLit * (1.0 - flankRim)) + shoulder * 0.52;

    if (pointerAndState.x > 0.5 && razorLip > 1e-4) {
        vec2  pdDp = v_localDp - lightAndPointer.zw;
        float prDp = max(62.0, minDimDp * 0.82);
        rimMask   += exp(-dot(pdDp, pdDp) / (prDp * prDp)) * razorLip * 0.28;
    }

    vec3 rimCol = mix(liquidVibrantRim(col), vec3(1.0), p.isControl ? 0.64 : (p.isLightRegular ? 0.70 : 0.52));

    if (neighborBleedW > 1e-4) {
        vec3  bleedHue  = neighborBleedRgb / max(neighborBleedW, 1e-4);
        float bw        = neighborBleedW / (0.85 + neighborBleedW);
        float dropShape = pow(bw, 1.15);
        float radTail   = 1.0 - smoothstep(10.0, 14.0, depthDp);
        float dropBody  = exp(-pow(depthDp / mix(1.20, 4.40, dropShape), 1.45)) * radTail;
        float dropLip   = exp(-pow(depthDp / mix(0.55, 1.65, dropShape), 1.50)) * radTail;

        float bLuma       = dot(bleedHue, vec3(0.2126, 0.7152, 0.0722));
        vec3  bVivid      = clamp(mix(vec3(bLuma), bleedHue, 1.35), 0.0, 1.0);
        vec3  darkTarget  = mix(col, max(col * 0.70 + bVivid * 0.58, bVivid * 0.65), 0.85);
        vec3  lightTarget = mix(col, bVivid, 0.44);
        col = mix(col, mix(darkTarget, lightTarget, highKey), dropBody * dropShape * 0.58);

        rimCol  = mix(rimCol, clamp(bVivid * 1.22 + 0.06, 0.0, 1.0), clamp(dropShape * 1.10, 0.0, 0.92));
        rimMask = max(rimMask, dropLip * dropShape * 0.95);
    }

    if (rimMask <= 1e-4) return col;

    float rimGain = p.isControl ? 0.96 : (p.isLightRegular ? 1.02 : (p.isClear ? 0.96 : 0.84));
    rimAmt        = clamp(rimMask * rim * rimGain, 0.0, 0.95);
    vec3 lifted   = max(col, rimCol);
    return mix(col, lifted, rimAmt * 0.52) + rimCol * (rimAmt * 0.48) * (1.0 - clamp(col, 0.0, 1.0) * 0.30);
}

void main() {
    float pxScale = max(dpr, 1.0);
    vec2  ext     = sizeAndParams.xy * pxScale;
    if (ext.x < 1.0 || ext.y < 1.0) {
        discard;
    }

    vec2  pos      = v_localDp * pxScale;
    vec4  rPx      = radii * pxScale;
    float minDimDp = min(sizeAndParams.x, sizeAndParams.y);
    float sizeFrac = clamp(minDimDp / 200.0, 0.14, 1.0);
    float strength = clamp(optical.x, 0.0, 1.0);

    GlassOpticalParams p = glassResolveParams(neighborMeta.w, minDimDp, strength);

    float sd;
    vec2  gRaw, g;
    liquidShapeSdf(ext, rPx, pos, tintParams.w, p.ovalization, sd, gRaw, g);

    float aa        = max(max(fwidth(sd) * 0.75, (abs(gRaw.x) + abs(gRaw.y)) * 0.72), 0.80);
    float edgeAlpha = 1.0 - smoothstep(-aa, aa, sd);
    if (edgeAlpha <= 1e-4) {
        discard;
    }

    float depthDp = max(-sd, 0.0) / pxScale;
    float dSigned = -depthDp;
    vec2  light   = dot(lightAndPointer.xy, lightAndPointer.xy) > 1e-4 ? lightAndPointer.xy : kDefaultLight;

    vec3  col;
    float luma;
    float bodyAlpha = tintColor.a;
    float rimAmt    = 0.0;

    if (hasBackdrop > 0.5) {
        vec2 uvSample = pointerAndState.w > 0.5 ? vec2(v_uv.x, 1.0 - v_uv.y) : v_uv;
        vec2 baseUV   = backdropRect.xy + uvSample * backdropRect.zw;
        // Align screen-space UV derivatives to v_localDp axes (+x right, +y down) across OpenGL & Vulkan.
        vec2 dx    = dFdx(baseUV) * (dFdx(v_localDp.x) < 0.0 ? -1.0 : 1.0);
        vec2 dy    = dFdy(baseUV) * (dFdy(v_localDp.y) < 0.0 ? -1.0 : 1.0);
        vec2 uvPad = max(1.5 * (abs(dx) + abs(dy)), vec2(0.001));
        vec2 uvMin = uvPad;
        vec2 uvMax = vec2(1.0) - uvPad;

        float baseBlurPx = max(neighborMeta.z, 0.0) * pxScale;
        float earlyDp    = p.isRegular ? max(55.0 * sizeFrac + 1.0, 21.5)
                                       : max(max(p.innerHeightDp, p.outerHeightDp + 2.5), 21.5);

        if (strength <= 1e-4 || depthDp > earlyDp) {
            // Flat interior fast path: single 5-tap mip blur, skip refraction/reflection/ring/rim.
            vec4 c = sampleBackdropBase(baseUV, dx, dy, uvMin, uvMax, baseBlurPx);
            col    = liquidApplyFaceMatrix(liquidUnpremul(c), tintParams.x, tintParams.y, p, luma);
            bodyAlpha = max(c.a, tintColor.a);
            float stateLift = pointerAndState.y * mix(0.03, 0.06, dark) + pointerAndState.z * mix(0.05, 0.09, dark);
            col = clamp(col + vec3(stateLift), 0.0, 1.2);
            col = liquidApplyGrain(col, tintParams.z);
            float finalAlpha = clamp(bodyAlpha, 0.0, 1.0) * edgeAlpha * qt_Opacity;
            fragColor = vec4(max(col, vec3(0.0)) * finalAlpha, finalAlpha);
            return;
        }

        float sInDp       = liquidQc(depthDp, p.innerAmtDp, p.innerHeightDp);
        float sOutDp      = liquidQc(depthDp, p.outerAmtDp, p.outerHeightDp);
        vec4  blurDists   = vec4(p.innerAmtDp * 0.85, -p.innerHeightDp * 0.90, 0.0, 0.0);
        vec4  blurAlphas  = vec4(p.wallMinBlur, -(1.0 - p.wallMinBlur), 0.0, 0.0);
        float innerBlurPx = liquidBlurRadius4Stop(sInDp + dSigned, baseBlurPx, blurDists, blurAlphas);

        vec2  dispInPx = g * (sInDp * pxScale);
        float lensWall = clamp(1.0 - depthDp / max(p.innerHeightDp, 1.0), 0.0, 1.0);
        float effDisp  = p.isControl ? 0.0 : clamp(optical.w, 0.0, 0.5);
        float disperse = (effDisp > 1e-4 && lensWall > 1e-4) ? (effDisp * strength * pow(lensWall, 1.6)) : 0.0;
        vec3  innerRgb;
        float bgAlpha;
        bool  sampledBaseUV = false;

        if (abs(sInDp) < 0.05) {
            vec4 c        = sampleBackdropBase(baseUV, dx, dy, uvMin, uvMax, baseBlurPx);
            innerRgb      = liquidUnpremul(c);
            bgAlpha       = c.a;
            sampledBaseUV = true;
        } else if (disperse <= 1e-3 || dot(dispInPx, dispInPx) < 0.25) {
            vec2 uv  = baseUV + dispInPx.x * dx + dispInPx.y * dy;
            vec4 c   = sampleBackdropBase(uv, dx, dy, uvMin, uvMax, innerBlurPx);
            innerRgb = liquidUnpremul(c);
            bgAlpha  = c.a;
        } else {
            vec2  uvG    = baseUV + dispInPx.x * dx + dispInPx.y * dy;
            vec2  uvR    = baseUV + dispInPx.x * (1.0 - disperse) * dx + dispInPx.y * (1.0 - disperse) * dy;
            vec2  uvB    = baseUV + dispInPx.x * (1.0 + disperse) * dx + dispInPx.y * (1.0 + disperse) * dy;
            float chBlur = innerBlurPx * 0.78;
            vec4  s2     = sampleBackdropBase(uvG, dx, dy, uvMin, uvMax, innerBlurPx);
            vec4  s0     = sampleBackdropTap(uvR, uvMin, uvMax, chBlur);
            vec4  s4     = sampleBackdropTap(uvB, uvMin, uvMax, chBlur);
            innerRgb     = vec3(liquidUnpremul(s0).r, liquidUnpremul(s2).g, liquidUnpremul(s4).b);
            bgAlpha      = s2.a;
        }

        if (p.blurFillDarken > 1e-4 && !sampledBaseUV) {
            vec3 bfRgb = liquidUnpremul(sampleBackdropTap(baseUV, uvMin, uvMax, p.blurFillRadiusDp * pxScale));
            innerRgb   = mix(innerRgb, min(innerRgb, bfRgb), p.blurFillDarken * strength);
        }

        vec3 refracted = innerRgb;
        if (p.refOpacity > 1e-4 && depthDp < p.outerHeightDp + 2.5) {
            float refMix = clamp((dSigned - p.refDist0) / max(p.refDist1 - p.refDist0, 1e-4), 0.0, 1.0) * p.refOpacity * strength;
            if (refMix > 1e-3) {
                vec2  dispOutPx   = g * (sOutDp * pxScale);
                vec2  uvOut       = baseUV + dispOutPx.x * dx + dispOutPx.y * dy;
                float outerBlurPx = liquidBlurRadius4Stop(sOutDp + dSigned, baseBlurPx, blurDists, blurAlphas);
                vec4  cOut        = sampleBackdropTap(uvOut, uvMin, uvMax, outerBlurPx);
                refracted         = mix(innerRgb, liquidUnpremul(cOut), refMix);
            }
        }

        col = liquidApplyFaceMatrix(refracted, tintParams.x, tintParams.y, p, luma);

        if (p.isRegular) {
            float bleedH   = 55.0 * sizeFrac;
            float bleedAmt = liquidQc(depthDp, bleedH, bleedH);
            if (bleedAmt > 1e-3) {
                float bleedEnv  = bleedAmt / max(bleedH, 1.0);
                vec2  bleedPx   = g * (bleedAmt * pxScale);
                vec2  uvBleed   = baseUV + bleedPx.x * dx + bleedPx.y * dy;
                vec4  cBleed    = sampleBackdropTap(uvBleed, uvMin, uvMax, max(baseBlurPx * 1.8, 20.0 * pxScale));
                vec3  bleedRgb  = liquidYccComposite(liquidUnpremul(cBleed), 0.75, 0.125, 1.10, vec4(0.0));
                float faceLuma  = clamp(dot(col, vec3(0.2125, 0.7154, 0.0721)), 0.0, 1.0);
                float bleedTerm = dark > 0.5 ? (1.0 - faceLuma) : faceLuma;
                float bt2       = bleedTerm * bleedTerm;
                float bleedW    = (bt2 * bt2) * 0.24 * bleedEnv * strength;
                col             = mix(col, bleedRgb, clamp(bleedW, 0.0, 0.45));
            }
        }

        bodyAlpha = max(bgAlpha, tintColor.a);
        float stateLift = pointerAndState.y * mix(0.03, 0.06, dark) + pointerAndState.z * mix(0.05, 0.09, dark);
        col = clamp(col + vec3(stateLift), 0.0, 1.2);

        vec3  neighborBleedRgb;
        float neighborBleedW;
        glassCollectNeighborBleed(gRaw, depthDp, luma, strength, neighborBleedRgb, neighborBleedW);

        col = glassApplyRingShadow(col, gRaw, depthDp, strength, p);
        col = glassApplyKeyFillRim(col, gRaw, light, depthDp, aa / pxScale, minDimDp, luma, strength, p,
                                   neighborBleedRgb, neighborBleedW, rimAmt);
    } else {
        col  = tintColor.rgb;
        luma = dot(col, vec3(0.2126, 0.7152, 0.0722));
        float stateLift = pointerAndState.y * mix(0.04, 0.07, dark) + pointerAndState.z * mix(0.06, 0.11, dark);
        float ptrGlow   = 0.0;
        if (pointerAndState.x > 0.5 && pointerAndState.y > 1e-4) {
            vec2  pdDp = v_localDp - lightAndPointer.zw;
            float prDp = max(minDimDp * 0.72, 28.0);
            ptrGlow    = exp(-dot(pdDp, pdDp) / (prDp * prDp)) * pointerAndState.y * mix(0.04, 0.065, dark);
        }
        col = clamp(col + vec3(stateLift + ptrGlow), 0.0, 1.0);

        if (strength > 1e-4 && depthDp <= 14.0) {
            vec3  neighborBleedRgb;
            float neighborBleedW;
            glassCollectNeighborBleed(gRaw, depthDp, luma, strength, neighborBleedRgb, neighborBleedW);
            col = glassApplySelfLitMeniscus(col, gRaw, light, depthDp, minDimDp, luma, strength,
                                            neighborBleedRgb, neighborBleedW, rimAmt);
        }
    }

    col = liquidApplyGrain(col, tintParams.z);

    float finalAlpha = clamp(max(bodyAlpha, rimAmt * 0.88), 0.0, 1.0) * edgeAlpha * qt_Opacity;
    fragColor = vec4(max(col, vec3(0.0)) * finalAlpha, finalAlpha);
}
