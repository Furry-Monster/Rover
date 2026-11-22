#include "modules/serialization/gltf_importer.h"

#include "core/os/file_access.h"
#include "modules/serialization/image_decoder.h"

#include <cgltf.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <unordered_map>

namespace rover
{
    namespace
    {
        struct FileContext
        {
            std::string              root;
            std::vector<std::string> dependencies;
        };

        bool inside_root(const std::string& path, const std::string& root)
        {
            if (root.empty())
            {
                return true;
            }
            const auto candidate = std::filesystem::path(path).lexically_normal();
            const auto base      = std::filesystem::path(root).lexically_normal();
            if (base == ".")
            {
                return !candidate.is_absolute() && !candidate.empty() && *candidate.begin() != "..";
            }
            const auto relative = candidate.lexically_relative(base);
            return !relative.empty() && *relative.begin() != "..";
        }

        cgltf_result read_file(const cgltf_memory_options*,
                               const cgltf_file_options* options,
                               const char*               path,
                               cgltf_size*               size,
                               void**                    data)
        {
            auto& context = *static_cast<FileContext*>(options->user_data);
            if (!inside_root(path, context.root))
            {
                return cgltf_result_io_error;
            }
            auto file = FileAccess::create();
            if (!file || !file->open(path, FileMode::Read))
            {
                return cgltf_result_file_not_found;
            }
            const auto length    = file->length();
            const auto requested = *size ? *size : length;
            if (requested == 0 || requested > length || requested > std::numeric_limits<usize>::max())
            {
                return cgltf_result_data_too_short;
            }
            auto* bytes = std::malloc(static_cast<usize>(requested));
            if (!bytes)
            {
                return cgltf_result_out_of_memory;
            }
            if (file->read(bytes, static_cast<usize>(requested)) != requested)
            {
                std::free(bytes);
                return cgltf_result_io_error;
            }
            *size = static_cast<cgltf_size>(requested);
            *data = bytes;
            context.dependencies.push_back(std::filesystem::path(path).lexically_normal().generic_string());
            return cgltf_result_success;
        }

        void release_file(const cgltf_memory_options*, const cgltf_file_options*, void* data, cgltf_size)
        {
            std::free(data);
        }

        // Check ranges with division/subtraction before cgltf_validate, whose
        // accessor count/stride arithmetic can overflow on malformed input.
        bool valid_storage(const cgltf_data& data)
        {
            for (usize i = 0; i < data.buffer_views_count; ++i)
            {
                const auto& view = data.buffer_views[i];
                if (!view.buffer || !view.buffer->data || view.has_meshopt_compression ||
                    view.offset > view.buffer->size || view.size > view.buffer->size - view.offset)
                {
                    return false;
                }
            }
            for (usize i = 0; i < data.accessors_count; ++i)
            {
                const auto& a         = data.accessors[i];
                const auto  element   = cgltf_calc_size(a.type, a.component_type);
                const auto  component = cgltf_component_size(a.component_type);
                if (!a.count || a.is_sparse || !element || !component || !a.buffer_view || a.stride < element ||
                    a.offset > a.buffer_view->size || element > a.buffer_view->size - a.offset ||
                    a.stride % component || (a.offset + a.buffer_view->offset) % component ||
                    a.count - 1 > (a.buffer_view->size - a.offset - element) / a.stride)
                {
                    return false;
                }
            }
            return true;
        }

        const cgltf_accessor* attribute(const cgltf_primitive& p, cgltf_attribute_type type, int index = 0)
        {
            for (usize i = 0; i < p.attributes_count; ++i)
            {
                if (p.attributes[i].type == type && p.attributes[i].index == index)
                {
                    return p.attributes[i].data;
                }
            }
            return nullptr;
        }

        bool read_floats(const cgltf_accessor* accessor, usize index, float* value, usize count)
        {
            if (!cgltf_accessor_read_float(accessor, index, value, count))
            {
                return false;
            }
            for (usize i = 0; i < count; ++i)
            {
                if (!std::isfinite(value[i]))
                {
                    return false;
                }
            }
            return true;
        }

