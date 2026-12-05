#include "main/mesh_demo.h"

#ifdef ROVER_EDITOR_BUILD
    #include "editor/gui/editor_gui.h"
    #include "editor/gui/scene_document.h"
    #include "editor/viewport/editor_camera.h"
    #include "editor/viewport/viewport_input.h"
    #include "main/editor_camera_verifier.h"
    #include "main/editor_gui_backend.h"
    #include "platform/linux/linux_platform.h"
#endif

#include "core/log/log.h"
#include "core/math/mat4.h"
#include "core/math/quat.h"
#include "core/math/vector3.h"
#include "core/math/vector4.h"
#include "core/os/dir_access.h"
#include "core/os/file_access.h"
#include "modules/scene/components/camera_component.h"
#include "modules/scene/components/light_component.h"
#include "modules/scene/components/mesh_component.h"
#include "modules/scene/components/name_component.h"
#include "modules/scene/components/transform_component.h"
#include "modules/scene/scene_tree.h"
#include "modules/scene/world.h"
#include "modules/serialization/asset_registry.h"
#include "modules/serialization/mesh_asset_cache.h"
#include "modules/serialization/mesh_data.h"
#include "modules/serialization/scene_serializer.h"
#include "modules/serialization/texture_uploader.h"
#include "platform/linux/event_pump.h"
#include "platform/linux/time_source.h"
#include "platform/linux/window.h"
#include "services/graphics/frame_graph.h"
#include "services/graphics/graphics_service.h"
#include "services/graphics/post_process_pipeline.h"
#include "shaders/mesh_frag.spv.h"
#include "shaders/mesh_vert.spv.h"
#include "shaders/post_process_vert.spv.h"
#include "shaders/present_frag.spv.h"
#include "shaders/tone_map_frag.spv.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

namespace rover
{

    namespace
    {

        // ---------------------------------------------------------------------------
        // CPU-side push constant matching the layout in mesh.slang. Keep the
        // alignment / order in sync with the shader.
        // ---------------------------------------------------------------------------
        struct MeshPushConstants
        {
            Mat4    world;
            Vector4 light_dir;
            Vector4 light_color;
            Vector4 albedo;
        };

        static_assert(sizeof(MeshPushConstants) == 64 + 16 * 3, "MeshPushConstants must be 112 bytes");

        // CPU-side camera UBO matching mesh.slang set 0 binding 0.
        struct CameraUbo
        {
            Mat4 view;
            Mat4 projection;
        };

        struct DemoResources
        {
            explicit DemoResources(GraphicsDevice& graphics) : device(graphics), post(graphics) {}

            DemoResources(const DemoResources&)                                                                = delete;
            DemoResources&                                                     operator=(const DemoResources&) = delete;
            GraphicsDevice&                                                    device;
            PostProcessPipeline                                                post;
            ShaderHandle                                                       mesh_vs         = INVALID_HANDLE;
            ShaderHandle                                                       mesh_fs         = INVALID_HANDLE;
            BindGroupLayoutHandle                                              bgl             = INVALID_HANDLE;
            BindGroupLayoutHandle                                              material_bgl    = INVALID_HANDLE;
            PipelineLayoutHandle                                               pipeline_layout = INVALID_HANDLE;
            std::array<PipelineHandle, 4>                                      pipelines{};
            TextureGpuHandles                                                  white;
            std::map<std::pair<TextureHandle, SamplerHandle>, BindGroupHandle> material_groups;

            BindGroupHandle material_group(const MeshSurface& surface) const
            {
                return material_groups.at({surface.albedo_texture ? surface.albedo_texture : white.texture,
                                           surface.albedo_sampler ? surface.albedo_sampler : white.sampler});
            }

