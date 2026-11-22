#pragma once

#include "modules/scene/components/mesh_component.h"
#include "modules/serialization/asset_paths.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace rover
{

    class GraphicsDevice;
    class World;

    // Owns shared GPU geometry, images and samplers for builtins and glTF models.
    // The device must outlive the cache. World components only borrow its handles.
    class MeshAssetCache
    {
    public:
        explicit MeshAssetCache(GraphicsDevice& device, AssetPaths paths = {});
        ~MeshAssetCache();

        MeshAssetCache(const MeshAssetCache&)            = delete;
        MeshAssetCache& operator=(const MeshAssetCache&) = delete;

        // On failure no component is changed. Successfully uploaded assets remain
        // cached until clear/destruction, including uploads preceding a failure.
        bool resolve(World& world);

        // Waits for outstanding GPU work before releasing all owned buffers.
        // Borrowed component handles become invalid and must be resolved again.
        void clear();

        [[nodiscard]] usize size() const noexcept { return meshes_.size(); }

    private:
        struct Entry;
        GraphicsDevice&                                         device_;
        AssetPaths                                              paths_;
        std::unordered_map<std::string, std::unique_ptr<Entry>> meshes_;
    };

} // namespace rover
