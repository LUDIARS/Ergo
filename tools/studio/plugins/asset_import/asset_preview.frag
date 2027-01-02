#version 450
// Cel shading mirroring the reference viewer (banko.js FS), the procedural
// SDF face features (face_feature.h: painted eyes/nose/mouth masked to skin
// and redrawn from SDF layers, corrected by the yaw sector table whose
// interpolated values arrive in frame.face*), plus the
// barycentric wireframe display modes (frame.pose2.z: 0 cel, 1 wireframe,
// 2 cel+wireframe; 3 formula wireframe draws no mesh, see
// asset_preview_line.frag; frame.pose2.w: line width in px). Colours are linear throughout; the
// swapchain is expected to be sRGB (hardware encode) and frame.misc.w
// requests a manual encode when it is not. No tone mapping. The wireframe
// math mirrors composite_preview_wireframe() in preview_shading.h; keep
// the constants in sync.
layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vViewDir;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUv;
layout(location = 4) in vec3 vBary;
layout(location = 5) in float vFaceFront; // 1 on face front, 0 back/ears
layout(location = 6) in vec3 vModelPos; // normalized model space (skin SSS/procedural)
layout(location = 0) out vec4 pixel;

layout(set = 0, binding = 0) uniform Frame {
    mat4 mvp;
    vec4 pose0;
    vec4 pose1;
    vec4 pose2;
    vec4 light;
    vec4 camera;
    vec4 misc; // viewport height px, proj[1][1], model height m, sRGB flag
    vec4 face0;     // mode (0 off, 1 fragment, 2 tessellated), yaw deg, fade, iris parallax
    vec4 face1;     // eye width [u<.5, u>.5], eye centre shift [u<.5, u>.5]
    vec4 face2;     // eye alpha [u<.5, u>.5], nose alpha, nose shift
    vec4 face3;     // nose length, mouth width, mouth shift, mouth alpha
    vec4 face_uv0;  // eye offset u, eye centre v, eye half w, eye half h
    vec4 face_uv1;  // iris radius u, nose v, mouth centre v, mouth half w
    vec4 face_uv2;  // mouth depth, displacement scale, 0, 0
    vec4 face_col0; // iris top rgb (linear)
    vec4 face_col1; // iris bottom rgb
    vec4 face_col2; // lash rgb
    vec4 face_col3; // mouth rgb
    vec4 face_col4; // nose rgb
    vec4 glasses0; // rot deg, scale x, shift x, push z (face_feature.h)
    vec4 glasses1; // pivot xyz, enabled flag
    vec4 face_eye; // eye top power, lash scale, lash root alpha, tip drop
    vec4 face_eye2; // eye tilt, wing reach, wing lift, chin sharp
    vec4 face_eye3; // iris glow, pupil scale, highlight side, lower lash
    vec4 mj0; // Mj lighting mode, time s, light mask, -
    vec4 mj1; // key dir xyz, key intensity
    vec4 mj2; // key colour rgb, window intensity
    vec4 mj3; // window dir xyz, brooch intensity
    vec4 mj4; // brooch pos xyz, brooch radius
    vec4 mj5; // brooch colour rgb, flicker amount
    vec4 mj6; // sky colour rgb, ambient intensity
    vec4 mj7; // window colour rgb, frame shadow amount
} frame;
layout(set = 0, binding = 1) uniform sampler2D uMap;

layout(push_constant) uniform Material {
    vec4 base;   // rgb linear, a: alpha
    vec4 shade;  // rgb linear
    vec4 line;   // rgb linear, a: line width scale (lw)
    vec4 params; // bias, rim, outline pass flag, has texture flag
    vec4 flags;  // flat, crystal, skin, transparent
    vec4 face_flags; // x: face, y: glasses, z: hair, w: has line colour
} material;

vec3 encode(vec3 c) {
    if (frame.misc.w < 0.5) return c;
    return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055,
               step(vec3(0.0031308), c));
}

// Line coverage in [0, 1]: distance to the nearest edge in pixels is
// min(bary / fwidth(bary)); full coverage within width/2 - 0.5px of the
// edge, fading over a 1px antialiasing band. Constant px width at any
// zoom or triangle size.
float wire_line_factor(float width_px) {
    vec3 dist_px = max(vBary, vec3(0.0)) / max(fwidth(vBary), vec3(1e-6));
    float nearest = min(dist_px.x, min(dist_px.y, dist_px.z));
    float half_width = max(width_px, 0.0) * 0.5;
    return 1.0 - smoothstep(half_width - 0.5, half_width + 0.5, nearest);
}


// --- Procedural face features (face_feature.cpp is the CPU mirror; keep
// the formulas identical). Method references are in face_feature.h:
// reiware camera-relative correction, vidar.games anime-eye parallax /
// SDF face shading, StarRailNPRShader Face Shader nose/mouth handling,
// andrewtdiz/anime-pilot SDF eye layers, Live2D-style angle keys (the
// 9-key half table mirrored to 18 front sectors, interpolated on CPU).
float sd_ellipse(vec2 p, vec2 r) {
    vec2 a = abs(p);
    float k1 = length(a / r);
    float k2 = length(a / (r * r));
    if (k2 <= 1e-9) return -min(r.x, r.y);
    return k1 * (k1 - 1.0) / k2;
}