            ~DemoResources()
            {
                device.wait_idle();
                for (const auto& [key, group] : material_groups)
                {
                    device.destroy_bind_group(group);
                }
                for (auto pipeline : pipelines)
                {
                    if (pipeline)
                    {
                        device.destroy_pipeline(pipeline);
                    }
                }
                post.shutdown(); // Releases cached camera/image bindings before layouts.
                if (pipeline_layout)
                {
                    device.destroy_pipeline_layout(pipeline_layout);
                }
                if (bgl)
                {
                    device.destroy_bind_group_layout(bgl);
                }
                if (material_bgl)
                {
                    device.destroy_bind_group_layout(material_bgl);
                }
                TextureUploader::destroy(device, white);
                if (mesh_fs)
                {
                    device.destroy_shader(mesh_fs);
                }
                if (mesh_vs)
                {
                    device.destroy_shader(mesh_vs);
                }
            }
        };

        template <usize N>
        ShaderDesc shader_desc(ShaderStage stage, const std::uint32_t (&code)[N])
        {
            return {stage, reinterpret_cast<const u8*>(code), sizeof(code), "main"};
        }

        bool create_static_resources(GraphicsDevice& device, DemoResources& d, const MeshDemoOptions& options)
        {
            if (!d.post.initialize(shader_desc(ShaderStage::Vertex, post_process_vert_spv),
                                   shader_desc(ShaderStage::Fragment, tone_map_frag_spv),
                                   shader_desc(ShaderStage::Fragment, present_frag_spv),
                                   options.verify_rendering || !options.capture_path.empty()))
            {
                return false;
            }
            d.mesh_vs = device.create_shader(shader_desc(ShaderStage::Vertex, mesh_vert_spv));
            d.mesh_fs = device.create_shader(shader_desc(ShaderStage::Fragment, mesh_frag_spv));
            BindGroupLayoutDesc layout{};
            layout.entries = {{0, BindingType::UniformBuffer, ShaderStage::Vertex}};
            d.bgl          = device.create_bind_group_layout(layout);
            layout.entries = {{0, BindingType::SampledTexture, ShaderStage::Fragment},
                              {1, BindingType::Sampler, ShaderStage::Fragment}};
            d.material_bgl = device.create_bind_group_layout(layout);
            d.white        = TextureUploader::upload(device, make_solid_rgba(1, 1, 255, 255, 255));
            if (!d.mesh_vs || !d.mesh_fs || !d.bgl || !d.material_bgl || !d.white.texture)
            {
                return false;
            }
            PipelineLayoutDesc pipeline_layout{};
            pipeline_layout.bind_group_layouts = {d.bgl, d.material_bgl};
            pipeline_layout.push_constants     = {
                {ShaderStage::Vertex | ShaderStage::Fragment, 0, sizeof(MeshPushConstants)}};
            d.pipeline_layout = device.create_pipeline_layout(pipeline_layout);
            if (!d.pipeline_layout)
            {
                return false;
            }
            GraphicsPipelineDesc gp{};
            gp.vertex_shader      = d.mesh_vs;
            gp.fragment_shader    = d.mesh_fs;
            gp.render_pass        = d.post.scene_render_pass();
            gp.pipeline_layout    = d.pipeline_layout;
            gp.cull_mode          = CullMode::Back;
            gp.front_face         = FrontFace::CounterClockwise;
            gp.depth_test_enable  = true;
            gp.depth_write_enable = true;
            gp.depth_compare_op   = CompareOp::Less;
            VertexBinding vertex{};
            vertex.binding    = 0;
            vertex.stride     = sizeof(MeshVertex);
            vertex.attributes = {
                {0, Format::R32G32B32_SFLOAT, 0}, {1, Format::R32G32B32_SFLOAT, 12}, {2, Format::R32G32_SFLOAT, 24}};
            gp.vertex_bindings = {vertex};
            for (usize i = 0; i < d.pipelines.size(); ++i)
            {
                gp.cull_mode   = i >= 2 ? CullMode::None : CullMode::Back;
                gp.front_face  = (i & 1) ? FrontFace::Clockwise : FrontFace::CounterClockwise;
                d.pipelines[i] = device.create_graphics_pipeline(gp);
                if (!d.pipelines[i])
                {
                    return false;
                }
            }
            return true;
        }

