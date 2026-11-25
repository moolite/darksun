/* palette.frag.hlsl — 8-bit index texture through a 256x1 palette LUT.
 *
 * SDL_GPU binds texture/sampler pairs, so every sampled texture needs its
 * own SamplerState at the matching s register, even when the settings are
 * identical. Fragment resources live in space2 (the SPIR-V descriptor set
 * SDL_GPU expects for fragment sampled textures), vertex resources in
 * space0 and fragment uniforms in space3.
 *
 * The nearest sampler and the exact (idx + 0.5) / 256 lookup keep palette
 * indices from bleeding; frame_tex is R8_UNORM, pal_tex is RGBA8_UNORM.
 */
Texture2D<float>  frame_tex : register(t0, space2);
Texture2D<float4> pal_tex   : register(t1, space2);
SamplerState      frame_smp : register(s0, space2);
SamplerState      pal_smp   : register(s1, space2);

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    uint idx = (uint)(frame_tex.Sample(frame_smp, uv).r * 255.0 + 0.5);
    float2 pal_uv = float2((idx + 0.5) / 256.0, 0.5);
    return float4(pal_tex.Sample(pal_smp, pal_uv).rgb, 1.0);
}
