// RayEngine - Voronoi Flame (built-in): real-time procedural Voronoi + 4-stop Albedo Gradient Ramp (no textures needed),
// with Grass-style Cutout, Translucency, Variation patches, and Wind Lean + Deform flutter.
// [Shader] name "Voronoi Flame" id "c9d5f3a28e404e71b2d6f9c35a0e4182" model Translucent cutout from BaseColorMap deform
// [Property] texture BaseColorMap "Flame Shape / Base Map (Alpha = Cutout)" srgb white
// [Property] color BaseColor = (1.0, 1.0, 1.0) "Base Color"
// [Property] float CellScale = 10 range(1, 64) "Voronoi Cell Scale"
// [Property] float CellJitter = 0.85 range(0, 1) "Voronoi Jitter"
// [Property] float ScrollSpeed = 1.5 range(0, 10) "Flame Speed"
// [Property] color Stop1Color = (1.0, 0.90, 0.20) "Gradient Stop 1 (Core)"
// [Property] float Stop1Pos = 0.00 range(0, 1) "Stop 1 Position"
// [Property] color Stop2Color = (1.0, 0.35, 0.03) "Gradient Stop 2 (Mid)"
// [Property] float Stop2Pos = 0.35 range(0, 1) "Stop 2 Position"
// [Property] color Stop3Color = (0.55, 0.04, 0.01) "Gradient Stop 3 (Outer)"
// [Property] float Stop3Pos = 0.72 range(0, 1) "Stop 3 Position"
// [Property] color Stop4Color = (0.02, 0.01, 0.01) "Gradient Stop 4 (Tip)"
// [Property] float Stop4Pos = 1.00 range(0, 1) "Stop 4 Position"
// [Property] color TransmissionColor = (1.0, 0.45, 0.08) "Transmission Color"
// [Property] float Translucency = 0.75 range(0, 1) "Translucency"
// [Property] color VariationColor = (0.25, 0.55, 1.0) "Variation Color"
// [Property] float Variation = 0 range(0, 1) "Variation"
// [Property] float VariationSize = 4 range(0.1, 100) "Variation Size"
// [Property] float LeanStrength = 0.5 range(0, 4) "Lean Strength"
// [Property] float BendStrength = 1.8 range(0, 4) "Bend Strength"
// [Property] float BendHeight = 1.0 range(0.05, 20) "Bend Height"
// [Property] float Flutter = 1.5 range(0, 4) "Flutter"
// [Property] float FlutterSpeed = 1.5 range(0.1, 4) "Flutter Speed"
// [Property] float Stiffness = 0.2 range(0, 1) "Stiffness"
// [Property] color Emission = (1.0, 0.45, 0.05) "Emission" emission
// [Property] float EmissionStrength = 12 range(0, 200) "Emission Strength" emission

float2 FlameVoronoiHash(float2 p)
{
    p = float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)));
    return frac(sin(p) * 43758.5453);
}

float FlameVoronoi2D(float2 uv, float scale, float jitter)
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
            float2 rnd = lerp(float2(0.5, 0.5), FlameVoronoiHash(n + lattice), jitter);
            float2 diff = lattice + rnd - f;
            best = min(best, dot(diff, diff));
        }
    }
    return saturate(sqrt(best) / 0.85);
}

float3 EvalFlameGradient4(float t)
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

float FlameVariationPatch(float2 p, float size)
{
    const float2 cell = p / max(size, 0.01);
    const float2 i = floor(cell);
    const float2 f = cell - i;
    const float2 u = f * f * (3.0 - 2.0 * f);
    const float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453);
    const float b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
    const float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453);
    const float d = frac(sin(dot(i + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    const float4 shapeSample = SampleTexture(BaseColorMap, input);
    const float2 animUv = input.uv + float2(0.0, -input.time * ScrollSpeed * 0.25);
    const float v = FlameVoronoi2D(animUv, CellScale, CellJitter);

    // 0 = hot core (Stop 1), 1 = cool black tip (Stop 4)
    const float gradT = saturate(v * 0.85 + input.uv.y * 0.35);
    float3 flameCol = EvalFlameGradient4(gradT);

    const float drift = Variation * FlameVariationPatch(input.position.xz, VariationSize);
    const float3 tint = lerp(float3(1.0, 1.0, 1.0), VariationColor, drift);
    flameCol *= tint;

    o.baseColor = BaseColor * flameCol * shapeSample.rgb;
    o.roughness = 0.85;
    o.metallic = 0.0;
    o.transmission = TransmissionColor * flameCol * Translucency;
    o.emission = flameCol * Emission * EmissionStrength;
}

float Opacity(SurfaceInput input)
{
    return SampleTexture(BaseColorMap, input).a;
}

void Deform(inout DeformVertex v, DeformInput input)
{
    float3 bend = input.wind * (BendStrength * 0.04 * BendHeight / (1.0 + 4.0 * Stiffness));
    const float seed = (v.position.x * 6.0 + v.position.z * 4.7) / max(BendHeight, 0.05) + input.phase * 6.2831853;
    const float t = input.time * FlutterSpeed;
    const float strength = Flutter * 0.015 * BendHeight * (1.0 + 0.3 * length(input.wind));
    bend += float3(sin(t * 7.0 + seed), 0.0, cos(t * 5.3 + seed * 1.7)) * strength;
    BendByHeight(v, bend, BendHeight);
}
