#pragma once

#include "core/graphics/graphics_types.h"
#include "core/math/mat4.h"
#include "core/math/vector4.h"

#include <string>
#include <vector>

namespace rover
{

    // GPU handles are borrowed runtime data. Only the stable mesh_asset path is
    // serialized; the resource owner must outlive every draw using these handles.
    struct MeshSurface
    {
        BufferHandle vertex_buffer = INVALID_HANDLE;
        BufferHandle index_buffer  = INVALID_HANDLE;
        u32          vertex_count  = 0;
        u32          index_count   = 0;
        IndexType    index_type    = IndexType::Uint32;

        // Optional sampled texture + sampler for the basic Phase 2 forward pass.
        TextureHandle albedo_texture = INVALID_HANDLE;
        SamplerHandle albedo_sampler = INVALID_HANDLE;

        u32     albedo_width  = 0;
        u32     albedo_height = 0;
        Vector4 base_color{0.85f, 0.65f, 0.4f, 1.0f};
        Mat4    local_transform{};
        bool    double_sided = false;
    };

    struct MeshComponent : MeshSurface
    {
        std::string mesh_asset; // e.g. builtin://meshes/cube
        // Imported model draws borrow buffers/images owned by MeshAssetCache.
        // Empty for a single procedural mesh, which uses the inherited fields.
        std::vector<MeshSurface> surfaces;
    };

} // namespace rover
