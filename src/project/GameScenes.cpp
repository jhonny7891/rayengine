// RayEngine - the game's scenes, by name.
// Copyright (c) 2026 RayEngine contributors.

#include "project/GameScenes.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace ray
{
    namespace
    {
        std::string Lower(std::string_view text)
        {
            std::string out(text);
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return out;
        }

        std::string WithoutExtension(std::string_view path)
        {
            constexpr std::string_view extension = ".scene";
            if (path.size() >= extension.size() && Lower(path.substr(path.size() - extension.size())) == extension)
                path.remove_suffix(extension.size());
            return std::string(path);
        }

        // The scenes in play: the listed ones in their order, or all of them.
std::vector<SceneFile> InPlay(const std::vector<Guid>& listed, const std::vector<SceneFile>& all)
{
    if (listed.empty())
        return all;
    std::vector<SceneFile> out;
    out.reserve(listed.size());
    for (const Guid& guid : listed)
    {
        auto it = std::find_if(all.begin(), all.end(), [&guid](const SceneFile& scene) {
            return scene.guid == guid;
        });
        if (it != all.end())
        {
            out.push_back(*it);
        }
    }
    return out;
}
    }

    std::string SceneNameOf(std::string_view path)
    {
        const size_t slash = path.find_last_of('/');
        return WithoutExtension(slash == std::string_view::npos ? path : path.substr(slash + 1));
    }

std::string FindGameScene(std::string_view name, const std::vector<Guid>& listed, const std::vector<SceneFile>& all, std::string& error)
{
    std::string wanted = Lower(WithoutExtension(name));
    std::replace(wanted.begin(), wanted.end(), '\\', '/');
    if (wanted.empty())
    {
        error = "no scene named (an empty name)";
        return {};
    }
    const std::vector<SceneFile> scenes = InPlay(listed, all);
    for (const SceneFile& scene : scenes)
    {
        std::string lowerSceneName = Lower(SceneNameOf(scene.path));
        std::string lowerScenePath = Lower(WithoutExtension(scene.path));
        if (lowerSceneName == wanted || lowerScenePath == wanted)
            return scene.path;
    }
    // Not among them: say whether it's in the project but not in the game.
    for (const SceneFile& scene : all)
    {
        std::string lowerSceneName = Lower(SceneNameOf(scene.path));
        std::string lowerScenePath = Lower(WithoutExtension(scene.path));
        if (lowerSceneName == wanted || lowerScenePath == wanted)
        {
            error = "Assets/" + scene.path + " isn't one of the game's scenes: add it in File > Build Settings";
            return {};
        }
    }
    error = "there's no scene called \"" + std::string(name) + "\" in the project";
    return {};
}

    std::string FirstGameScene(const std::vector<Guid>& listed, const std::vector<SceneFile>& all)
    {
        return listed.empty() ? std::string() : [&] {
            const std::vector<SceneFile> scenes = InPlay(listed, all);
            return scenes.empty() ? std::string() : scenes.front().path;
        }();
    }

std::string FindGameSceneById(const Guid& scene, const std::vector<Guid>& listed, const std::vector<SceneFile>& all, std::string& error)
{
    for (const SceneFile& file : InPlay(listed, all))
    {
        if (file.guid == scene)
            return file.path;
    }
    for (const SceneFile& file : all)
    {
        if (file.guid == scene)
        {
            error = "Assets/" + file.path + " isn't one of the game's scenes: add it in File > Build Settings";
            return {};
        }
    }
    error = "the scene chosen (" + scene.ToString() + ") isn't in the project any more";
    return {};
}

    std::vector<std::string> SharedSceneNames(const std::vector<Guid>& listed, const std::vector<SceneFile>& all)
    {
        std::set<std::string> seen, shared;
        for (const SceneFile& scene : InPlay(listed, all))
            if (!seen.insert(Lower(SceneNameOf(scene.path))).second)
                shared.insert(SceneNameOf(scene.path));
        return { shared.begin(), shared.end() };
    }
}
