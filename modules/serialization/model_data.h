#pragma once

#include "core/graphics/graphics_desc.h"
#include "core/math/mat4.h"
#include "core/math/vector4.h"
#include "modules/serialization/mesh_data.h"
#include "modules/serialization/texture_data.h"

#include <limits>
#include <string>
#include <vector>

namespace rover
{
    constexpr u32 NO_MODEL_IMAGE = std::numeric_limits<u32>::max();

    struct ModelMaterial
    {
        Vector4     base_color{1, 1, 1, 1};
        u32         image = NO_MODEL_IMAGE;
        SamplerDesc sampler{Filter::Linear,
                            Filter::Linear,
                            SamplerAddressMode::Repeat,
                            SamplerAddressMode::Repeat,
                            SamplerAddressMode::Repeat};
        bool        double_sided = false;
    };

    struct ModelSurface
    {
        u32  geometry = 0;
        u32  material = 0;
        Mat4 transform{};
    };

    struct ModelData
    {
        std::vector<MeshData>      geometry;
        std::vector<ModelMaterial> materials;
        std::vector<TextureData>   images;
        std::vector<ModelSurface>  surfaces;
        std::vector<std::string>   dependencies;
    };
} // namespace rover
