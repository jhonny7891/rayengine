#include "editor/ProceduralTextures.h"

#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ray
{
    namespace
    {
        uint32_t Hash2D(int x, int y, uint32_t seed)
        {
            uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 1442695041u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return h ^ (h >> 16);
        }

        float HashFloat(int x, int y, uint32_t seed)
        {
            return static_cast<float>(Hash2D(x, y, seed) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
        }

        int WrapMod(int a, int n)
        {
            int r = a % n;
            return r < 0 ? r + n : r;
        }
    }

    bool WriteVoronoi256Png(const std::filesystem::path& outPath, int cellCount, uint32_t seed, bool invert)
    {
        constexpr int kSize = 256;
        const int cells = std::clamp(cellCount, 2, 64);
        std::vector<uint8_t> pixels(kSize * kSize, 0);

        const float maxDist = 0.85f;
        for (int py = 0; py < kSize; ++py)
        {
            const float gy = (static_cast<float>(py) + 0.5f) / static_cast<float>(kSize) * static_cast<float>(cells);
            const int cy0 = static_cast<int>(std::floor(gy));
            for (int px = 0; px < kSize; ++px)
            {
                const float gx = (static_cast<float>(px) + 0.5f) / static_cast<float>(kSize) * static_cast<float>(cells);
                const int cx0 = static_cast<int>(std::floor(gx));

                float bestD2 = 1e9f;
                for (int dy = -1; dy <= 1; ++dy)
                {
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        const int nx = cx0 + dx;
                        const int ny = cy0 + dy;
                        const int wx = WrapMod(nx, cells);
                        const int wy = WrapMod(ny, cells);

                        const float fx = static_cast<float>(nx) + HashFloat(wx, wy, seed);
                        const float fy = static_cast<float>(ny) + HashFloat(wx, wy, seed + 9973u);
                        const float ddx = fx - gx;
                        const float ddy = fy - gy;
                        const float d2 = ddx * ddx + ddy * ddy;
                        if (d2 < bestD2)
                            bestD2 = d2;
                    }
                }

                float v = std::clamp(std::sqrt(bestD2) / maxDist, 0.f, 1.f);
                if (invert)
                    v = 1.f - v;
                pixels[size_t(py * kSize + px)] = static_cast<uint8_t>(std::lround(v * 255.f));
            }
        }

        std::error_code ec;
        std::filesystem::create_directories(outPath.parent_path(), ec);
        return stbi_write_png(outPath.string().c_str(), kSize, kSize, 1, pixels.data(), kSize) != 0;
    }

    bool WriteGradientRamp256Png(const std::filesystem::path& outPath, const std::vector<GradientStop>& rawStops)
    {
        constexpr int kWidth = 256;
        constexpr int kHeight = 4; // 4px korkea jotta helppo esikatsella ja suodattaa
        std::vector<GradientStop> stops = rawStops;
        if (stops.empty())
        {
            stops.push_back({ 0.0f, { 1.0f, 0.92f, 0.20f } }); // keltainen
            stops.push_back({ 0.45f, { 1.0f, 0.35f, 0.02f } }); // oranssi
            stops.push_back({ 1.0f, { 0.04f, 0.02f, 0.02f } }); // musta
        }
        std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.pos < b.pos; });

        std::vector<uint8_t> rgba(kWidth * kHeight * 4, 255);
        for (int x = 0; x < kWidth; ++x)
        {
            const float t = static_cast<float>(x) / static_cast<float>(kWidth - 1);
            donut::math::float3 c = stops.front().color;
            if (t >= stops.back().pos)
            {
                c = stops.back().color;
            }
            else
            {
                for (size_t i = 0; i + 1 < stops.size(); ++i)
                {
                    if (t >= stops[i].pos && t <= stops[i + 1].pos)
                    {
                        const float span = std::max(stops[i + 1].pos - stops[i].pos, 1e-5f);
                        const float u = std::clamp((t - stops[i].pos) / span, 0.f, 1.f);
                        c = stops[i].color * (1.f - u) + stops[i + 1].color * u;
                        break;
                    }
                }
            }

            const uint8_t r = static_cast<uint8_t>(std::lround(std::clamp(c.x, 0.f, 1.f) * 255.f));
            const uint8_t g = static_cast<uint8_t>(std::lround(std::clamp(c.y, 0.f, 1.f) * 255.f));
            const uint8_t b = static_cast<uint8_t>(std::lround(std::clamp(c.z, 0.f, 1.f) * 255.f));
            for (int y = 0; y < kHeight; ++y)
            {
                const size_t idx = size_t((y * kWidth + x) * 4);
                rgba[idx + 0] = r;
                rgba[idx + 1] = g;
                rgba[idx + 2] = b;
                rgba[idx + 3] = 255;
            }
        }

        std::error_code ec;
        std::filesystem::create_directories(outPath.parent_path(), ec);
        return stbi_write_png(outPath.string().c_str(), kWidth, kHeight, 4, rgba.data(), kWidth * 4) != 0;
    }
}
