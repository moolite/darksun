/* ui.vert.hlsl — one palette display-list vertex.
 *
 * Positions are already in NDC (the CPU applies the game rect and target
 * size). src/dst are integer source/destination rects: the fragment uses
 * them to pick the exact texel with the same (2*local+1)*src/(2*dst)
 * mapping as the software replay, so stretched 9-slice edges cannot land on
 * a half-texel boundary differently on the GPU. The meta bytes (palette
 * index, shade, outline, mode) must stay flat.
 */
struct VSIn {
    float2 pos  : TEXCOORD0;
    int4   src  : TEXCOORD1;   /* atlas x, y, w, h */
    int4   dst  : TEXCOORD2;   /* target x, y, w, h */
    nointerpolation uint4 meta : TEXCOORD3;
};

struct VSOut {
    float4 pos  : SV_Position;
    nointerpolation int4 src  : TEXCOORD1;
    nointerpolation int4 dst  : TEXCOORD2;
    nointerpolation uint4 meta : TEXCOORD3;
};

VSOut main(VSIn input)
{
    VSOut o;
    o.pos = float4(input.pos, 0.0, 1.0);
    o.src = input.src;
    o.dst = input.dst;
    o.meta = input.meta;
    return o;
}
