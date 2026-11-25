/* palette.vert.hlsl — one oversized triangle that covers the viewport.
 *
 * SDL_GPU maps NDC (-1,-1) to the viewport's lower-left and performs the
 * Vulkan Y flip itself, so the UVs are authored for the top-down frame
 * texture: the screen bottom (pos.y=-1) samples the frame's bottom row
 * (v=1). The triangle extends beyond NDC [-1,1]; the viewport/scissor clips
 * it to the integer-scaled game rectangle.
 *
 * Vertex semantics start at TEXCOORD0 (SDL_GPU's D3D12 convention); Vulkan
 * uses the declaration order as the attribute locations.
 */
struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut main(float2 pos : TEXCOORD0, float2 uv : TEXCOORD1)
{
    VSOut o;
    o.pos = float4(pos, 0.0, 1.0);
    o.uv = uv;
    return o;
}
