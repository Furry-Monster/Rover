#include "modules/serialization/mesh_asset_cache.h"

#include "core/log/log.h"
#include "modules/scene/world.h"
#include "modules/serialization/asset_registry.h"
#include "modules/serialization/gltf_importer.h"
#include "modules/serialization/mesh_uploader.h"
#include "modules/serialization/primitive_meshes.h"
#include "modules/serialization/texture_uploader.h"

#include <filesystem>

namespace rover
{
    struct MeshAssetCache::Entry
    {
        explicit Entry(GraphicsDevice& graphics) : device(graphics) {}

        GraphicsDevice&                device;
        MeshComponent                  component;
        std::vector<MeshComponent>     geometry;
        std::vector<TextureGpuHandles> images;
        std::vector<SamplerHandle>     samplers;

        ~Entry()
        {
            for (auto sampler : samplers)
            {
                device.destroy_sampler(sampler);
            }
            for (auto& image : images)
            {
                TextureUploader::destroy(device, image);
            }
            for (auto& mesh : geometry)
            {
                MeshUploader::destroy_buffers(device, mesh);
            }
        }
    };

    MeshAssetCache::MeshAssetCache(GraphicsDevice& device, AssetPaths paths) : device_(device), paths_(std::move(paths))
    {}

    MeshAssetCache::~MeshAssetCache()
    {
        clear();
    }

    bool MeshAssetCache::resolve(World& world)
    {
        auto view = world.view<MeshComponent>();
        for (auto entity : view)
        {
            std::string path;
            if (!paths_.normalize(world.get_component<MeshComponent>(entity)->mesh_asset, path))
            {
                ROVER_LOG_ERROR("MeshAssetCache: invalid mesh asset path");
                return false;
            }
            if (meshes_.contains(path))
            {
                continue;
            }
            auto candidate                  = std::make_unique<Entry>(device_);
            candidate->component.mesh_asset = path;
            if (path.starts_with("builtin://"))
            {
                MeshData data;
                if (path == "builtin://meshes/cube")
                {
                    data = make_cube();
                }
                else if (path == "builtin://meshes/quad")
                {
                    data = make_quad();
                }
                else if (path == "builtin://meshes/sphere")
                {
                    data = make_sphere();
                }
                else
                {
                    ROVER_LOG_ERROR("MeshAssetCache: unsupported builtin mesh '{}'", path);
                    return false;
                }
                auto mesh = MeshUploader::upload(device_, data, path.c_str());
                if (!mesh.vertex_buffer)
                {
                    return false;
                }
                static_cast<MeshSurface&>(candidate->component) = mesh;
                candidate->geometry.push_back(std::move(mesh));
            }
            else
            {
                std::string native, error;
                if (!paths_.resolve(path, native))
                {
                    return false;
                }
                ModelData   model;
                const auto& root = path.starts_with("engine://") ? paths_.engine_root : paths_.project_root;
                if (!GltfImporter::load(native, model, error, root))
                {
                    ROVER_LOG_ERROR("MeshAssetCache: {}", error);
                    return false;
                }
                for (const auto& data : model.geometry)
                {
                    auto mesh = MeshUploader::upload(device_, data, path.c_str());
                    if (!mesh.vertex_buffer)
                    {
                        return false;
                    }
                    candidate->geometry.push_back(std::move(mesh));
                }
                for (const auto& data : model.images)
                {
                    const auto image = TextureUploader::upload(device_, data, path.c_str());
                    if (!image.texture)
                    {
                        return false;
                    }
                    candidate->images.push_back(image);
                }
                std::vector<SamplerHandle> material_samplers(model.materials.size(), INVALID_HANDLE);
                const SamplerDesc          standard{Filter::Linear,
                                                    Filter::Linear,
                                                    SamplerAddressMode::Repeat,
                                                    SamplerAddressMode::Repeat,
                                                    SamplerAddressMode::Repeat};
                for (usize m = 0; m < model.materials.size(); ++m)
                {
                    const auto& material = model.materials[m];
                    if (material.image == NO_MODEL_IMAGE)
                    {
                        continue;
                    }
                    const auto& sampler = material.sampler;
                    if (sampler.min_filter == standard.min_filter && sampler.mag_filter == standard.mag_filter &&
                        sampler.address_u == standard.address_u && sampler.address_v == standard.address_v)
                    {
                        material_samplers[m] = candidate->images[material.image].sampler;
                    }
                    else
                    {
                        const auto handle = device_.create_sampler(sampler);
                        if (!handle)
                        {
                            return false;
                        }
                        candidate->samplers.push_back(handle);
                        material_samplers[m] = handle;
                    }
                }
                for (const auto& source : model.surfaces)
                {
                    MeshSurface surface     = candidate->geometry[source.geometry];
                    surface.local_transform = source.transform;
                    const auto& material    = model.materials[source.material];
                    surface.base_color      = material.base_color;
                    surface.double_sided    = material.double_sided;
                    if (material.image != NO_MODEL_IMAGE)
                    {
                        surface.albedo_texture = candidate->images[material.image].texture;
                        surface.albedo_sampler = material_samplers[source.material];
                        surface.albedo_width   = model.images[material.image].width;
                        surface.albedo_height  = model.images[material.image].height;
                    }
                    candidate->component.surfaces.push_back(surface);
                }
                static_cast<MeshSurface&>(candidate->component) = candidate->component.surfaces.front();
                std::vector<std::string> dependencies;
                auto&                    registry = AssetRegistry::get();
                for (usize image = 0; image < model.images.size(); ++image)
                {
                    auto uri = path + "#image/" + std::to_string(image);
                    if (!registry.register_asset(AssetKind::Texture, uri, native))
                    {
                        return false;
                    }
                    dependencies.push_back(std::move(uri));
                }
                for (const auto& dependency : model.dependencies)
                {
                    if (std::filesystem::path(dependency) != std::filesystem::path(native).lexically_normal())
                    {
                        dependencies.push_back(dependency);
                    }
                }
                if (!registry.register_asset(AssetKind::Mesh, path, native, std::move(dependencies)))
                {
                    return false;
                }
                ROVER_LOG_INFO("Loaded model '{}': {} geometries, {} surfaces, {} textures",
                               path,
                               model.geometry.size(),
                               model.surfaces.size(),
                               model.images.size());
            }
            meshes_.emplace(path, std::move(candidate));
        }
        // Resolve every asset before committing any borrowed handles to the World.
        for (auto entity : view)
        {
            auto&       mesh = *world.get_component<MeshComponent>(entity);
            std::string path;
            (void)paths_.normalize(mesh.mesh_asset, path);
            mesh = meshes_.at(path)->component;
        }
        return true;
    }

    void MeshAssetCache::clear()
    {
        if (meshes_.empty())
        {
            return;
        }
        device_.wait_idle();
        meshes_.clear();
    }
} // namespace rover
