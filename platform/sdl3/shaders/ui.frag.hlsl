/* ui.frag.hlsl — palette display-list fragment shader.
 *
 * One R8 atlas holds both art and glyph pixels. meta.x is the command's
 * palette index (foreground for text), meta.y the font shade tone and
 * meta.z the outline tone. Mode:
 *   0 = solid rect: draw meta.x.
 *   1 = image: the atlas texel is a palette index, 0 is transparent.
 *   2 = text: 0 transparent, 0xFE foreground, 0x14 shade, 0xFD outline
 *       (baked into the glyph cell); any other index is kept.
 *
 * The source texel comes from the flat src/dst rects and SV_Position, not
 * from interpolated UVs: local = floor(pos.xy) - dst.xy, then
 * st = src.xy + (2*local+1)*src.wh / (2*dst.wh). This is the software
 * replay's nearest mapping, exact for every stretch ratio. The sample UV is
 * the texel centre, well away from filtering boundaries.
 *
 * SDL_GPU pairs textures and samplers: each sampled texture needs its own
 * SamplerState at the matching s register; fragment resources live in space2.
 */
#define UI_ATLAS_SIZE 2048.0

Texture2D<float>  atlas_tex : register(t0, space2);
Texture2D<float4> pal_tex   : register(t1, space2);
SamplerState      atlas_smp : register(s0, space2);
SamplerState      pal_smp   : register(s1, space2);

float4 main(float4 pos : SV_Position, nointerpolation int4 src : TEXCOORD1,
            nointerpolation int4 dst : TEXCOORD2,
            nointerpolation uint4 meta : TEXCOORD3) : SV_Target0
{
    uint mode = meta.w;
    uint idx;

    if (mode == 0) {
        idx = meta.x;
    } else {
        int2 local = int2(pos.xy) - dst.xy;
        int2 st = src.xy;
        st.x += (2 * local.x + 1) * src.z / (2 * dst.z);
        st.y += (2 * local.y + 1) * src.w / (2 * dst.w);
        float2 auv = float2((st.x + 0.5) / UI_ATLAS_SIZE,
                            (st.y + 0.5) / UI_ATLAS_SIZE);
        uint v = (uint)(atlas_tex.Sample(atlas_smp, auv).r * 255.0 + 0.5);
        if (v == 0)
            discard;
        if (mode == 1) {
            idx = v;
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
    return float4(
        pal_tex.Sample(pal_smp, float2((idx + 0.5) / 256.0, 0.5)).rgb, 1.0);
}
