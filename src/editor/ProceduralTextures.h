#pragma once

#include <donut/core/math/math.h>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace ray
{
    struct GradientStop
    {
        float pos = 0.f; // 0.0 .. 1.0
        donut::math::float3 color = { 1.f, 1.f, 1.f }; // display sRGB 0..1
    };

    // Kirjoittaa saumattoman 256x256 8-bittisen Voronoi-tekstuurin PNG-tiedostoksi.
    bool WriteVoronoi256Png(const std::filesystem::path& outPath, int cellCount, uint32_t seed, bool invert);

    // Kirjoittaa 256x1 8-bit RGBA -gradienttipalkin PNG-tiedostoksi (esim. liekkivärit: keltainen -> oranssi -> musta).
    bool WriteGradientRamp256Png(const std::filesystem::path& outPath, const std::vector<GradientStop>& stops);
}
