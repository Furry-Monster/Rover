#pragma once

#include "modules/serialization/model_data.h"

#include <string>

namespace rover
{
    class GltfImporter
    {
    public:
        // Reads glTF/GLB and dependencies through FileAccess. On failure, output
        // is unchanged and error identifies the unsupported or invalid input.
        [[nodiscard]] static bool load(const std::string& path,
                                       ModelData&         output,
                                       std::string&       error,
                                       const std::string& asset_root = {});
    };
} // namespace rover