// Upturned (tsurime) eye opening: centre line shears up toward the
// outer corner by face_eye2.x v per half width (default 0.013, outer
// corner 0.026 v above the inner, ~10 degrees in UV, as the Mj
// distributed Banko; Banko preset 0.020 for a fox eye), top half
// barely compressed. Eye contents are evaluated in the same
// sheared frame (qy_w below) so they follow the tilt.
// side: -1 = u<0.5 eye, +1 = u>0.5 eye. Mirrors face_feature.cpp.
float eye_tilt_offset(float qx, float rx, float side) {
    return frame.face_eye2.x * clamp(side * qx / rx, -1.3, 1.3);
}
float sd_eye_opening(vec2 q, vec2 r, float side) {
    float y = q.y + eye_tilt_offset(q.x, r.x, side);
    y *= y < 0.0 ? 1.05 : 0.98;
    float p = frame.face_eye.x;
    if (y >= 0.0 || p == 2.0) return sd_ellipse(vec2(q.x, y), r);
    // Superellipse top half (Banko preset p=3.6): flatter, straighter
    // eyeliner top edge. Distance f / |grad f|, exact on the boundary.
    float a = abs(q.x) / r.x, b = abs(y) / r.y;
    float f = pow(a, p) + pow(b, p) - 1.0;
    float grad = length(vec2(p * pow(a, p - 1.0) / r.x,
                             p * pow(b, p - 1.0) / r.y));
    if (grad <= 1e-9) return -r.y;
    return f / grad;
}
float eye_top_edge(float t) {
    float p = frame.face_eye.x;
    return pow(max(1.0 - pow(t, p), 0.0), 1.0 / p);
}

// t_out receives the position along the segment so the lash wing
// alpha can fade toward the tip.
float sd_tapered_segment(vec2 p, vec2 a, vec2 b, float r0, float r1,
                         out float t_out) {
    vec2 v = b - a;
    float t = clamp(dot(p - a, v) / max(dot(v, v), 1e-12), 0.0, 1.0);
    t_out = t;
    return length(p - (a + v * t)) - mix(r0, r1, t);
}

float sd_segment(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-12), 0.0, 1.0);
    return length(pa - ba * h);
}

float sd_mouth_arc(vec2 p, float half_w, float depth) {
    float x = clamp(p.x, -half_w, half_w);
    float curve_y = depth * (1.0 - (x / half_w) * (x / half_w));
    float slope = -2.0 * depth * x / (half_w * half_w);
    if (abs(p.x) <= half_w)
        return abs(p.y - curve_y) / sqrt(1.0 + slope * slope);
    return length(p - vec2(x, 0.0));
}

// Eye centre/radii for eye i (0 = u<0.5, 1 = u>0.5). Width scales about
// the shifted centre, matching the measured calibration prototype.
vec4 eye_geom(int i) {
    float side = i == 0 ? -1.0 : 1.0;
    float width = i == 0 ? frame.face1.x : frame.face1.y;
    float shift = i == 0 ? frame.face1.z : frame.face1.w;
    float rx = frame.face_uv0.z * width;
    float cx = 0.5 + side * frame.face_uv0.x + shift;
    return vec4(cx, frame.face_uv0.y, rx, frame.face_uv0.w);
}

