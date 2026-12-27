// RayEngine - material slot resolution.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MaterialResolve.h"

#include <json/json.h>

namespace ray
{
    ResolvedMaterial FromSlotMaterial(const SlotMaterial& slot)
    {
        ResolvedMaterial result;
        result.name = slot.name;
        result.values["BaseColor"] = MaterialValue::MakeColor(slot.baseColor);
        result.values["Roughness"] = MaterialValue::MakeFloat(slot.roughness);
        result.values["Metallic"] = MaterialValue::MakeFloat(slot.metallic);
        result.values["Emission"] = MaterialValue::MakeColor(slot.emissive);   // (already times its strength)
        return result;
    }

    namespace
    {
        // The textures a material's values point at, by path (left empty, with a warning, when the
        // GUID isn't a texture).
void FindTextures(const std::string& owner, const AssetDatabase& assets, ResolvedMaterial& result, std::vector<std::string>& warnings)
{
    for (auto& [name, value] : result.values)
    {
        if (value.type != ShaderPropertyType::Texture || value.texture.IsNull())
            continue;
        
        const AssetRecord* texture = assets.Find(value.texture);
        if (!texture || texture->type != AssetType::Texture)
        {
            std::string warning = owner + ": " + name + " " + (texture ? texture->path + " is not a texture" : "points at no asset (deleted?)") + "; left empty.";
            warnings.push_back(warning);
            value.texture = Guid();
            continue;
        }
        
        result.textures[name] = texture->path;
    }
}
    }

std::vector<ResolvedMaterial> ResolveMaterials(const std::string& meshPath, const MeshData& mesh,
    const MetaMaterials& assignments, const AssetDatabase& assets,
    const std::unordered_map<Guid, MaterialAsset>& materials, std::vector<std::string>& warnings)
{
    std::vector<ResolvedMaterial> resolved;
    for (const SlotMaterial& slot : mesh.slots)
    {
        ResolvedMaterial result = FromSlotMaterial(slot);   // the file's own colours unless a material asset says otherwise

        auto assigned = assignments.slots.find(slot.name);
        if (assigned == assignments.slots.end() || assigned->second.IsNull())
        {
            resolved.push_back(result);
            continue;
        }

        const Guid& guid = assigned->second;
        const AssetRecord* record = assets.Find(guid);
        if (!record)
        {
            warnings.push_back(meshPath + ", slot \"" + slot.name + "\": no asset has that GUID (deleted?); using the mesh file's colours.");
            resolved.push_back(result);
            continue;
        }

        if (record->type != AssetType::Material)
        {
            warnings.push_back(meshPath + ", slot \"" + slot.name + "\": " + record->path + " is not a material; using the mesh file's colours.");
            resolved.push_back(result);
            continue;
        }

        auto material = materials.find(guid);
        if (material == materials.end())
        {
            warnings.push_back(meshPath + ", slot \"" + slot.name + "\": " + record->path + " couldn't be read; using the mesh file's colours.");
            resolved.push_back(result);
            continue;
        }

        const MaterialAsset& asset = material->second;
        result = ResolvedMaterial();
        result.material = record->path;
        result.name = record->path;
        result.shader = asset.shader;
        result.surface = asset.surface;
        result.alphaClip = asset.alphaClip;
        result.copies = asset.copies;
        result.perInstance = asset.perInstance;
        result.ignoreSurfaceEffect = asset.ignoreSurfaceEffect;
        result.values = asset.values;
        FindTextures(record->path, assets, result, warnings);
        resolved.push_back(result);
    }
    return resolved;
}

    ResolvedMaterial ResolveShaderSettings(const std::string& owner, const Guid& shader, const Json::Value& settings,
        const AssetDatabase& assets, std::vector<std::string>& warnings)
    {
        ResolvedMaterial result;
        result.shader = shader;
        result.name = owner;
        std::string error;
        if (settings.isObject() && !ReadMaterialValues(settings, result.values, error))
            warnings.push_back(owner + ": its shader settings can't all be read (" + error + ").");
        FindTextures(owner, assets, result, warnings);
        return result;
    }
}
