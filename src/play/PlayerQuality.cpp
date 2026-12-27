// RayEngine - RayPlayer --quality's names.
// Copyright (c) 2026 RayEngine contributors.

#include "play/PlayerQuality.h"

namespace ray
{
bool ParseQualityResolution(const std::string& name, QualityResolution& out)
{
    if (name == "native") { out = QualityResolution::Native; return true; }
    if (name == "quality") { out = QualityResolution::Quality; return true; }
    if (name == "balanced") { out = QualityResolution::Balanced; return true; }
    if (name == "performance") { out = QualityResolution::Performance; return true; }
    return false;
}
}