vec3 face_feature_shade(vec2 uv, vec3 texel, vec3 skin) {
    // Front-surface factor: face UVs are shared with the back of the head
    // and ears, which must not grow SDF eyes.
    float fade = frame.face0.z * clamp(vFaceFront, 0.0, 1.0);
    if (fade <= 0.0) return texel;
    // Screen-space AA band (Elegantia G34): the SDF edge width tracks
    // how much UV one pixel covers, so feature edges stay one pixel
    // soft at any zoom instead of aliasing when close / blurring when
    // far. Clamped around the old fixed 0.0015 UV band.
    float AA = clamp(length(fwidth(uv)) * 0.75, 0.0006, 0.0030);
    // Mask painted features back to skin.
    float mask = 0.0;
    for (int i = 0; i < 2; i++) {
        vec4 e = eye_geom(i);
        float d = sd_ellipse(uv - vec2(e.x, e.y - 0.004),
                             vec2(e.z * 1.18 + 0.004, e.w * 1.30 + 0.004));
        mask = max(mask, 1.0 - smoothstep(-0.004, 0.004, d));
    }
    {
        float d = sd_ellipse(uv - vec2(0.5 + frame.face2.w * 0.6,
                                       frame.face_uv1.y),
                             vec2(0.017, 0.030));
        mask = max(mask, 1.0 - smoothstep(-0.004, 0.004, d));
        float dm = sd_ellipse(uv - vec2(0.5 + frame.face3.z,
                                        frame.face_uv1.z + frame.face_uv2.x * 0.5),
                              vec2(frame.face_uv1.w * frame.face3.y + 0.012, 0.026));
        mask = max(mask, 1.0 - smoothstep(-0.004, 0.004, dm));
    }
    vec3 col = mix(texel, skin, mask * fade);

    // Eyes: almond opening with sharp upturned outer corner, thick
    // dark upper lash with a tapered wing flick, large iris clipped by
    // the upper lid (deep dark top, saturated mid, bright glowing
    // lower band, dark limbal rim), small dark pupil, strong inner
    // mid-height highlight plus a small lower one, eyelid shadow over
    // sclera and iris tops, thin faint lower lid, faint crease
    // (reference eye shape and touch; hue stays the model's). Wet look
    // and lash translucency follow the painted texture eye
    // (model/tex.html eye()/eyeHi()): sclera gradient #FFF9F6 ->
    // #F6E0D8, translucent eyelid shadow rgba(80,40,70,.34), soft
    // radial glow rgba(255,214,205,.38) low in the eye, tear line
    // along the lower lid, highlights alpha .95/.8 with soft halos,
    // lash alpha graded root -> tip and along the wing, lower lid
    // alpha .55, crease .32. Mirrors face_feature.cpp.
    vec3 sclera_top = vec3(1.000, 0.949, 0.922);
    vec3 sclera_bottom = vec3(0.900, 0.800, 0.770);
    vec3 lid_shadow = vec3(0.080, 0.021, 0.061);
    vec3 wet_glow = vec3(1.000, 0.673, 0.616);
    vec3 tear_line = vec3(1.000, 0.871, 0.791);
    for (int i = 0; i < 2; i++) {
        vec4 e = eye_geom(i);
        float alpha = fade * (i == 0 ? frame.face2.x : frame.face2.y);
        if (alpha <= 0.0) continue;
        float side = i == 0 ? -1.0 : 1.0;
        vec2 q = uv - e.xy;
        float tilt = eye_tilt_offset(q.x, e.z, side);
        float qy_w = q.y + tilt;  // height above the tilted centre line
        float d_open = sd_eye_opening(q, e.zw, side);
        float inside = 1.0 - smoothstep(-AA, AA, d_open);
        float d_crease = abs(sd_eye_opening(q + vec2(0.0, 0.003),
                                            vec2(e.z * 0.90, e.w * 1.20),
                                            side)) - 0.0011;
        float crease = (1.0 - smoothstep(-AA, AA, d_crease))
                     * (1.0 - smoothstep(-0.016, 0.0, qy_w))
                     * (1.0 - smoothstep(0.55, 0.95, abs(q.x) / e.z));
        col = mix(col, mix(frame.face_col2.rgb, skin, 0.55),
                  crease * 0.32 * alpha);
        // Sclera wet vertical gradient; the translucent eyelid shadow
        // goes over sclera and iris together below.
        float sclera_t = clamp(0.5 + qy_w / (2.0 * e.w), 0.0, 1.0);
        col = mix(col, mix(sclera_top, sclera_bottom, sclera_t),
                  inside * alpha);
        float width = i == 0 ? frame.face1.x : frame.face1.y;
        vec2 ic = vec2(e.x + frame.face0.w, e.y + 0.006);
        vec2 ir = vec2(frame.face_uv1.x * sqrt(width), frame.face_uv1.x * 1.19);
        float d_iris = sd_ellipse(vec2(uv.x - ic.x, uv.y + tilt - ic.y), ir);
        float iris_alpha = inside * (1.0 - smoothstep(-AA, AA, d_iris)) * alpha;
        if (iris_alpha > 0.0) {
            // Reference touch: deep dark top under the lid shadow,
            // saturated mid, bright glowing lower band, dark limbal rim.
            float t = clamp((uv.y + tilt - (ic.y - ir.y)) / (2.0 * ir.y), 0.0, 1.0);
            vec3 iris = mix(frame.face_col0.rgb, frame.face_col1.rgb,
                            smoothstep(0.12, 0.72, t));
            float glow = smoothstep(0.58, 0.88, t)
                       * (1.0 - 0.35 * smoothstep(0.92, 1.0, t));
            vec3 glow_col = min(frame.face_col1.rgb * vec3(1.35, 2.2, 1.9)
                                    + vec3(0.28, 0.16, 0.20),
                                vec3(1.0));
            iris = mix(iris, glow_col, glow * frame.face_eye3.x);
            float rim = 0.30 + 0.70 * (1.0 - smoothstep(-0.012, 0.0, d_iris));
            col = mix(col, iris * rim, iris_alpha);
        }
        // Wet glow: soft radial light low in the eye, translucent over
        // iris and sclera.
        {
            float gd = length(vec2(uv.x - ic.x, uv.y + tilt - (ic.y + ir.y * 0.80)))
                     / (ir.y * 0.85);
            float fall = clamp(1.0 - gd, 0.0, 1.0);
            float soft = fall * fall * (3.0 - 2.0 * fall);
            col = mix(col, wet_glow, 0.20 * soft * inside * alpha);
        }
        // Translucent eyelid shadow over sclera and iris tops.
        col = mix(col, lid_shadow,
                  0.18 * (1.0 - smoothstep(-0.030, 0.010, qy_w))
                      * inside * alpha);
        if (iris_alpha > 0.0) {
            float d_pupil = sd_ellipse(vec2(uv.x - ic.x, uv.y + tilt - ic.y),
                                       vec2(ir.x * 0.30, ir.y * 0.40) * frame.face_eye3.y);
            col = mix(col, frame.face_col0.rgb * 0.18,
                      iris_alpha * (1.0 - smoothstep(-AA, AA, d_pupil)));
            // Highlights alpha .95/.8 with soft halos (wet look).
            vec2 h1 = ic + vec2(side * ir.x * frame.face_eye3.z, -0.014);
            float dist1 = length(vec2(uv.x - h1.x, (uv.y + tilt - h1.y) * 0.83));
            float core1 = 1.0 - smoothstep(-AA, AA, dist1 - 0.010);
            float halo1 = exp(-pow(dist1 / 0.016, 2.0));
            col = mix(col, vec3(1.0),
                      iris_alpha * clamp(core1 * 0.95 + halo1 * 0.171, 0.0, 1.0));
            vec2 h2 = ic + vec2(-side * (frame.face_eye3.z >= 0.0 ? 0.012 : -0.012), 0.022);
            float dist2 = length(vec2(uv.x - h2.x, (uv.y + tilt - h2.y) * 0.83));
            float core2 = 1.0 - smoothstep(-AA, AA, dist2 - 0.0035);
            float halo2 = exp(-pow(dist2 / 0.0056, 2.0));
            col = mix(col, vec3(1.0),
                      iris_alpha * clamp(core2 * 0.80 + halo2 * 0.144, 0.0, 1.0));
        }
        // Tear line along the lower lid edge.
        {
            float band = exp(-pow((d_open + 0.0035) / 0.0028, 2.0));
            float tear = band * smoothstep(0.25, 0.65, qy_w / e.w)
                       * (1.0 - smoothstep(0.75, 1.05, abs(q.x) / e.z));
            col = mix(col, tear_line, 0.55 * tear * inside * alpha);
        }
        float lower = (1.0 - smoothstep(-0.0008, 0.0008, d_open))
                    * smoothstep(-0.004, -0.0015, d_open)
                    * smoothstep(e.w * 0.30, e.w * 0.65, qy_w);
        col = mix(col, mix(frame.face_col2.rgb, skin, 0.45), lower * 0.55 * alpha);
        // Sparse short lower-lash strokes (face_eye3.w strength).
        if (frame.face_eye3.w > 0.0) {
            float stripe = smoothstep(0.72, 0.95,
                                      0.5 + 0.5 * sin(q.x * 260.0));
            float strokes = stripe
                * smoothstep(e.w * 0.75, e.w * 0.95, qy_w)
                * (1.0 - smoothstep(e.w * 1.00, e.w * 1.25, qy_w))
                * (1.0 - smoothstep(0.55, 0.85, abs(q.x) / e.z));
            col = mix(col, frame.face_col2.rgb,
                      strokes * 0.35 * frame.face_eye3.w * alpha);
        }
        // Upper lash alpha graded root -> tip and along the wing, so
        // skin/sclera show through the tips (painted translucency).
        float corner_t = clamp(side * q.x / e.z, -1.0, 1.0);
        float lash_t = (0.003 + 0.004 * smoothstep(-0.9, 0.7, corner_t)
                     + 0.003 * clamp(-qy_w / e.w, 0.0, 1.0))
                     * frame.face_eye.y;
        float upper = (1.0 - smoothstep(-0.001, 0.002, d_open))
                    * smoothstep(-lash_t - 0.003, -lash_t + 0.002, d_open)
                    * (1.0 - smoothstep(-0.012, 0.010, qy_w));
        float lash_depth = clamp(-d_open / max(lash_t, 1e-4), 0.0, 1.0);
        float upper_alpha = upper
            * (frame.face_eye.z
               - frame.face_eye.w * smoothstep(0.30, 1.0, lash_depth))
            * (0.78 + 0.22 * smoothstep(-1.0, 0.4, corner_t));
        float wing_t;
        float wing_y0 = eye_top_edge(0.72) / 1.05 + 0.04;
        float d_wing = sd_tapered_segment(
            uv, vec2(e.x + side * e.z * 0.72,
                     e.y - e.w * wing_y0 - frame.face_eye2.x * 0.72),
            vec2(e.x + side * e.z * frame.face_eye2.y,
                 e.y - e.w * (wing_y0 + frame.face_eye2.z)
                     - frame.face_eye2.x * frame.face_eye2.y),
            0.0045 * frame.face_eye.y, 0.0008,
            wing_t);
        float wing_alpha = (1.0 - smoothstep(-AA, AA, d_wing))
            * ((frame.face_eye.z - 0.02)
               - 0.60 * smoothstep(0.25, 1.0, wing_t));
        col = mix(col, frame.face_col2.rgb,
                  max(upper_alpha, wing_alpha) * alpha);
    }

    // Nose: point from the front, line diagonally, absorbed in profile
    // (alpha/length/shift come from the sector table).
    {
        float d = sd_segment(uv,
                             vec2(0.5 + frame.face2.w * 0.35,
                                  frame.face_uv1.y - frame.face3.x),
                             vec2(0.5 + frame.face2.w, frame.face_uv1.y + 0.006));
        col = mix(col, frame.face_col4.rgb,
                  frame.face2.z * fade * (1.0 - smoothstep(0.0008, 0.0035, d)));
    }

    // Mouth: thin-pink smile arc (flattening to a closed single line
    // in profile), width-compensated and shifted toward the camera.
    {
        float mx = uv.x - (0.5 + frame.face3.z);
        float hw = frame.face_uv1.w * frame.face3.y;
        float d = sd_mouth_arc(vec2(mx, uv.y - frame.face_uv1.z), hw,
                               frame.face_uv2.x);
        float taper = 1.0 - 0.5 * smoothstep(0.80, 1.0, abs(mx) / hw);
        col = mix(col, frame.face_col3.rgb,
                  frame.face3.w * fade * taper
                      * (1.0 - smoothstep(0.0012, 0.0032, d)));
    }
    return col;
}

