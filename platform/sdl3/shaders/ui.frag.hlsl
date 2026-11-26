/* ui.frag.hlsl — palette display-list fragment shader.
 *
 * Mode 0: solid rect, meta.x is the palette index.
 * Mode 1: image; the art atlas texel is a palette index. meta.x = 1 draws
 *         index 0 as a colour (opaque images), 0 treats it as transparent.
 * Mode 2: bitmap text; 0xFE foreground, 0x14 shade, 0xFD outline, 0 clear.
 * Mode 3: vector text; the text atlas is R8 coverage, meta.x is the colour
 *         and the output alpha is the coverage (the blend state composites
 *         it over the bitmap panel). meta.y is the outline colour (0xFF for
 *         none) and meta.z the outline radius in texels: pixels outside the
 *         glyph take the largest coverage found on two rings at that radius,
 *         which reproduces the bitmap font's 1 px canvas outline at native
 *         resolution. Glyph cells are baked with two radii of transparent
 *         padding so every ring sample stays inside the uploaded cell.
 *
 * The source texel comes from the flat src/dst rects and SV_Position.
 * local is quantized to the canvas grid (device pixels divided by the
 * layer scale), so a stretched 9-slice samples the same texel per canvas
 * pixel as the software replay. st = src.xy + (2*local+1)*src.wh /
 * (2*dst.wh), with dst also brought back to canvas units. This keeps the
 * GPU and the renderer pixel-identical at UI zoom 1.
 *
 * SDL_GPU pairs textures and samplers: each sampled texture needs its own
 * SamplerState at the matching s register; fragment resources live in space2.
 */
#define UI_ATLAS_SIZE 2048.0

Texture2D<float>  atlas_tex : register(t0, space2); /* art + bitmap glyphs */
Texture2D<float4> pal_tex   : register(t1, space2);
Texture2D<float>  text_tex  : register(t2, space2); /* vector coverage */
SamplerState      atlas_smp : register(s0, space2);
SamplerState      pal_smp   : register(s1, space2);
SamplerState      text_smp  : register(s2, space2);

float4 main(float4 pos : SV_Position, nointerpolation int4 src : TEXCOORD1,
            nointerpolation int4 dst : TEXCOORD2,
            nointerpolation uint4 meta : TEXCOORD3,
            nointerpolation uint scl : TEXCOORD4) : SV_Target0
{
    uint mode = meta.w;
    uint idx;
    float alpha = 1.0;

    if (mode == 0) {
        idx = meta.x;
    } else {
        int s = scl > 0 ? (int)scl : 1;
        int2 local = (int2(pos.xy) - dst.xy) / s;
        int2 dw = int2(dst.z, dst.w) / s;
        int2 st = src.xy;
        st.x += (2 * local.x + 1) * src.z / (2 * dw.x);
        st.y += (2 * local.y + 1) * src.w / (2 * dw.y);
        float2 auv = float2((st.x + 0.5) / UI_ATLAS_SIZE,
                            (st.y + 0.5) / UI_ATLAS_SIZE);

        if (mode == 3) {
            float a = text_tex.Sample(text_smp, auv).r;
            if (a > 0.0) {
                idx = meta.x;
                alpha = a;
            } else {
                uint r = meta.z;
                float o = 0.0;
                if (r == 0 || meta.y == 0xFF)
                    discard;
                const float2 dirs[8] = {
                    float2(1.0, 0.0), float2(-1.0, 0.0),
                    float2(0.0, 1.0), float2(0.0, -1.0),
                    float2(0.707107, 0.707107),
                    float2(-0.707107, 0.707107),
                    float2(0.707107, -0.707107),
                    float2(-0.707107, -0.707107),
                };
                float2 step = float2(r / UI_ATLAS_SIZE, r / UI_ATLAS_SIZE);
                [unroll] for (int i = 0; i < 8; i++) {
                    o = max(o, text_tex.Sample(text_smp,
                                               auv + dirs[i] * step).r);
                    if (r > 1)
                        o = max(o, text_tex.Sample(
                                       text_smp,
                                       auv + dirs[i] * step * 0.5).r);
                }
                if (o <= 0.0)
                    discard;
                idx = meta.y;
                alpha = o;
            }
        } else {
            uint v = (uint)(atlas_tex.Sample(atlas_smp, auv).r * 255.0 + 0.5);
            if (mode == 1) {
                if (v == 0 && meta.x == 0)
                    discard;
                idx = v;
            } else if (v == 0) {
                discard;
            } else if (v == 0xFE) {
                idx = meta.x;
            } else if (v == 0x14) {
                idx = meta.y;
            } else if (v == 0xFD) {
                if (meta.z == 0xFF)
                    discard;
                idx = meta.z;
            } else {
                idx = v;
            }
        }
    }
    return float4(
        pal_tex.Sample(pal_smp, float2((idx + 0.5) / 256.0, 0.5)).rgb, alpha);
}