        template <typename Fn>
        void each_surface(World& world, Fn&& fn)
        {
            world.each<TransformComponent, MeshComponent>([&](auto entity, TransformComponent&, MeshComponent& mesh) {
                if (mesh.surfaces.empty())
                {
                    fn(entity, static_cast<const MeshSurface&>(mesh));
                }
                else
                {
                    for (const auto& surface : mesh.surfaces)
                    {
                        fn(entity, surface);
                    }
                }
            });
        }

        bool prepare_materials(GraphicsDevice& device, DemoResources& demo, World& world)
        {
            bool ready = true;
            each_surface(world, [&](auto, const MeshSurface& surface) {
                const auto texture = surface.albedo_texture ? surface.albedo_texture : demo.white.texture;
                const auto sampler = surface.albedo_sampler ? surface.albedo_sampler : demo.white.sampler;
                const auto key     = std::make_pair(texture, sampler);
                if (demo.material_groups.contains(key))
                {
                    return;
                }
                BindGroupDesc desc{};
                desc.layout = demo.material_bgl;
                BindGroupEntry image{};
                image.binding = 0;
                image.type    = BindingType::SampledTexture;
                image.texture = texture;
                BindGroupEntry sampling{};
                sampling.binding = 1;
                sampling.type    = BindingType::Sampler;
                sampling.sampler = sampler;
                desc.entries     = {image, sampling};
                const auto group = device.create_bind_group(desc);
                if (!group)
                {
                    ready = false;
                }
                else
                {
                    demo.material_groups.emplace(key, group);
                }
            });
            return ready;
        }

        bool verify_pixels(const std::vector<u8>& pixels, const MeshDemoOptions& options)
        {
            const f32 background[3] = {0.05f, 0.07f, 0.10f};
            int       expected[3]{};
            for (usize c = 0; c < 3; ++c)
            {
                const f32 exposed = background[c] * options.exposure;
                const f32 mapped  = options.tone_mapping ? exposed / (1.0f + exposed) : std::min(exposed, 1.0f);
                expected[c]       = static_cast<int>(std::lround(mapped * 255.0f));
            }
            usize background_pixels = 0;
            usize geometry_pixels   = 0;
            f64   sum               = 0.0;
            for (usize i = 0; i < pixels.size(); i += 4)
            {
                bool background_match = true;
                for (usize c = 0; c < 3; ++c)
                {
                    background_match &= std::abs(static_cast<int>(pixels[i + c]) - expected[c]) <= 2;
                    sum += pixels[i + c];
                }
                if (pixels[i + 3] != 255)
                {
                    ROVER_LOG_ERROR("Scene readback: invalid output alpha");
                    return false;
                }
                if (background_match)
                {
                    ++background_pixels;
                }
                else
                {
                    ++geometry_pixels;
                }
            }
            if (background_pixels == 0 || geometry_pixels == 0)
            {
                ROVER_LOG_ERROR("Scene readback requires visible geometry and background: background={}, geometry={}",
                                background_pixels,
                                geometry_pixels);
                return false;
            }
            ROVER_LOG_INFO(
                "Scene readback verified: background={}, geometry={}, mean_rgb={:.3f}, exposure={}, tone_map={}",
                background_pixels,
                geometry_pixels,
                sum / static_cast<f64>(pixels.size() / 4 * 3),
                options.exposure,
                options.tone_mapping);
            return true;
        }

        bool save_ppm(const std::string& path, u32 width, u32 height, const std::vector<u8>& pixels)
        {
            auto file = FileAccess::create();
            if (!file || !file->open(path, FileMode::Write))
            {
                return false;
            }
            const auto      header = "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
            std::vector<u8> rgb;
            rgb.reserve(pixels.size() / 4 * 3);
            for (usize i = 0; i < pixels.size(); i += 4)
            {
                rgb.insert(rgb.end(), {pixels[i], pixels[i + 1], pixels[i + 2]});
            }
            if (!file->write_all_text(header) || file->write(rgb.data(), rgb.size()) != rgb.size())
            {
                return false;
            }
            ROVER_LOG_INFO("Captured post-process output to '{}' ({}x{})", path, width, height);
            return true;
        }