// Hair strand grooves (face_feature.h hair_strand mirror): hair UV is
// cylindrical (u = angle / 2pi, v down the hair), so lock partings are
// periodic in u with a slow v drift following the flow; 36 strands
// around the circle, per-strand brightness hash, groove alpha toward
// the line colour, strength growing toward the tips.
vec2 hair_strand(vec2 uv) {
    float drift = 0.35 * sin(6.2831853 * 3.0 * uv.x + uv.y * 6.0)
                + 0.18 * sin(6.2831853 * 7.0 * uv.x - uv.y * 11.0);
    float phase = uv.x * 36.0 + drift;
    float sid = floor(phase);
    float p = phase - sid;
    float h = fract(sid * 0.7548776662 + 0.318309886);
    float groove_d = min(p, 1.0 - p);
    float groove = exp(-pow(groove_d / 0.075, 2.0));
    float centre = exp(-pow((p - 0.5) / 0.20, 2.0));
    float strength = 0.55 + 0.45 * smoothstep(0.05, 0.35, uv.y);
    float brightness = 1.0 + ((h - 0.5) * 0.07 + centre * 0.05) * strength;
    return vec2(brightness, groove * 0.27 * strength);
}

// --- Skin SSS + procedural skin texture (preview_shading.h mirror;
// keep formulas/constants in sync). Quality pass only (SDF face on).
// Procedural texture: 3D value-noise fbm in normalized model space
// (the plain skin material has no UVs), blood blotching + mottle +
// fine grain bump + sparse pores, fine octaves faded by the pixel
// footprint, plus dullness patches (くすみ: lightness/saturation
// drop toward yellow-grey) and a face-only sebum oil zone map
// (forehead / nose / high cheek / chin, patchy) that lowers
// roughness and sharpens the specular (テカリ). SSS: warm
// terminator band at the cel shadow edge + Barré-Brisebois-style
// transmission through thin parts (thickness proxy: grazing +
// downward-facing) + oil-aware skin specular, composited over
// the cel colour.
float skin_hash(ivec3 c) {
    uint h = uint(c.x) * 0x8da6b343u ^ uint(c.y) * 0xd8163841u
           ^ uint(c.z) * 0xcb1ab31fu;
    h ^= h >> 13;
    h *= 0x165667b1u;
    h ^= h >> 16;
    return float(h) * (1.0 / 4294967296.0);
}
float skin_noise(vec3 p) {
    ivec3 i = ivec3(floor(p));
    vec3 f = p - vec3(i);
    vec3 u = f * f * (3.0 - 2.0 * f);
    float c000 = skin_hash(i);
    float c100 = skin_hash(i + ivec3(1, 0, 0));
    float c010 = skin_hash(i + ivec3(0, 1, 0));
    float c110 = skin_hash(i + ivec3(1, 1, 0));
    float c001 = skin_hash(i + ivec3(0, 0, 1));
    float c101 = skin_hash(i + ivec3(1, 0, 1));
    float c011 = skin_hash(i + ivec3(0, 1, 1));
    float c111 = skin_hash(i + ivec3(1, 1, 1));
    return mix(mix(mix(c000, c100, u.x), mix(c010, c110, u.x), u.y),
               mix(mix(c001, c101, u.x), mix(c011, c111, u.x), u.y), u.z);
}
float skin_fbm(vec3 p) {
    float sum = 0.5 * skin_noise(p);
    sum += 0.25 * skin_noise(p * 2.03 + vec3(5.2, 1.3, 2.8));
    sum += 0.125 * skin_noise(p * 4.11 + vec3(9.1, 3.7, 6.4));
    return sum / 0.875;
}
float skin_fade(float scale, float footprint) {
    return clamp(0.35 / max(scale * footprint, 1e-6), 0.0, 1.0);
}
float skin_height(vec3 p, float fade_grain, float fade_pore) {
    float grain = skin_fbm(p * 520.0 + vec3(27.3, 8.9, 15.1));
    float pore_n = skin_noise(p * 950.0 + vec3(41.1, 23.7, 31.9));
    float pore = smoothstep(0.80, 0.95, pore_n);
    return (grain - 0.5) * fade_grain - pore * 0.35 * fade_pore;
}
float skin_oil(vec3 pos, float face) {
    if (face <= 0.0) return 0.0;
    float ax = abs(pos.x);
    float y = pos.y;
    float front = smoothstep(0.015, 0.040, pos.z);
    float forehead = smoothstep(0.900, 0.918, y)
                   * (1.0 - smoothstep(0.940, 0.955, y))
                   * (1.0 - smoothstep(0.030, 0.045, ax));
    float nose = (1.0 - smoothstep(0.008, 0.016, ax))
               * smoothstep(0.848, 0.862, y)
               * (1.0 - smoothstep(0.900, 0.915, y))
               * smoothstep(0.048, 0.062, pos.z);
    float cheek = smoothstep(0.016, 0.026, ax)
                * (1.0 - smoothstep(0.038, 0.050, ax))
                * smoothstep(0.858, 0.872, y)
                * (1.0 - smoothstep(0.890, 0.902, y));
    float chin = (1.0 - smoothstep(0.014, 0.026, ax))
               * smoothstep(0.828, 0.840, y)
               * (1.0 - smoothstep(0.852, 0.864, y)) * 0.55;
    float zone = max(max(forehead, nose), max(cheek * 0.85, chin));
    float skin_patch = 0.55 + 0.65 * skin_fbm(pos * 90.0
                                          + vec3(7.9, 17.3, 3.7));
    return clamp(face * zone * front * skin_patch, 0.0, 1.0);
}
// Returns albedo multiplier; bump_grad / roughness / oil via
// out params. face is 1 for the face material (sebum zones).
vec3 skin_procedural(vec3 pos, float footprint, float face,
                     out vec3 bump_grad, out float roughness,
                     out float oil) {
    float blood = skin_fbm(pos * 48.0 + vec3(3.1, 7.7, 1.9));
    float mottle = skin_fbm(pos * 150.0 + vec3(13.7, 4.3, 9.8));
    float fade_grain = skin_fade(520.0, footprint);
    float fade_pore = skin_fade(950.0, footprint);
    float grain = skin_fbm(pos * 520.0 + vec3(27.3, 8.9, 15.1));
    float pore_n = skin_noise(pos * 950.0 + vec3(41.1, 23.7, 31.9));
    float pore = smoothstep(0.80, 0.95, pore_n) * fade_pore;
    float dull_low = skin_fbm(pos * 36.0 + vec3(19.7, 2.9, 11.3));
    float dull_mid = skin_fbm(pos * 110.0 + vec3(5.3, 23.1, 8.7));
    float dullness = clamp(
        0.80 * smoothstep(0.50, 0.78, dull_low)
        + 0.50 * smoothstep(0.55, 0.82, dull_mid), 0.0, 1.0);
    oil = skin_oil(pos, face);
    float b = blood - 0.5;
    float m = mottle - 0.5;
    float g = (grain - 0.5) * fade_grain;
    vec3 albedo = vec3(1.0) + b * vec3(0.080, 0.026, 0.032)
                + m * vec3(0.040, 0.030, 0.027)
                + g * vec3(0.028) - pore * vec3(0.040, 0.028, 0.024)
                - dullness * vec3(0.046, 0.062, 0.095);
    roughness = max(0.07,
                    clamp(0.35 + 0.65 * mottle - oil * 0.48, 0.0, 1.0));
    float eps = 1.0 / 520.0;
    bump_grad = vec3(
        skin_height(pos + vec3(eps, 0.0, 0.0), fade_grain, fade_pore)
            - skin_height(pos - vec3(eps, 0.0, 0.0), fade_grain, fade_pore),
        skin_height(pos + vec3(0.0, eps, 0.0), fade_grain, fade_pore)
            - skin_height(pos - vec3(0.0, eps, 0.0), fade_grain, fade_pore),
        skin_height(pos + vec3(0.0, 0.0, eps), fade_grain, fade_pore)
            - skin_height(pos - vec3(0.0, 0.0, eps), fade_grain, fade_pore))
        / (2.0 * eps);
    return albedo;
}
vec3 skin_sss_term(vec3 base, vec3 N, vec3 V, vec3 L, float roughness,
                   float oil) {
    float ndl = dot(N, L);
    float ndv = max(dot(N, V), 0.0);
    vec3 scatter = vec3(0.55, 0.16, 0.12)
                 * (0.35 + 0.65 * clamp(base, 0.0, 1.0));
    float band_x = (ndl + 0.02) / 0.34;
    float band = exp(-band_x * band_x);
    vec3 lt = normalize(L + N * 0.4);
    float trans_dot = clamp(-dot(V, lt), 0.0, 1.0);
    float thickness = min(0.30 + 0.70 * pow(1.0 - ndv, 2.0)
                          + 0.25 * smoothstep(0.05, 0.55, -N.y), 1.15);
    float trans = pow(trans_dot, 3.0) * thickness;
    vec3 H = normalize(L + V);
    float ndh = max(dot(N, H), 0.0);
    float gate = smoothstep(-0.05, 0.25, ndl);
    // Sebum oil sharpens/strengthens the specular, adds a broad
    // oily-film sheen, and lifts it at grazing angles (テカリ).
    float spec = pow(ndh, 42.0 + 48.0 * oil) * (0.06 + 0.16 * oil)
               * (1.15 - 0.75 * roughness)
               * (1.0 + 0.55 * oil * pow(1.0 - ndv, 2.0)) * gate;
    float film = pow(ndh, 9.0) * 0.055 * oil * gate;
    // Soft-cap the specular peak (preview_shading.h mirror): head-on
    // / side light otherwise blows the oily zones to white.
    float spec_total = 0.18 * tanh((spec + film) / 0.18);
    return scatter * (band * 0.16 + trans * 0.38)
         + vec3(1.0, 0.92, 0.88) * spec_total;
}