        Filter filter(cgltf_filter_type value)
        {
            return value == cgltf_filter_type_nearest || value == cgltf_filter_type_nearest_mipmap_nearest ||
                           value == cgltf_filter_type_nearest_mipmap_linear
                       ? Filter::Nearest
                       : Filter::Linear;
        }

        SamplerAddressMode wrap(cgltf_wrap_mode value)
        {
            if (value == cgltf_wrap_mode_clamp_to_edge)
            {
                return SamplerAddressMode::ClampToEdge;
            }
            if (value == cgltf_wrap_mode_mirrored_repeat)
            {
                return SamplerAddressMode::MirroredRepeat;
            }
            return SamplerAddressMode::Repeat;
        }

        bool read_image(const cgltf_image&   image,
                        const std::string&   path,
                        const cgltf_options& options,
                        TextureData&         output,
                        std::string&         error)
        {
            if (image.buffer_view)
            {
                return decode_color_image(
                    {cgltf_buffer_view_data(image.buffer_view), image.buffer_view->size}, output, error);
            }
            if (!image.uri)
            {
                error = "image has no payload";
                return false;
            }
            std::string uri(image.uri);
            if (uri.starts_with("data:"))
            {
                const auto marker = uri.find(";base64,");
                if (marker == std::string::npos)
                {
                    error = "image data URI must use base64";
                    return false;
                }
                const auto encoded = uri.substr(marker + 8);
                if (encoded.size() < 4 || encoded.size() % 4)
                {
                    error = "invalid image base64 length";
                    return false;
                }
                usize size = encoded.size() / 4 * 3;
                if (!encoded.empty() && encoded.back() == '=')
                {
                    --size;
                }
                if (encoded.size() > 1 && encoded[encoded.size() - 2] == '=')
                {
                    --size;
                }
                void* decoded = nullptr;
                if (!size ||
                    cgltf_load_buffer_base64(&options, size, encoded.c_str(), &decoded) != cgltf_result_success)
                {
                    error = "invalid image data URI";
                    return false;
                }
                std::unique_ptr<void, decltype(&std::free)> owned(decoded, &std::free);
                return decode_color_image({static_cast<const u8*>(decoded), size}, output, error);
            }
            const auto decoded_size = cgltf_decode_uri(uri.data());
            if (std::strlen(uri.c_str()) != decoded_size)
            {
                error = "image URI contains NUL";
                return false;
            }
            uri.resize(std::strlen(uri.c_str()));
            if (uri.find(":") != std::string::npos || std::filesystem::path(uri).is_absolute())
            {
                error = "image URI must be a relative file";
                return false;
            }
            const auto image_path = (std::filesystem::path(path).parent_path() / uri).lexically_normal().string();
            void*      bytes      = nullptr;
            cgltf_size size       = 0;
            if (read_file(nullptr, &options.file, image_path.c_str(), &size, &bytes) != cgltf_result_success)
            {
                error = "cannot read image: " + image_path;
                return false;
            }
            std::unique_ptr<void, decltype(&std::free)> owned(bytes, &std::free);
            return decode_color_image({static_cast<const u8*>(bytes), size}, output, error);
        }