        // Build a default Phase 2 scene: 1 camera + 1 directional light + 1 cube.
        void build_default_scene(World& world)
        {
            world.clear();

            auto camera = world.create_entity();
            world.add_component<NameComponent>(camera, "MainCamera");
            auto& cam_x         = world.add_component<TransformComponent>(camera);
            cam_x.position      = Vector3{0.0f, 0.0f, 4.0f};
            auto& cam_c         = world.add_component<CameraComponent>(camera);
            cam_c.fov_y_radians = 1.0472f;
            cam_c.near_plane    = 0.1f;
            cam_c.far_plane     = 100.0f;
            cam_c.primary       = true;

            auto light = world.create_entity();
            world.add_component<NameComponent>(light, "Sun");
            auto& l     = world.add_component<LightComponent>(light);
            l.type      = LightType::Directional;
            l.color     = Vector3{1.0f, 0.95f, 0.9f};
            l.intensity = 1.0f;
            l.direction = Vector3{-0.4f, -1.0f, -0.3f}.normalized();

            auto mesh_e = world.create_entity();
            world.add_component<NameComponent>(mesh_e, "Cube");
            world.add_component<TransformComponent>(mesh_e);
            world.add_component<MeshComponent>(mesh_e).mesh_asset = "builtin://meshes/cube";
        }

    } // namespace

