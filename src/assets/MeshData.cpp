// RayEngine - mesh data checks.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshData.h"

#include <cmath>

using namespace donut::math;

namespace ray
{
    static bool Finite(const float3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

    static std::string ValidateAnimation(const MeshData& mesh)
    {
        for (size_t b = 0; b < mesh.bones.size(); ++b)
            if (mesh.bones[b].parent >= int32_t(b) || mesh.bones[b].parent < -1)
                return "a bone's parent comes after it";
        if (!mesh.boneWeights.empty() || !mesh.boneIndices.empty())
        {
            if (mesh.boneWeights.size() != mesh.positions.size() || mesh.boneIndices.size() != mesh.positions.size())
                return "bone weight count doesn't match vertex count";
            for (const uint4& i : mesh.boneIndices)
                if (i.x >= mesh.bones.size() || i.y >= mesh.bones.size() || i.z >= mesh.bones.size() || i.w >= mesh.bones.size())
                    return "a vertex follows a bone that doesn't exist";
            for (const float4& w : mesh.boneWeights)
                if (!std::isfinite(w.x + w.y + w.z + w.w))
                    return "a bone weight is not a finite number";
        }
        for (const AnimationClip& clip : mesh.clips)
        {
            if (clip.frameCount == 0 || !(clip.frameRate > 0.f))
                return "animation " + clip.name + " has no frames";
            if (clip.frames.size() != size_t(clip.frameCount) * mesh.bones.size())
                return "animation " + clip.name + " doesn't have every bone's every frame";
        }
        return {};
    }

    std::string ValidateMesh(const MeshData& mesh)
    {
        if (std::string problem = ValidateAnimation(mesh); !problem.empty())
            return problem;
        if (mesh.positions.empty() && mesh.indices.empty() && !mesh.clips.empty())
            return {};   // (animations only)
        if (mesh.positions.empty() || mesh.indices.empty())
            return "it has no triangles";
        if (mesh.normals.size() != mesh.positions.size())
            return "normal count doesn't match vertex count";
        if (!mesh.uvs.empty() && mesh.uvs.size() != mesh.positions.size())
            return "texture coordinate count doesn't match vertex count";
        if (!mesh.tangents.empty() && mesh.tangents.size() != mesh.positions.size())
            return "tangent count doesn't match vertex count";
        if (mesh.indices.size() % 3 != 0)
            return "index count isn't a multiple of 3";
        for (uint32_t index : mesh.indices)
            if (index >= mesh.positions.size())
                return "an index points past the last vertex";
        for (const float3& p : mesh.positions)
            if (!Finite(p))
                return "a vertex position is not a finite number";
        for (const float3& n : mesh.normals)
            if (!Finite(n))
                return "a normal is not a finite number";
        if (!mesh.triangleObjects.empty())
        {
            if (mesh.triangleObjects.size() != mesh.TriangleCount())
                return "the objects' triangle count doesn't match the mesh's";
            for (uint32_t object : mesh.triangleObjects)
                if (object >= mesh.objects.size())
                    return "a triangle names an object past the last";
        }

        uint32_t expectedFirst = 0;
        for (const MeshPart& part : mesh.parts)
        {
            if (part.firstIndex != expectedFirst || part.indexCount == 0 || part.indexCount % 3 != 0)
                return "material parts don't cover the triangles in order";
            if (part.slot >= mesh.slots.size())
                return "a part uses a material slot that doesn't exist";
            expectedFirst += part.indexCount;
        }
        if (expectedFirst != mesh.indices.size())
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
            if (part.slot < slotDeforms.size() && slotDeforms[part.slot])
                for (uint32_t i = part.firstIndex; i < part.firstIndex + part.indexCount && i < mesh.indices.size(); ++i)
                {
                    const uint32_t v = mesh.indices[i];
                    if (v / 32 < mask.size())
                        mask[v / 32] |= 1u << (v % 32);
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
        // Only the slots it uses, in the file's order (2026-11-21: "in the actual blender file, each mesh
        // actually only has 1 material"); materials are assigned by slot name, so the numbers can change.
        std::vector<uint32_t> slotOf(mesh.slots.size(), UINT32_MAX);
        for (const MeshPart& part : mesh.parts)
            for (uint32_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount; i += 3)
                if (mesh.triangleObjects[i / 3] == object && part.slot < slotOf.size())
                    slotOf[part.slot] = 0;
        for (uint32_t s = 0; s < slotOf.size(); ++s)
            if (slotOf[s] == 0)
            {
                slotOf[s] = uint32_t(out.slots.size());
                out.slots.push_back(mesh.slots[s]);
            }
        const float3 origin = mesh.objects[object].origin;
        std::vector<uint32_t> remap(mesh.positions.size(), UINT32_MAX);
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
            for (uint32_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount; i += 3)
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

        const int count = std::clamp(pieceCount, 2, 64);
        const float3 bmin = source.bounds.m_mins;
        const float3 bmax = source.bounds.m_maxs;
        const float3 extent = max(bmax - bmin, float3(1e-3f));

        uint32_t rng = seed ? seed : 0x9e3779b9u;
        auto nextFloat = [&]() {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            return float(rng & 0x00FFFFFFu) / float(0x01000000u);
        };

        std::vector<float3> sites;
        sites.reserve(size_t(count));
        for (int i = 0; i < count; ++i)
        {
            const float rx = std::pow(nextFloat(), 0.85f + 0.3f * nextFloat());
            const float ry = std::pow(nextFloat(), 0.85f + 0.3f * nextFloat());
            const float rz = std::pow(nextFloat(), 0.85f + 0.3f * nextFloat());
            sites.push_back(bmin + float3(rx * extent.x, ry * extent.y, rz * extent.z));
        }

        const bool hasUvs = source.uvs.size() == source.positions.size();
        const bool hasTangents = source.tangents.size() == source.positions.size();

        for (int cell = 0; cell < count; ++cell)
        {
            MeshData piece;
            piece.slots = source.slots.empty() ? std::vector<SlotMaterial>{ SlotMaterial{ "Default" } } : source.slots;
            std::vector<std::vector<uint32_t>> slotIndices(piece.slots.size());
            std::vector<std::pair<float3, float3>> capSegments;

            auto addVertex = [&](const ClipVertex& v) -> uint32_t {
                const uint32_t idx = uint32_t(piece.positions.size());
                piece.positions.push_back(v.pos);
                piece.normals.push_back(v.normal);
                if (hasUvs)
                    piece.uvs.push_back(v.uv);
                if (hasTangents)
                    piece.tangents.push_back(v.tangent);
                return idx;
            };

            const std::vector<MeshPart> parts = source.parts.empty()
                ? std::vector<MeshPart>{ MeshPart{ 0, uint32_t(source.indices.size()), 0 } }
                : source.parts;

            for (const MeshPart& part : parts)
            {
                const uint32_t slot = part.slot < slotIndices.size() ? part.slot : 0u;
                for (uint32_t i = part.firstIndex; i + 2 < part.firstIndex + part.indexCount && i + 2 < source.indices.size(); i += 3)
                {
                    std::vector<ClipVertex> poly(3);
                    for (int k = 0; k < 3; ++k)
                    {
                        const uint32_t vi = source.indices[i + size_t(k)];
                        poly[size_t(k)].pos = source.positions[vi];
                        poly[size_t(k)].normal = vi < source.normals.size() ? source.normals[vi] : float3(0.f, 1.f, 0.f);
                        poly[size_t(k)].uv = hasUvs ? source.uvs[vi] : float2(0.f, 0.f);
                        poly[size_t(k)].tangent = hasTangents ? source.tangents[vi] : float4(1.f, 0.f, 0.f, 1.f);
                    }

                    for (int other = 0; other < count && !poly.empty(); ++other)
                    {
                        if (other == cell)
                            continue;
                        const float3 diff = sites[size_t(other)] - sites[size_t(cell)];
                        const float dist = length(diff);
                        if (dist < 1e-6f)
                            continue;
                        const float3 planeNormal = diff / dist;
                        const float3 planePoint = (sites[size_t(cell)] + sites[size_t(other)]) * 0.5f;
                        poly = ClipPolygonAgainstPlane(poly, planePoint, planeNormal, capSegments);
                    }

                    if (poly.size() < 3)
                        continue;

                    const uint32_t v0 = addVertex(poly[0]);
                    for (size_t k = 1; k + 1 < poly.size(); ++k)
                    {
                        const uint32_t v1 = addVertex(poly[k]);
                        const uint32_t v2 = addVertex(poly[k + 1]);
                        slotIndices[slot].insert(slotIndices[slot].end(), { v0, v1, v2 });
                    }
                }
            }

            if (!capSegments.empty() && !piece.positions.empty())
            {
                float3 capCenter = float3(0.f);
                for (const auto& seg : capSegments)
                    capCenter += (seg.first + seg.second) * 0.5f;
                capCenter /= float(capSegments.size());

                const uint32_t capSlot = 0;
                for (const auto& seg : capSegments)
                {
                    const float3 e1 = seg.first - capCenter;
                    const float3 e2 = seg.second - capCenter;
                    float3 n = cross(e1, e2);
                    const float nlen = length(n);
                    if (nlen < 1e-7f)
                        continue;
                    n /= nlen;
                    if (dot(n, capCenter - sites[size_t(cell)]) < 0.f)
                        n = -n;

                    ClipVertex vc{ capCenter, n, float2(0.5f, 0.5f), float4(1.f, 0.f, 0.f, 1.f), true };
                    ClipVertex va{ seg.first, n, float2(0.f, 0.f), float4(1.f, 0.f, 0.f, 1.f), true };
                    ClipVertex vb{ seg.second, n, float2(1.f, 0.f), float4(1.f, 0.f, 0.f, 1.f), true };
                    const uint32_t ic = addVertex(vc);
                    const uint32_t ia = addVertex(va);
                    const uint32_t ib = addVertex(vb);
                    if (dot(cross(seg.first - capCenter, seg.second - capCenter), n) >= 0.f)
                        slotIndices[capSlot].insert(slotIndices[capSlot].end(), { ic, ia, ib });
                    else
                        slotIndices[capSlot].insert(slotIndices[capSlot].end(), { ic, ib, ia });
                }
            }

            for (size_t s = 0; s < slotIndices.size(); ++s)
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