        bool read_geometry(const cgltf_primitive& primitive, MeshData& mesh, std::string& error)
        {
            const auto* positions = attribute(primitive, cgltf_attribute_type_position);
            const auto* normals   = attribute(primitive, cgltf_attribute_type_normal);
            const auto* material  = primitive.material;
            const auto* texture   = material ? &material->pbr_metallic_roughness.base_color_texture : nullptr;
            const auto* uv = attribute(primitive, cgltf_attribute_type_texcoord, texture ? texture->texcoord : 0);
            if (primitive.type != cgltf_primitive_type_triangles || primitive.targets_count ||
                primitive.has_draco_mesh_compression || !positions || positions->type != cgltf_type_vec3 ||
                positions->component_type != cgltf_component_type_r_32f ||
                positions->count > std::numeric_limits<u32>::max() || (normals && normals->type != cgltf_type_vec3) ||
                (uv && uv->type != cgltf_type_vec2) || (texture && texture->texture && !uv) ||
                attribute(primitive, cgltf_attribute_type_color))
            {
                error = "unsupported geometry: triangles, POSITION/NORMAL/UV and no morphs/vertex colors required";
                return false;
            }
            mesh.vertices.resize(positions->count);
            for (usize i = 0; i < positions->count; ++i)
            {
                float p[3]{}, n[3]{}, t[2]{};
                if (!read_floats(positions, i, p, 3) || (normals && !read_floats(normals, i, n, 3)) ||
                    (uv && !read_floats(uv, i, t, 2)))
                {
                    error = "invalid or non-finite vertex attribute";
                    return false;
                }
                mesh.vertices[i] = {{p[0], p[1], p[2]}, {n[0], n[1], n[2]}, {t[0], t[1]}};
            }
            const auto count = primitive.indices ? primitive.indices->count : positions->count;
            if (!count || count % 3 || count > std::numeric_limits<u32>::max())
            {
                error = "triangle index count must be a positive multiple of 3";
                return false;
            }
            mesh.indices.resize(count);
            for (usize i = 0; i < count; ++i)
            {
                const auto index = primitive.indices ? cgltf_accessor_read_index(primitive.indices, i) : i;
                if (index >= positions->count)
                {
                    error = "index outside vertex buffer";
                    return false;
                }
                mesh.indices[i] = static_cast<u32>(index);
            }
            if (!normals)
            {
                for (usize i = 0; i < count; i += 3)
                {
                    auto&      a = mesh.vertices[mesh.indices[i]];
                    auto&      b = mesh.vertices[mesh.indices[i + 1]];
                    auto&      c = mesh.vertices[mesh.indices[i + 2]];
                    const auto n = (b.position - a.position).cross(c.position - a.position);
                    a.normal += n;
                    b.normal += n;
                    c.normal += n;
                }
                for (auto& vertex : mesh.vertices)
                {
                    vertex.normal = vertex.normal.normalized();
                }
            }
            return true;
        }
    } // namespace