    int run_mesh_demo(GraphicsDevice&        device,
                      Window&                window,
                      EventPump&             pump,
                      TimeSource&            time,
                      const std::string&     scene_path,
                      u32                    frame_limit,
                      const MeshDemoOptions& options)
    {
        World world;
#ifdef ROVER_EDITOR_BUILD
        // Backends outlive the post-process pool's framebuffers and textures.
        std::unique_ptr<EditorGui>        gui;
        std::unique_ptr<EditorGuiBackend> gui_backend;
#endif
        MeshAssetCache meshes(device); // Outlives material bindings and the graph's pool.
        DemoResources  demo{device};
        if (!create_static_resources(device, demo, options))
        {
            ROVER_LOG_ERROR("Failed to create scene render resources");
            return 1;
        }
        auto directory = DirAccess::create();
        if (!directory)
        {
            ROVER_LOG_ERROR("Mesh demo requires a registered filesystem");
            return 1;
        }
        if (!directory->file_exists(scene_path))
        {
            World initial;
            build_default_scene(initial);
            if (!SceneSerializer::save_json(initial, scene_path))
            {
                return 1;
            }
        }
        auto& registry = AssetRegistry::get();
        if (!options.asset_registry_path.empty() && directory->file_exists(options.asset_registry_path) &&
            !registry.load(options.asset_registry_path))
        {
            ROVER_LOG_ERROR("Cannot load asset registry '{}'", options.asset_registry_path);
            return 1;
        }
        if (!SceneSerializer::load_json(scene_path, world) || !meshes.resolve(world))
        {
            ROVER_LOG_ERROR("Failed to load scene '{}'", scene_path);
            return 1;
        }
        ROVER_LOG_INFO("Loaded scene '{}' ({} entities)", scene_path, world.entity_count());
        if (!prepare_materials(device, demo, world))
        {
            return 1;
        }
        ROVER_LOG_INFO("Asset cache ready: {} unique assets", meshes.size());
        if (!options.asset_registry_path.empty() && !registry.save(options.asset_registry_path))
        {
            ROVER_LOG_ERROR("Cannot save asset registry '{}'", options.asset_registry_path);
            return 1;
        }
        auto& service = GraphicsService::get();
        service.bind_device(&device);

        struct ServiceBinding
        {
            GraphicsService& service;

            ~ServiceBinding()
            {
                service.frame_graph().reset();
                service.unbind_device();
            }
        } binding{service};

#ifdef ROVER_EDITOR_BUILD
        EventBus                              camera_test_events;
        std::unique_ptr<EditorCamera>         editor_camera;
        EditorMouseCapture                    mouse_capture(window);
        std::unique_ptr<EditorCameraVerifier> camera_verifier;
        std::unique_ptr<ViewportInput>        viewport_input;
        SceneDocument                         document(world, scene_path);
        if (options.editor_camera)
        {
            auto& events =
                (options.verify_camera || options.editor_gui) ? camera_test_events : LinuxPlatform::get().events();
            editor_camera = std::make_unique<EditorCamera>(events);
            if (!editor_camera->initialize_from_scene(world))
            {
                ROVER_LOG_ERROR("Cannot initialize editor camera from scene");
                return 1;
            }
            if (options.verify_camera)
            {
                camera_verifier = std::make_unique<EditorCameraVerifier>(events, world);
            }
            ROVER_LOG_INFO("Editor camera: Alt+LMB orbit, MMB pan, RMB+WASD/QE fly, Shift fast, wheel zoom, P "
                           "projection, Home reset, Esc release");
        }
        if (options.editor_gui)
        {
            gui         = std::make_unique<EditorGui>();
            gui_backend = std::make_unique<EditorGuiBackend>(device, window, pump);
            if (!gui_backend->initialize())
            {
                return 1;
            }
            viewport_input = std::make_unique<ViewportInput>(LinuxPlatform::get().events(), camera_test_events);
        }
#endif

        u32             rendered_frames = 0;
        u32             initial_width   = 0;
        u32             initial_height  = 0;
        std::vector<u8> last_pixels;
        while (!window.should_close() && (frame_limit == 0 || rendered_frames < frame_limit))
        {
            pump.poll();
            time.tick();
#ifdef ROVER_EDITOR_BUILD
            if (gui && window.should_close())
            {
                window.cancel_close();
                gui->request_close();
            }
#endif
            if (window.should_close())
            {
                break;
            }
            if (!device.begin_frame())
            {
                continue;
            }
#ifdef ROVER_EDITOR_BUILD
            if (gui)
            {
                if (!gui_backend->new_frame())
                {
                    device.end_frame();
                    device.present();
                    return 1;
                }
                gui->draw(document, *editor_camera, *viewport_input, [&](u32 w, u32 h) {
                    return gui_backend->viewport_image(w, h);
                });
                if (!gui_backend->viewport_texture() &&
                    !gui_backend->viewport_image(gui->viewport_width(), gui->viewport_height()))
                {
                    device.end_frame();
                    device.present();
                    return 1;
                }
            }
#endif
#ifdef ROVER_EDITOR_BUILD
            if (editor_camera)
            {
                u32 logical_width = 0, logical_height = 0;
                window.get_logical_size(logical_width, logical_height);
                if (!gui)
                {
                    editor_camera->set_viewport(logical_width, logical_height);
                }
                if (camera_verifier)
                {
                    camera_verifier->before_update(rendered_frames);
                }
                editor_camera->update(camera_verifier ? 1.0f / 60.0f : static_cast<f32>(time.delta_seconds()));
                if (camera_verifier)
                {
                    camera_verifier->after_update(rendered_frames);
                }
                else if (!mouse_capture.synchronize(editor_camera->wants_mouse_capture()))
                {
                    ROVER_LOG_WARN("Editor camera: cannot change relative mouse mode; navigation canceled");
                    editor_camera->cancel_navigation();
                }
            }
#endif
            u32 viewport_width = 0, viewport_height = 0;
#ifdef ROVER_EDITOR_BUILD
            if (gui)
            {
                viewport_width  = gui->viewport_width();
                viewport_height = gui->viewport_height();
            }
#endif
            if (!demo.post.prepare(viewport_width, viewport_height))
            {
                device.end_frame();
                device.present();
                ROVER_LOG_ERROR("Failed to prepare scene render targets or camera buffers");
                return 1;
            }
            const auto screen = device.get_swapchain_texture();
            const u32  width  = demo.post.width();
            const u32  height = demo.post.height();
            if (initial_width == 0)
            {
                initial_width  = width;
                initial_height = height;
            }
            const f32 aspect = static_cast<f32>(width) / static_cast<f32>(height);
            CameraUbo ubo{};
            ubo.view          = Mat4::identity();
            ubo.projection    = Mat4::perspective(1.0472f, aspect, 0.1f, 100.0f);
            bool found_camera = false;
            world.each<CameraComponent, TransformComponent>(
                [&](auto entity, const CameraComponent& component, TransformComponent&) {
                    if (component.primary && !found_camera)
                    {
                        found_camera                 = true;
                        auto viewport_camera         = component;
                        viewport_camera.aspect_ratio = aspect;
                        ubo.projection               = viewport_camera.projection_matrix();
                        ubo.view                     = SceneTree::world_matrix(world, entity).inverse();
                    }
                });
#ifdef ROVER_EDITOR_BUILD
            if (editor_camera)
            {
                ubo.view       = editor_camera->view_matrix();
                ubo.projection = editor_camera->projection_matrix(aspect);
            }
#endif
            Vector3 light_dir{0.0f, -1.0f, 0.0f};
            Vector3 light_color{1.0f, 1.0f, 1.0f};
            f32     light_intensity = 1.0f;
            world.each<LightComponent>([&](auto, LightComponent& light) {
                if (light.type == LightType::Directional)
                {
                    light_dir       = light.direction;
                    light_color     = light.color;
                    light_intensity = light.intensity;
                }
            });
            auto& graph = service.frame_graph();
            graph.reset();
            const auto camera_id =
                graph.create_buffer("camera", {sizeof(CameraUbo), BufferUsage::Uniform, MemoryUsage::CpuToGpu});
            RenderBinding camera_binding{};
            camera_binding.entry.binding     = 0;
            camera_binding.entry.type        = BindingType::UniformBuffer;
            camera_binding.entry.buffer_size = sizeof(CameraUbo);
            camera_binding.resource          = camera_id;
            const auto camera_group          = graph.create_bind_group(demo.bgl, {camera_binding});
            std::unordered_map<BufferHandle, RenderResourceId>  mesh_resources;
            std::unordered_map<TextureHandle, RenderResourceId> sampled_images;
            const bool                                          added = demo.post.add_passes(
                graph,
                screen,
                [&](PassBuilder& builder) {
                    builder.read(camera_id, ResourceAccess::UniformRead);
                    auto read_mesh_buffer = [&](BufferHandle buffer, ResourceAccess access) {
                        if (!buffer)
                        {
                            return;
                        }
                        auto [it, inserted] = mesh_resources.try_emplace(buffer, INVALID_RESOURCE_ID);
                        if (inserted)
                        {
                            it->second = graph.import_buffer("mesh", buffer);
                        }
                        builder.read(it->second, access);
                    };
                    each_surface(world, [&](auto, const MeshSurface& mesh) {
                        read_mesh_buffer(mesh.vertex_buffer, ResourceAccess::VertexRead);
                        read_mesh_buffer(mesh.index_buffer, ResourceAccess::IndexRead);
                        const auto texture  = mesh.albedo_texture ? mesh.albedo_texture : demo.white.texture;
                        auto [it, inserted] = sampled_images.try_emplace(texture, INVALID_RESOURCE_ID);
                        if (inserted)
                        {
                            it->second = graph.import_texture("albedo",
                                                              texture,
                                                              Format::R8G8B8A8_SRGB,
                                                              mesh.albedo_texture ? mesh.albedo_width : 1,
                                                              mesh.albedo_texture ? mesh.albedo_height : 1);
                        }
                        builder.read(it->second, ResourceAccess::ShaderRead);
                    });
                },
                [&](PassExecuteContext& ctx) {
                    ctx.device.cmd_set_viewport(ctx.cmd,
                                                {0.0f, 0.0f, static_cast<f32>(width), static_cast<f32>(height)});
                    ctx.device.cmd_set_scissor(ctx.cmd, {0, 0, width, height});
                    each_surface(world, [&](auto entity, const MeshSurface& mesh) {
                        if (!mesh.vertex_buffer)
                        {
                            return;
                        }
                        MeshPushConstants pc{};
                        pc.world             = SceneTree::world_matrix(world, entity) * mesh.local_transform;
                        const usize pipeline = (mesh.double_sided ? 2 : 0) + (pc.world.determinant() < 0 ? 1 : 0);
                        ctx.device.cmd_bind_pipeline(ctx.cmd, demo.pipelines[pipeline]);
                        ctx.device.cmd_bind_group(ctx.cmd, 0, ctx.graph.bind_group(camera_group));
                        ctx.device.cmd_bind_group(ctx.cmd, 1, demo.material_group(mesh));
                        pc.light_dir   = {light_dir.x(), light_dir.y(), light_dir.z(), 0.0f};
                        pc.light_color = {light_color.x() * light_intensity,
                                          light_color.y() * light_intensity,
                                          light_color.z() * light_intensity,
                                          0.15f};
                        pc.albedo      = mesh.base_color;
                        ctx.device.cmd_push_constants(ctx.cmd,
                                                      demo.pipeline_layout,
                                                      ShaderStage::Vertex | ShaderStage::Fragment,
                                                      &pc,
                                                      sizeof(pc));
                        ctx.device.cmd_bind_vertex_buffer(ctx.cmd, mesh.vertex_buffer, 0, 0);
                        if (mesh.index_buffer)
                        {
                            ctx.device.cmd_bind_index_buffer(ctx.cmd, mesh.index_buffer, mesh.index_type, 0);
                            ctx.device.cmd_draw_indexed(ctx.cmd, mesh.index_count, 1, 0, 0, 0);
                        }
                        else
                        {
                            ctx.device.cmd_draw(ctx.cmd, mesh.vertex_count, 1, 0, 0);
                        }
                    });
                },
                {options.exposure, options.tone_mapping}
#ifdef ROVER_EDITOR_BUILD
                ,
                gui_backend ? gui_backend->viewport_texture() : INVALID_HANDLE
#endif
            );
#ifdef ROVER_EDITOR_BUILD
            if (added && gui_backend)
            {
                gui_backend->add_pass(graph, demo.post.output_resource());
            }
#endif
            const bool ready = added && graph.compile() && demo.post.prepare_resources(graph);
            if (ready)
            {
                device.update_buffer(graph.resource(camera_id).buffer, &ubo, sizeof(ubo));
            }
            const bool recorded = ready && graph.execute(device);
            device.end_frame();
            device.present();
            if (!recorded)
            {
                return 1;
            }
            if (demo.post.readback_enabled())
            {
                if (!demo.post.read_pixels(screen, last_pixels))
                {
                    return 1;
                }
                if (options.verify_rendering && !verify_pixels(last_pixels, options))
                {
                    return 1;
                }
#ifdef ROVER_EDITOR_BUILD
                if (camera_verifier &&
                    !camera_verifier->verify_frame(rendered_frames, *editor_camera, aspect, last_pixels))
                {
                    return 1;
                }
#endif
            }
            ++rendered_frames;
#ifdef ROVER_EDITOR_BUILD
            if (gui && gui->should_exit())
            {
                break;
            }
#endif
            if (options.resize_test && rendered_frames == 2)
            {
                const u32 next_width  = initial_width == 960 ? 1120 : 960;
                const u32 next_height = initial_height == 540 ? 630 : 540;
                if (!window.resize(next_width, next_height))
                {
                    return 1;
                }
            }
        }
#ifdef ROVER_EDITOR_BUILD
        if (camera_verifier && !camera_verifier->finish(world))
        {
            return 1;
        }
#endif
        if (options.resize_test && (demo.post.generation() < 2 ||
                                    (demo.post.width() == initial_width && demo.post.height() == initial_height)))
        {
            ROVER_LOG_ERROR("Resize verification failed: no updated render target extent");
            return 1;
        }
        if (!options.capture_path.empty() &&
            (last_pixels.empty() ||
             !save_ppm(options.capture_path, demo.post.width(), demo.post.height(), last_pixels)))
        {
            ROVER_LOG_ERROR("Could not save capture '{}'", options.capture_path);
            return 1;
        }
        ROVER_LOG_INFO(
            "Rendered {} frames from '{}' through HDR, tone mapping and presentation", rendered_frames, scene_path);
        return 0;
    }

} // namespace rover