// --- Mj four-point lighting (preview_shading.h mj_lighting_factor
// mirror; keep formulas/constants in sync). Indoor premise: a window
// in front of the character lets in daylight, so the front fill and
// the ambient are both window light. Key directional from above with
// the cel split, broad wrap-diffuse window fill with soft frame-bar
// shadows, hemisphere ambient weighted from above, and a warm
// flickering flame-brooch point light at the bow-tie centre. Summed factor is
// soft-capped per channel. Mask bits: 1 key, 2 brooch, 4 window,
// 8 ambient. brooch_out receives the brooch scalar for the SSS extra.
float mj_flame_flicker(float time_seconds, float amount) {
    float t = time_seconds;
    float wave = 0.10 * sin(t * 11.0) + 0.06 * sin(t * 23.0 + 1.7)
               + 0.05 * sin(t * 5.3 + 0.6) + 0.03 * sin(t * 37.0);
    return clamp(1.0 + amount * wave, 0.70, 1.30);
}
vec3 mj_lighting_factor(vec3 N, vec3 pos, float bias, float vertex_alpha,
                        out float brooch_out) {
    int mask = int(frame.mj0.z + 0.5);
    float time_seconds = frame.mj0.y;
    vec3 factor = vec3(0.0);
    brooch_out = 0.0;
    if ((mask & 8) != 0) {
        float hemi = pow(0.5 + 0.5 * N.y, 1.5);
        vec3 ground = frame.mj6.rgb * vec3(0.45, 0.38, 0.34);
        factor += mix(ground, frame.mj6.rgb, hemi) * frame.mj6.w;
    }
    if ((mask & 1) != 0) {
        vec3 key = normalize(frame.mj1.xyz);
        float d = dot(N, key) * 0.5 + 0.5;
        float s = smoothstep(0.49, 0.51,
                             d + bias * 0.5 - (1.0 - vertex_alpha) * 0.9
                                 + 0.09);
        factor += frame.mj2.rgb * frame.mj1.w * (0.30 + 0.70 * s);
    }
    if ((mask & 4) != 0) {
        vec3 win = normalize(frame.mj3.xyz);
        float wrap = pow(clamp((dot(N, win) + 0.65) / 1.65, 0.0, 1.0), 1.6);
        float q = pos.x + 0.35 * (pos.y - 0.75);
        float bars = exp(-pow((q + 0.085) / 0.016, 2.0))
                   + exp(-pow((q - 0.085) / 0.016, 2.0))
                   + 0.7 * exp(-pow(q / 0.016, 2.0));
        float frame_shadow = 1.0 - frame.mj7.w * min(bars, 1.0);
        factor += frame.mj7.rgb * frame.mj2.w * wrap * frame_shadow;
    }
    if ((mask & 2) != 0) {
        float flicker = mj_flame_flicker(time_seconds, frame.mj5.w);
        vec3 bp = frame.mj4.xyz
                + frame.mj5.w * vec3(0.004 * sin(time_seconds * 13.0 + 1.0),
                                     0.006 * sin(time_seconds * 17.0), 0.0);
        vec3 to_light = bp - pos;
        float dist = length(to_light);
        vec3 dir = dist > 1e-6 ? to_light / dist : vec3(0.0, 0.0, 1.0);
        float r = max(frame.mj4.w, 1e-4);
        float atten = 1.0 / (1.0 + (dist / r) * (dist / r));
        float wrap = clamp((dot(N, dir) + 0.55) / 1.55, 0.0, 1.0);
        brooch_out = frame.mj3.w * atten * wrap * flicker;
        factor += frame.mj5.rgb * brooch_out;
    }
    return 1.30 * tanh(factor / 1.30);
}

