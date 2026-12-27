// RayEngine - mesh data checks.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshData.h"

#include <cmath>
#include <unordered_map>

using namespace donut::math;

namespace ray
{
    static bool Finite(const float3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

static std::string ValidateAnimation(const MeshData& mesh)
{
    for (size_t b = 0; b < mesh.bones.size(); ++b)
    {
        const int32_t parent = mesh.bones[b].parent;
        if (parent >= int32_t(b) || parent < -1)
            return "a bone's parent comes after it";
    }

    if (!mesh.boneWeights.empty() || !mesh.boneIndices.empty())
    {
        const size_t vertexCount = mesh.positions.size();
        if (mesh.boneWeights.size() != vertexCount || mesh.boneIndices.size() != vertexCount)
            return "bone weight count doesn't match vertex count";

        for (const uint4& i : mesh.boneIndices)
        {
            if (i.x >= mesh.bones.size() || i.y >= mesh.bones.size() || i.z >= mesh.bones.size() || i.w >= mesh.bones.size())
                return "a vertex follows a bone that doesn't exist";
        }

        for (const float4& w : mesh.boneWeights)
        {
            if (!std::isfinite(w.x + w.y + w.z + w.w))
                return "a bone weight is not a finite number";
        }
    }

    for (const AnimationClip& clip : mesh.clips)
    {
        if (clip.frameCount == 0 || !(clip.frameRate > 0.f))
            return "animation " + clip.name + " has no frames";

        const size_t expectedFrameCount = size_t(clip.frameCount) * mesh.bones.size();
        if (clip.frames.size() != expectedFrameCount)
            return "animation " + clip.name + " doesn't have every bone's every frame";
    }

    return {};
}

std::string ValidateMesh(const MeshData& mesh)
    {
        const auto& positions = mesh.positions;
        const auto& indices = mesh.indices;
        const auto& normals = mesh.normals;
        const auto& uvs = mesh.uvs;
        const auto& tangents = mesh.tangents;
        const auto& parts = mesh.parts;
        const auto& triangleObjects = mesh.triangleObjects;
        const auto& objects = mesh.objects;
        const auto& clips = mesh.clips;
        const auto& slots = mesh.slots;

        if (std::string problem = ValidateAnimation(mesh); !problem.empty())
            return problem;
        if (positions.empty() && indices.empty() && !clips.empty())
            return {};
        if (positions.empty() || indices.empty())
            return "it has no triangles";
        if (normals.size() != positions.size())
            return "normal count doesn't match vertex count";
        if (!uvs.empty() && uvs.size() != positions.size())
            return "texture coordinate count doesn't match vertex count";
        if (!tangents.empty() && tangents.size() != positions.size())
            return "tangent count doesn't match vertex count";
        if (indices.size() % 3 != 0)
            return "index count isn't a multiple of 3";
        const uint32_t positionsSize = static_cast<uint32_t>(positions.size());
        for (uint32_t index : indices)
            if (index >= positionsSize)
                return "an index points past the last vertex";
        const uint32_t indicesSize = static_cast<uint32_t>(indices.size());
        for (uint32_t i = 0; i < indicesSize; ++i)
            if (!Finite(indices[i]))
                return "a vertex position is not a finite number";
        const uint32_t normalsSize = static_cast<uint32_t>(normals.size());
        for (uint32_t i = 0; i < normalsSize; ++i)
            if (!Finite(normals[i]))
                return "a normal is not a finite number";
        if (!triangleObjects.empty())
        {
            const uint32_t triangleObjectsSize = static_cast<uint32_t>(triangleObjects.size());
            if (triangleObjectsSize != mesh.TriangleCount())
                return "the objects' triangle count doesn't match the mesh's";
            for (uint32_t object : triangleObjects)
                if (object >= objects.size())
                    return "a triangle names an object past the last";
        }

        uint32_t expectedFirst = 0;
        const uint32_t partsSize = static_cast<uint32_t>(parts.size());
        for (uint32_t i = 0; i < partsSize; ++i)
        {
            const MeshPart& part = parts[i];
            if (part.firstIndex != expectedFirst || part.indexCount == 0 || part.indexCount % 3 != 0)
                return "material parts don't cover the triangles in order";
            if (part.slot >= slots.size())
                return "a part uses a material slot that doesn't exist";
            expectedFirst += part.indexCount;
        }
        if (expectedFirst != indicesSize)
            return "material parts don't cover every triangle";
        return {};
    }

    void ComputeBounds(MeshData& mesh)
    {
        mesh.bounds = box3::empty();
        for (const float3& p : mesh.positions)
            mesh.bounds = mesh.bounds | p;
    }

std::vector<uint32_t> DeformVertexMask(const MeshData& mesh, const std::vector<bool>& slotDeforms)
{
    bool still = false;
    for (const MeshPart& part : mesh.parts)
        still = still || !(part.slot < slotDeforms.size() && slotDeforms[part.slot]);
    if (!still)
        return {};

    std::vector<uint32_t> mask((mesh.positions.size() + 31) / 32, 0u);
    for (const MeshPart& part : mesh.parts)
    {
        if (part.slot >= slotDeforms.size() || !slotDeforms[part.slot])
            continue;

        for (uint32_t i = part.firstIndex; i < part.firstIndex + part.indexCount && i < mesh.indices.size(); ++i)
        {
            const uint32_t v = mesh.indices[i];
            if (v < mask.size() * 32)
                mask[v / 32] |= 1u << (v % 32);
        }
    }
    return mask;
}

    bool MovePivotToBottomCentre(MeshData& mesh)
    {
        if (mesh.Skinned() || mesh.positions.empty() || mesh.bounds.isempty())
            return false;
        const donut::math::float3 centre = mesh.bounds.center();
        const donut::math::float3 shift(-centre.x, -mesh.bounds.m_mins.y, -centre.z);
        if (shift.x == 0.f && shift.y == 0.f && shift.z == 0.f)
            return false;
        for (donut::math::float3& p : mesh.positions)
            p += shift;
        mesh.bounds = mesh.bounds.translate(shift);
        return true;
    }

MeshData ExtractObject(const MeshData& mesh, uint32_t object)
    {
        MeshData out;
        if (object >= mesh.objects.size() || mesh.triangleObjects.size() != mesh.TriangleCount())
            return out;

        std::vector<uint32_t> slotOf(mesh.slots.size(), UINT32_MAX);
        slotOf.reserve(mesh.slots.size());

        for (const MeshPart& part : mesh.parts)
        {
            const uint32_t endIndex = part.firstIndex + part.indexCount;
            for (uint32_t i = part.firstIndex; i + 2 < endIndex; i += 3)
            {
                if (mesh.triangleObjects[i / 3] == object && part.slot < slotOf.size())
                    slotOf[part.slot] = 0;
            }
        }

        uint32_t slotCount = 0;
        for (uint32_t s = 0; s < slotOf.size(); ++s)
        {
            if (slotOf[s] == 0)
            {
                slotOf[s] = slotCount++;
                out.slots.push_back(mesh.slots[s]);
            }
        }

        const float3 origin = mesh.objects[object].origin;
        std::vector<uint32_t> remap(mesh.positions.size(), UINT32_MAX);
        remap.reserve(mesh.positions.size());

        auto vertex = [&](uint32_t v) {
            if (remap[v] == UINT32_MAX)
            {
                remap[v] = uint32_t(out.positions.size());
                out.positions.push_back(mesh.positions[v] - origin);
                out.normals.push_back(mesh.normals[v]);
                if (!mesh.uvs.empty())
                    out.uvs.push_back(mesh.uvs[v]);
                if (!mesh.tangents.empty())
                    out.tangents.push_back(mesh.tangents[v]);
            }
            return remap[v];
        };

        for (const MeshPart& part : mesh.parts)
        {
            const uint32_t first = uint32_t(out.indices.size());
            const uint32_t endIndex = part.firstIndex + part.indexCount;
            for (uint32_t i = part.firstIndex; i + 2 < endIndex; i += 3)
            {
                if (mesh.triangleObjects[i / 3] != object)
                    continue;

                for (uint32_t k = 0; k < 3; ++k)
                    out.indices.push_back(vertex(mesh.indices[i + k]));
            }
            if (out.indices.size() > first)
                out.parts.push_back({ first, uint32_t(out.indices.size()) - first, slotOf[part.slot] });
        }

        ComputeBounds(out);
        return out;
    }

    namespace
    {
        struct ClipVertex
        {
            float3 pos;
            float3 normal;
            float2 uv;
            float4 tangent;
            bool onCutPlane = false;
        };

        ClipVertex LerpClipVertex(const ClipVertex& a, const ClipVertex& b, float t, bool cutEdge)
        {
            ClipVertex out;
            out.pos = a.pos + (b.pos - a.pos) * t;
            const float3 n = a.normal + (b.normal - a.normal) * t;
            const float len = length(n);
            out.normal = len > 1e-6f ? (n / len) : a.normal;
            out.uv = a.uv + (b.uv - a.uv) * t;
            const float3 tan = float3(a.tangent.x, a.tangent.y, a.tangent.z)
                + (float3(b.tangent.x, b.tangent.y, b.tangent.z) - float3(a.tangent.x, a.tangent.y, a.tangent.z)) * t;
            const float tlen = length(tan);
            const float3 tn = tlen > 1e-6f ? (tan / tlen) : float3(1.f, 0.f, 0.f);
            out.tangent = float4(tn, a.tangent.w);
            out.onCutPlane = cutEdge;
            return out;
        }

std::vector<ClipVertex> ClipPolygonAgainstPlane(const std::vector<ClipVertex>& poly,
    const float3& planePoint, const float3& planeNormal,
    std::vector<std::pair<float3, float3>>& cutSegments)
{
    std::vector<ClipVertex> out;
    if (poly.empty())
        return out;
    out.reserve(poly.size() + 2);
    std::vector<float3> newCutPoints;
    newCutPoints.reserve(poly.size());
    for (size_t i = 0; i < poly.size(); ++i)
    {
        const ClipVertex& cur = poly[i];
        const ClipVertex& next = poly[(i + 1) % poly.size()];
        const float d0 = dot(cur.pos - planePoint, planeNormal);
        const float d1 = dot(next.pos - planePoint, planeNormal);
        const bool in0 = d0 <= 1e-6f;
        const bool in1 = d1 <= 1e-6f;
        if (in0)
            out.push_back(cur);
        if (in0 != in1)
        {
            const float denom = d0 - d1;
            const float t = std::abs(denom) > 1e-8f ? std::clamp(d0 / denom, 0.f, 1.f) : 0.5f;
            ClipVertex hit = LerpClipVertex(cur, next, t, true);
            out.push_back(hit);
            newCutPoints.push_back(hit.pos);
        }
    }
    if (newCutPoints.size() == 2)
        cutSegments.push_back({ newCutPoints[0], newCutPoints[1] });
    return out;
}
    }

    std::vector<FracturedPiece> FractureMesh(const MeshData& mesh, int pieceCount, uint32_t seed)
    {
        std::vector<FracturedPiece> result;
        if (mesh.positions.empty() || mesh.indices.size() < 3)
            return result;

        MeshData source = mesh;
        if (source.bounds.isempty())
            ComputeBounds(source);

        // Subdivide low-poly meshes (like 12-triangle cubes) into small triangles so chunks are tight and fast on GPU
        while (source.indices.size() / 3 < 384 && source.indices.size() / 3 > 0)
        {
            const bool srcUvs = source.uvs.size() == source.positions.size();
            const bool srcTangents = source.tangents.size() == source.positions.size();
            const size_t oldTriCount = source.indices.size() / 3;

            std::vector<uint32_t> triSlots(oldTriCount, 0);
            for (const MeshPart& part : source.parts)
                for (uint32_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount && i / 3 < oldTriCount; i += 3)
                    triSlots[i / 3] = part.slot;

            std::vector<std::vector<uint32_t>> newSlotIndices(std::max<size_t>(1, source.slots.size()));

            auto midVertex = [&](uint32_t a, uint32_t b) -> uint32_t {
                const uint32_t idx = uint32_t(source.positions.size());
                source.positions.push_back((source.positions[a] + source.positions[b]) * 0.5f);
                const float3 na = a < source.normals.size() ? source.normals[a] : float3(0.f, 1.f, 0.f);
                const float3 nb = b < source.normals.size() ? source.normals[b] : float3(0.f, 1.f, 0.f);
                const float3 nm = na + nb;
                source.normals.push_back(length(nm) > 1e-6f ? normalize(nm) : float3(0.f, 1.f, 0.f));
                if (srcUvs)
                    source.uvs.push_back((source.uvs[a] + source.uvs[b]) * 0.5f);
                if (srcTangents)
                    source.tangents.push_back((source.tangents[a] + source.tangents[b]) * 0.5f);
                return idx;
            };

            for (size_t t = 0; t < oldTriCount; ++t)
            {
                const uint32_t i0 = source.indices[t * 3 + 0];
                const uint32_t i1 = source.indices[t * 3 + 1];
                const uint32_t i2 = source.indices[t * 3 + 2];
                const uint32_t m01 = midVertex(i0, i1);
                const uint32_t m12 = midVertex(i1, i2);
                const uint32_t m20 = midVertex(i2, i0);
                const uint32_t s = triSlots[t] < newSlotIndices.size() ? triSlots[t] : 0u;
                newSlotIndices[s].insert(newSlotIndices[s].end(), {
                    i0, m01, m20,
                    m01, i1, m12,
                    m20, m12, i2,
                    m01, m12, m20
                });
            }

            source.indices.clear();
            source.parts.clear();
            for (size_t s = 0; s < newSlotIndices.size(); ++s)
            {
                if (newSlotIndices[s].empty())
                    continue;
                const uint32_t first = uint32_t(source.indices.size());
                source.indices.insert(source.indices.end(), newSlotIndices[s].begin(), newSlotIndices[s].end());
                source.parts.push_back({ first, uint32_t(newSlotIndices[s].size()), uint32_t(s) });
            }
        }

        const uint32_t triCount = uint32_t(source.indices.size() / 3);
        const int k = std::clamp(pieceCount, 2, int(std::min<uint32_t>(triCount, 64)));

        // Compute triangle centroids
        std::vector<float3> triCentroids(triCount);
        for (uint32_t t = 0; t < triCount; ++t)
        {
            const float3& a = source.positions[source.indices[t * 3 + 0]];
            const float3& b = source.positions[source.indices[t * 3 + 1]];
            const float3& c = source.positions[source.indices[t * 3 + 2]];
            triCentroids[t] = (a + b + c) * (1.f / 3.f);
        }

        // Deterministic K-Means++ initialization for compact 3D chunks (no thin strips)
        uint32_t rng = seed ? seed : 0x9e3779b9u;
        auto nextU32 = [&]() {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            return rng;
        };

        std::vector<float3> centers;
        centers.reserve(size_t(k));
        centers.push_back(triCentroids[nextU32() % triCount]);

        std::vector<float> minDist2(triCount, 1e30f);
        for (int c = 1; c < k; ++c)
        {
            double sum = 0.0;
            for (uint32_t t = 0; t < triCount; ++t)
            {
                const float3 d = triCentroids[t] - centers.back();
                const float d2 = dot(d, d);
                if (d2 < minDist2[t])
                    minDist2[t] = d2;
                sum += double(minDist2[t]);
            }
            if (sum <= 1e-12)
            {
                centers.push_back(triCentroids[nextU32() % triCount]);
                continue;
            }
            const double pick = (double(nextU32() & 0x00FFFFFFu) / double(0x01000000u)) * sum;
            double acc = 0.0;
            uint32_t chosen = 0;
            for (uint32_t t = 0; t < triCount; ++t)
            {
                acc += double(minDist2[t]);
                if (acc >= pick)
                {
                    chosen = t;
                    break;
                }
            }
            centers.push_back(triCentroids[chosen]);
        }

        std::vector<int> triCluster(triCount, 0);
        for (int iter = 0; iter < 8; ++iter)
        {
            bool changed = false;
            for (uint32_t t = 0; t < triCount; ++t)
            {
                int best = 0;
                float bestD2 = 1e30f;
                for (int c = 0; c < k; ++c)
                {
                    const float3 d = triCentroids[t] - centers[size_t(c)];
                    const float d2 = dot(d, d);
                    if (d2 < bestD2)
                    {
                        bestD2 = d2;
                        best = c;
                    }
                }
                if (triCluster[t] != best)
                {
                    triCluster[t] = best;
                    changed = true;
                }
            }
            if (!changed && iter > 0)
                break;

            std::vector<float3> newCenters(size_t(k), float3(0.f));
            std::vector<uint32_t> counts(size_t(k), 0);
            for (uint32_t t = 0; t < triCount; ++t)
            {
                const int c = triCluster[t];
                newCenters[size_t(c)] += triCentroids[t];
                counts[size_t(c)] += 1;
            }
            for (int c = 0; c < k; ++c)
                if (counts[size_t(c)] > 0)
                    centers[size_t(c)] = newCenters[size_t(c)] / float(counts[size_t(c)]);
        }

        std::vector<uint32_t> triSlot(triCount, 0);
        for (const MeshPart& part : source.parts)
            for (uint32_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount && i / 3 < triCount; i += 3)
                triSlot[i / 3] = part.slot;

        const bool hasUvs = source.uvs.size() == source.positions.size();
        const bool hasTangents = source.tangents.size() == source.positions.size();
        const std::vector<SlotMaterial> baseSlots = source.slots.empty()
            ? std::vector<SlotMaterial>{ SlotMaterial{ "Default" } } : source.slots;

        const float3 modelExtent = max(source.bounds.m_maxs - source.bounds.m_mins, float3(1e-3f));
        const float shellThickness = std::clamp(length(modelExtent) * 0.015f, 0.005f, 0.04f);

        auto posKey = [](const float3& p) -> uint64_t {
            const int64_t ix = int64_t(std::llround(double(p.x) * 10000.0));
            const int64_t iy = int64_t(std::llround(double(p.y) * 10000.0));
            const int64_t iz = int64_t(std::llround(double(p.z) * 10000.0));
            uint64_t h = uint64_t(ix) * 73856093ull ^ uint64_t(iy) * 19349663ull ^ uint64_t(iz) * 83492791ull;
            return h;
        };

        for (int c = 0; c < k; ++c)
        {
            MeshData piece;
            piece.slots = baseSlots;
            std::vector<std::vector<uint32_t>> slotIndices(piece.slots.size());
            std::vector<uint32_t> remap(source.positions.size(), UINT32_MAX);

            auto copyVertex = [&](uint32_t vi) -> uint32_t {
                if (remap[vi] == UINT32_MAX)
                {
                    remap[vi] = uint32_t(piece.positions.size());
                    piece.positions.push_back(source.positions[vi]);
                    piece.normals.push_back(vi < source.normals.size() ? source.normals[vi] : float3(0.f, 1.f, 0.f));
                    if (hasUvs)
                        piece.uvs.push_back(source.uvs[vi]);
                    if (hasTangents)
                        piece.tangents.push_back(source.tangents[vi]);
                }
                return remap[vi];
            };

            struct DirEdge
            {
                uint32_t ia, ib;
                uint64_t ka, kb;
            };
            std::vector<DirEdge> edges;

            for (uint32_t t = 0; t < triCount; ++t)
            {
                if (triCluster[t] != c)
                    continue;
                const uint32_t s = triSlot[t] < slotIndices.size() ? triSlot[t] : 0u;
                const uint32_t i0 = copyVertex(source.indices[t * 3 + 0]);
                const uint32_t i1 = copyVertex(source.indices[t * 3 + 1]);
                const uint32_t i2 = copyVertex(source.indices[t * 3 + 2]);
                slotIndices[s].insert(slotIndices[s].end(), { i0, i1, i2 });

                const uint64_t k0 = posKey(piece.positions[i0]);
                const uint64_t k1 = posKey(piece.positions[i1]);
                const uint64_t k2 = posKey(piece.positions[i2]);
                edges.push_back({ i0, i1, k0, k1 });
                edges.push_back({ i1, i2, k1, k2 });
                edges.push_back({ i2, i0, k2, k0 });
            }

            const uint32_t outerVertCount = uint32_t(piece.positions.size());
            if (outerVertCount < 3)
                continue;

            // Create clean thin inner wall (no spikes to centroid)
            for (uint32_t v = 0; v < outerVertCount; ++v)
            {
                const float3 n = piece.normals[v];
                piece.positions.push_back(piece.positions[v] - n * shellThickness);
                piece.normals.push_back(-n);
                if (hasUvs) piece.uvs.push_back(piece.uvs[v]);
                if (hasTangents) piece.tangents.push_back(piece.tangents[v]);
            }

            for (size_t s = 0; s != slotIndices.size(); ++s)
            {
                const size_t outerCount = slotIndices[s].size();
                for (size_t i = 0; i + 2 < outerCount; i += 3)
                {
                    const uint32_t b0 = slotIndices[s][i + 0] + outerVertCount;
                    const uint32_t b1 = slotIndices[s][i + 1] + outerVertCount;
                    const uint32_t b2 = slotIndices[s][i + 2] + outerVertCount;
                    slotIndices[s].insert(slotIndices[s].end(), { b0, b2, b1 });
                }
            }

            // O(N) hash lookup for twin edges (replaces O(N^2) nested loop)
            std::unordered_map<uint64_t, uint32_t> edgeCounts;
            edgeCounts.reserve(edges.size() * 2);
            for (const DirEdge& e : edges)
            {
                const uint64_t dirHash = e.ka * 1099511628211ull ^ e.kb;
                edgeCounts[dirHash] += 1;
            }

            for (const DirEdge& e : edges)
            {
                const uint64_t twinHash = e.kb * 1099511628211ull ^ e.ka;
                if (edgeCounts.find(twinHash) != edgeCounts.end())
                    continue;

                const uint32_t oa = e.ia;
                const uint32_t ob = e.ib;
                const uint32_t ia = oa + outerVertCount;
                const uint32_t ib = ob + outerVertCount;
                slotIndices[0].insert(slotIndices[0].end(), { oa, ia, ib, oa, ib, ob });
            }

            for (size_t s = 0; s != slotIndices.size(); ++s)
            {
                if (slotIndices[s].empty())
                    continue;
                const uint32_t first = uint32_t(piece.indices.size());
                piece.indices.insert(piece.indices.end(), slotIndices[s].begin(), slotIndices[s].end());
                piece.parts.push_back({ first, uint32_t(slotIndices[s].size()), uint32_t(s) });
            }

            if (piece.indices.size() < 3)
                continue;

            float3 centroid = float3(0.f);
            for (const float3& p : piece.positions)
                centroid += p;
            centroid /= float(piece.positions.size());
            for (float3& p : piece.positions)
                p -= centroid;
            ComputeBounds(piece);

            result.push_back({ std::move(piece), centroid });
        }

        return result;
    }
}
