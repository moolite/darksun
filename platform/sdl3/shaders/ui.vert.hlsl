/* ui.vert.hlsl — one palette display-list vertex.
 *
 * Positions are already in NDC (the CPU applies the game rect and target
 * size). The four meta bytes (palette index, shade index, outline index,
 * mode) must stay flat: interpolating a palette index would sample a
 * different colour at every pixel.
 */
struct VSIn {
    float2 pos  : TEXCOORD0;
    float2 uv   : TEXCOORD1;
    nointerpolation uint4 meta : TEXCOORD2;
};

struct VSOut {
    float4 pos  : SV_Position;
    float2 uv   : TEXCOORD1;
    nointerpolation uint4 meta : TEXCOORD2;
};

VSOut main(VSIn input)
{
    VSOut o;
    o.pos = float4(input.pos, 0.0, 1.0);
    o.uv = input.uv;
    o.meta = input.meta;
    return o;
}