// Quality pass shared by the cel and Mj-lighting paths.
void quality_pass(inout vec3 col, vec3 base, vec3 N, vec3 V, vec3 L,
                  bool skin_quality, float skin_roughness,
                  float skin_oil_amount, float mj_brooch) {
    // Quality pass, only with the SDF face on so the default
    // painted rendering is unchanged. Reference: Elegantia
    // quality catalog (LUDIARS/Elegantia quality/items/
    // G-グラフィックス): G13 skin (thin parts transmit warm
    // light), G16 hair (directional sheen along the locks),
    // G26 contact shadow (short-range occlusion where surfaces
    // meet -- here under the jaw/chin, which also separates the
    // sharpened chin from the neck).
    if (frame.face0.x > 0.5) {
        if (material.face_flags.x > 0.5) {
            // G26: contact shadow on downward-facing skin
            // (under jaw/chin), warm-tinted, not grey.
            float contact = smoothstep(0.05, 0.55, -N.y);
            col *= mix(vec3(1.0), vec3(0.80, 0.70, 0.72),
                       contact * 0.55);
            // G13: warm translucency at grazing angles (ears /
            // jaw edge), stronger when the light is behind.
            float fres = pow(1.0 - max(dot(N, V), 0.0), 3.0);
            float back = smoothstep(-0.2, 0.7, dot(-L, V));
            col += vec3(0.45, 0.12, 0.10) * fres
                 * (0.05 + 0.13 * back);
        }
        if (skin_quality) {
            // SSS terminator band + transmission + skin specular
            // over the cel colour (skin_sss_term above). Applies
            // to face and plain skin materials alike.
            // Skin-colour mask: SDF eyes/lips in the base must
            // not scatter (preview_shading.h mirror).
            float skin_mask = 1.0 - smoothstep(
                0.08, 0.30, length(base - material.base.rgb));
            col += skin_sss_term(base, N, V, L, skin_roughness,
                                 skin_oil_amount) * skin_mask;
            // Flame brooch SSS extra (preview_shading.h mirror).
            col += vec3(1.0, 0.40, 0.11) * mj_brooch * 0.10 * skin_mask;
        }
        if (material.face_flags.z > 0.5) {
            // G16: anisotropic-ish sheen -- specular stretched
            // along the (vertical) lock direction plus a soft
            // fresnel sheen, tinted toward the hair highlight.
            vec3 H = normalize(L + V);
            vec3 tangent = normalize(vec3(N.x, 0.0, N.z)
                                     + vec3(0.0, 0.001, 0.0));
            float th = dot(tangent, H);
            float aniso = pow(sqrt(max(1.0 - th * th, 0.0)), 24.0);
            float fres = pow(1.0 - max(dot(N, V), 0.0), 3.0);
            col += (vec3(0.92, 0.88, 0.98) * aniso * 0.10
                    + vec3(0.80, 0.74, 0.90) * fres * 0.06)
                 * smoothstep(-0.1, 0.4, dot(N, L));
        }
    }
}