    bool GltfImporter::load(const std::string& path,
                            ModelData&         output,
                            std::string&       error,
                            const std::string& asset_root)
    {
        auto fail = [&](const std::string& message) {
            error = path + ": " + message;
            return false;
        };
        FileContext   context{asset_root, {}};
        cgltf_options options{};
        options.file    = {read_file, release_file, &context};
        cgltf_data* raw = nullptr;
        if (cgltf_parse_file(&options, path.c_str(), &raw) != cgltf_result_success)
        {
            return fail("cannot parse glTF/GLB");
        }
        std::unique_ptr<cgltf_data, decltype(&cgltf_free)> data(raw, &cgltf_free);
        if (data->skins_count || data->animations_count)
        {
            return fail("skinning and animation are not supported yet");
        }
        if (data->extensions_required_count)
        {
            return fail(std::string("unsupported required extension: ") + data->extensions_required[0]);
        }
        if (cgltf_load_buffers(&options, data.get(), path.c_str()) != cgltf_result_success)
        {
            return fail("cannot load model buffers");
        }
        if (!valid_storage(*data))
        {
            return fail("invalid buffer/accessor bounds or unsupported sparse/compressed storage");
        }
        if (cgltf_validate(data.get()) != cgltf_result_success)
        {
            return fail("invalid glTF structure or indices");
        }

        ModelData                                       candidate;
        std::unordered_map<const cgltf_primitive*, u32> geometry;
        std::unordered_map<const cgltf_image*, u32>     images;
        std::unordered_map<const cgltf_material*, u32>  materials;
        auto                                            get_material = [&](const cgltf_material* source, u32& index) {
            if (auto it = materials.find(source); it != materials.end())
            {
                index = it->second;
                return true;
            }
            ModelMaterial material;
            if (source)
            {
                if (source->alpha_mode != cgltf_alpha_mode_opaque || source->unlit ||
                    source->has_pbr_specular_glossiness || source->has_transmission || source->has_volume)
                {
                    return fail("only opaque metallic-roughness base-color materials are supported");
                }
                const auto& pbr = source->pbr_metallic_roughness;
                for (int c = 0; c < 4; ++c)
                {
                    if (!std::isfinite(pbr.base_color_factor[c]) || pbr.base_color_factor[c] < 0 ||
                        pbr.base_color_factor[c] > 1)
                    {
                        return fail("invalid base color factor");
                    }
                    material.base_color[c] = pbr.base_color_factor[c];
                }
                material.double_sided = source->double_sided;
                if (const auto* texture = pbr.base_color_texture.texture)
                {
                    if (pbr.base_color_texture.has_transform || !texture->image || texture->has_basisu ||
                        texture->has_webp)
                    {
                        return fail("unsupported base-color texture or transform");
                    }
                    if (texture->sampler)
                    {
                        material.sampler.min_filter = filter(texture->sampler->min_filter);
                        material.sampler.mag_filter = filter(texture->sampler->mag_filter);
                        material.sampler.address_u  = wrap(texture->sampler->wrap_s);
                        material.sampler.address_v  = wrap(texture->sampler->wrap_t);
                    }
                    auto [it, added] = images.try_emplace(texture->image, static_cast<u32>(candidate.images.size()));
                    if (added)
                    {
                        TextureData image;
                        if (!read_image(*texture->image, path, options, image, error))
                        {
                            return fail(error);
                        }
                        candidate.images.push_back(std::move(image));
                    }
                    material.image = it->second;
                }
            }
            index = static_cast<u32>(candidate.materials.size());
            materials.emplace(source, index);
            candidate.materials.push_back(material);
            return true;
        };

        // Iterative scene walk avoids recursion depth limits on imported trees.
        std::vector<const cgltf_node*> pending;
        if (data->scene)
        {
            pending.assign(data->scene->nodes, data->scene->nodes + data->scene->nodes_count);
        }
        else if (data->scenes_count)
        {
            pending.assign(data->scenes[0].nodes, data->scenes[0].nodes + data->scenes[0].nodes_count);
        }
        else
        {
            for (usize i = 0; i < data->nodes_count; ++i)
            {
                if (!data->nodes[i].parent)
                {
                    pending.push_back(&data->nodes[i]);
                }
            }
        }
        std::reverse(pending.begin(), pending.end());
        std::vector<bool> visited(data->nodes_count);
        while (!pending.empty())
        {
            const auto* node = pending.back();
            pending.pop_back();
            const auto node_index = static_cast<usize>(node - data->nodes);
            if (visited[node_index])
            {
                return fail("node is referenced more than once");
            }
            visited[node_index] = true;
            for (usize i = node->children_count; i > 0; --i)
            {
                pending.push_back(node->children[i - 1]);
            }
            if (node->has_mesh_gpu_instancing)
            {
                return fail("GPU instancing extension is not supported");
            }
            if (!node->mesh)
            {
                continue;
            }
            float transform[16];
            cgltf_node_transform_world(node, transform);
            Mat4 world;
            for (int col = 0; col < 4; ++col)
            {
                for (int row = 0; row < 4; ++row)
                {
                    if (!std::isfinite(transform[col * 4 + row]))
                    {
                        return fail("non-finite node transform");
                    }
                    world(col, row) = transform[col * 4 + row];
                }
            }
            const auto determinant = world.determinant();
            if (!std::isfinite(determinant) || determinant == 0)
            {
                return fail("singular or overflowing node transform");
            }
            for (usize p = 0; p < node->mesh->primitives_count; ++p)
            {
                const auto* primitive = &node->mesh->primitives[p];
                u32         material  = 0;
                if (!get_material(primitive->material, material))
                {
                    return false;
                }
                auto [it, added] = geometry.try_emplace(primitive, static_cast<u32>(candidate.geometry.size()));
                if (added)
                {
                    MeshData mesh;
                    if (!read_geometry(*primitive, mesh, error))
                    {
                        return fail(error);
                    }
                    candidate.geometry.push_back(std::move(mesh));
                }
                candidate.surfaces.push_back({it->second, material, world});
            }
        }
        if (candidate.surfaces.empty())
        {
            return fail("scene contains no mesh surfaces");
        }
        std::sort(context.dependencies.begin(), context.dependencies.end());
        context.dependencies.erase(std::unique(context.dependencies.begin(), context.dependencies.end()),
                                   context.dependencies.end());
        candidate.dependencies = std::move(context.dependencies);
        output                 = std::move(candidate);
        error.clear();
        return true;
    }
} // namespace rover
