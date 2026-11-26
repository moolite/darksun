/* ui.vert.hlsl — one palette display-list vertex.
 *
 * Positions are already in NDC (the CPU applies the game rect and target
 * size). src/dst are integer source/destination rects: the fragment uses
 * them and the canvas scale to pick the texel on the canvas grid, so a
 * stretched 9-slice cannot land on a different source texel than the
 * software replay. The meta bytes (palette index, shade, outline, mode)
 * must stay flat.
 */
struct VSIn {
    float2 pos  : TEXCOORD0;
    int4   src  : TEXCOORD1;   /* atlas x, y, w, h */
    int4   dst  : TEXCOORD2;   /* target x, y, w, h (device pixels) */
    nointerpolation uint4 meta : TEXCOORD3;
    uint   scl  : TEXCOORD4;   /* device pixels per canvas pixel */
};

struct VSOut {
    float4 pos  : SV_Position;
    nointerpolation int4 src  : TEXCOORD1;
    nointerpolation int4 dst  : TEXCOORD2;
    nointerpolation uint4 meta : TEXCOORD3;
    nointerpolation uint scl  : TEXCOORD4;
};

VSOut main(VSIn input)
{
    VSOut o;
    o.pos = float4(input.pos, 0.0, 1.0);
    o.src = input.src;
    o.dst = input.dst;
    o.meta = input.meta;
    o.scl = input.scl;
    return o;
}
