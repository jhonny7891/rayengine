// RayEngine - Voronoi Tint (built-in): real-time procedural Voronoi + 4-stop Albedo Gradient Ramp (no textures needed).
// [Shader] name "Voronoi Tint" id "b8a4e2c17f394d60a1c5e8b24f9d3071" model Standard
// [Property] color BaseColor = (1, 1, 1) "Base Color"
// [Property] float CellScale = 8 range(1, 64) "Voronoi Cell Scale"
// [Property] float CellJitter = 0.85 range(0, 1) "Voronoi Jitter"
// [Property] float TintStrength = 0.85 range(0, 1) "Tint Strength"
// [Property] color Stop1Color = (0.12, 0.14, 0.18) "Gradient Stop 1"
// [Property] float Stop1Pos = 0.00 range(0, 1) "Stop 1 Position"
// [Property] color Stop2Color = (0.35, 0.45, 0.55) "Gradient Stop 2"
// [Property] float Stop2Pos = 0.35 range(0, 1) "Stop 2 Position"
// [Property] color Stop3Color = (0.75, 0.70, 0.58) "Gradient Stop 3"
// [Property] float Stop3Pos = 0.70 range(0, 1) "Stop 3 Position"
// [Property] color Stop4Color = (0.95, 0.92, 0.85) "Gradient Stop 4"
// [Property] float Stop4Pos = 1.00 range(0, 1) "Stop 4 Position"
// [Property] float Roughness = 0.55 range(0, 1) "Roughness"
// [Property] float Metallic = 0.0 range(0, 1) "Metallic"
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission

float2 TintVoronoiHash(float2 p)
{
    p = float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)));
    return frac(sin(p) * 43758.5453);
}

float TintVoronoi2D(float2 uv, float scale, float jitter)
{
    float2 g = uv * scale;
    float2 n = floor(g);
    float2 f = frac(g);
    float best = 8.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            float2 lattice = float2(x, y);
            float2 rnd = lerp(float2(0.5, 0.5), TintVoronoiHash(n + lattice), jitter);
            float2 diff = lattice + rnd - f;
            best = min(best, dot(diff, diff));
        }
    }
    return saturate(sqrt(best) / 0.85);
}

float3 EvalTintGradient4(float t)
{
    t = saturate(t);
    if (t <= Stop1Pos)
        return Stop1Color;
    if (t <= Stop2Pos)
        return lerp(Stop1Color, Stop2Color, saturate((t - Stop1Pos) / max(Stop2Pos - Stop1Pos, 0.0001)));
    if (t <= Stop3Pos)
        return lerp(Stop2Color, Stop3Color, saturate((t - Stop2Pos) / max(Stop3Pos - Stop2Pos, 0.0001)));
    if (t <= Stop4Pos)
        return lerp(Stop3Color, Stop4Color, saturate((t - Stop3Pos) / max(Stop4Pos - Stop3Pos, 0.0001)));
    return Stop4Color;
}

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    const float v = TintVoronoi2D(input.uv, CellScale, CellJitter);
    const float3 rampColor = EvalTintGradient4(v);
    o.baseColor = lerp(BaseColor, BaseColor * rampColor, TintStrength);
    o.roughness = Roughness;
    o.metallic = Metallic;
    o.emission = Emission * EmissionStrength;
}