void main() {
    if (material.params.z > 0.5) {
        // Outline pass; preview_gpu.cpp only runs it in cel / cel+wire
        // modes (wireframe alone carries its own silhouette lines).
        pixel = vec4(encode(material.line.rgb), 1.0);
        return;
    }
    vec3 base = material.base.rgb;
    if (material.params.w > 0.5) base = texture(uMap, vUv).rgb;
    // Procedural skin texture (quality pass): albedo modulation under
    // the SDF face features so eyes/lips stay clean; bump gradient /
    // roughness are consumed by the lighting below.
    bool skin_quality = material.flags.z > 0.5 && frame.face0.x > 0.5;
    vec3 skin_bump_grad = vec3(0.0);
    float skin_roughness = 0.6;
    float skin_oil_amount = 0.0;
    if (skin_quality) {
        float footprint = length(fwidth(vModelPos));
        base *= skin_procedural(vModelPos, footprint,
                                material.face_flags.x,
                                skin_bump_grad, skin_roughness,
                                skin_oil_amount);
    }
    // Procedural face: replace the painted features in the base colour
    // before cel shading, so shadow/rim apply to the SDF face as they did
    // to the texture. Skin fill is the material base (extras.base).
    if (material.face_flags.x > 0.5 && frame.face0.x > 0.5)
        base = face_feature_shade(vUv, base, material.base.rgb);
    // Hair lock partings, with the SDF face so the default painted
    // rendering stays unchanged.
    if (material.face_flags.z > 0.5 && frame.face0.x > 0.5) {
        vec2 strand = hair_strand(vUv);
        vec3 groove_col = material.face_flags.w > 0.5 ? material.line.rgb
                                                      : material.shade.rgb;
        base = mix(base * strand.x, groove_col, strand.y);
    }

    vec3 N = normalize(vNormal);
    vec3 V = normalize(vViewDir);
    if (!gl_FrontFacing) N = -N;
    if (skin_quality) {
        // Micro-bump normal perturbation, capped so the cel boundary
        // never breaks up (preview_shading.h mirror).
        vec3 grad = skin_bump_grad - N * dot(skin_bump_grad, N);
        vec3 perturb = grad * 0.0012;
        float plen = length(perturb);
        if (plen > 0.08) perturb *= 0.08 / plen;
        N = normalize(N + perturb);
    }
    bool mj_lighting = frame.mj0.x > 0.5;
    // Quality pass / SSS / hair sheen key off the directional key in
    // Mj mode, the camera-linked light otherwise.
    vec3 L = mj_lighting ? normalize(frame.mj1.xyz)
                         : normalize(frame.light.xyz);
    float mj_brooch = 0.0;

    vec3 col;
    float alpha = material.base.a;
    if (material.flags.y > 0.5) {
        // CRYSTAL: fresnel + specular over the vertex colour.
        float d = dot(N, L) * 0.5 + 0.5;
        float f = pow(1.0 - max(dot(N, V), 0.0), 2.2);
        float sp = pow(max(dot(reflect(-L, N), V), 0.0), 10.0);
        col = vColor.rgb * (0.62 + 0.62 * smoothstep(0.3, 0.95, d))
            + vec3(0.10, 0.62, 0.42) * f * 0.55
            + vec3(0.85, 1.0, 0.9) * sp * 0.45;
        alpha = 1.0;
    } else if (material.flags.x > 0.5) {
        // FLAT: unlit line / accent materials (Mj scene lighting
        // still shades them so brooch/window light reaches lines).
        col = base * vColor.rgb;
        if (mj_lighting)
            col *= mj_lighting_factor(N, vModelPos, material.params.x,
                                      vColor.a, mj_brooch);
    } else if (mj_lighting) {
        // Mj four-point scene lighting replaces the single-light cel
        // factor (mj_lighting_factor above); rim/quality/SSS below
        // are shared with the cel path.
        col = base * vColor.rgb
            * mj_lighting_factor(N, vModelPos, material.params.x,
                                 vColor.a, mj_brooch);
        float r = pow(1.0 - max(dot(N, V), 0.0), 2.6);
        float rl = smoothstep(0.42, 0.50,
                              r * smoothstep(-0.1, 0.5,
                                             dot(N, normalize(vec3(L.x, L.y * 0.4, -0.15)))));
        col += rl * material.params.y * (col * 0.9 + 0.05);
        quality_pass(col, base, N, V, L, skin_quality, skin_roughness,
                   skin_oil_amount, mj_brooch);
    } else {
        // Cel shadow: hard two-tone split. Vertex colour alpha is how
        // easily the shadow takes (1 = takes it fully); bias shifts the
        // boundary.
        float d = dot(N, L) * 0.5 + 0.5;
        float s = smoothstep(0.49, 0.51,
                             d + material.params.x * 0.5 - (1.0 - vColor.a) * 0.9 + 0.09);
        vec3 tint = material.shade.rgb / max(material.base.rgb, vec3(0.001));
        col = base * vColor.rgb * mix(tint, vec3(1.0), s);
        // Rim light from the light side.
        float r = pow(1.0 - max(dot(N, V), 0.0), 2.6);
        float rl = smoothstep(0.42, 0.50,
                              r * smoothstep(-0.1, 0.5,
                                             dot(N, normalize(vec3(L.x, L.y * 0.4, -0.15)))));
        col += rl * material.params.y * (col * 0.9 + 0.05);
        quality_pass(col, base, N, V, L, skin_quality, skin_roughness,
                     skin_oil_amount, 0.0);
    }

    int mode = int(frame.pose2.z + 0.5);
    if (mode == 1 || mode == 2) {
        if (mode == 1) {
            // Wireframe alone: faint face fill (cel colour toward the
            // background clear colour) so the shape still reads, and
            // opaque so transparent materials do not wash the lines out.
            col = mix(vec3(0.72, 0.80, 0.86), col, 0.22);
            alpha = 1.0;
        }
        // material.line is the material's line colour, or the dark
        // fallback preview_gpu.cpp pushes when it has none.
        col = mix(col, material.line.rgb, wire_line_factor(frame.pose2.w));
    }
    // G33: ordered dither before output quantization so the cel
    // shade / background gradients do not band. Sub-LSB amplitude;
    // only with the SDF face on (default rendering unchanged).
    if (frame.face0.x > 0.5) {
        ivec2 fc = ivec2(gl_FragCoord.xy) & 3;
        float bayer = float((fc.x ^ fc.y) + fc.y * 2) / 16.0;
        col += (bayer - 0.5) / 255.0;
    }
    pixel = vec4(encode(col), alpha);
}
