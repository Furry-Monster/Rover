#include "main/editor_gui_backend.h"

#include "core/log/log.h"
#include "drivers/vulkan/graphics_device_vulkan.h"
#include "platform/linux/event_pump.h"
#include "platform/linux/window.h"
#include "services/graphics/frame_graph.h"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <map>
#include <utility>
#include <vector>

namespace rover
{
    struct EditorGuiBackend::Impl
    {
        Impl(GraphicsDevice& graphics, Window& native_window, EventPump& events)
            : device(static_cast<GraphicsDeviceVulkan&>(graphics)), window(native_window), pump(events)
        {}

        GraphicsDeviceVulkan& device;
        Window&               window;
        EventPump&            pump;
        RenderPassHandle      pass    = INVALID_HANDLE;
        VkSampler             sampler = VK_NULL_HANDLE;

        struct Image
        {
            TextureHandle   texture    = INVALID_HANDLE;
            VkDescriptorSet descriptor = VK_NULL_HANDLE;
        };

        std::map<TextureHandle, Image> images;
        std::vector<TextureHandle>     screens;
        u32                            width = 0, height = 0, image_count = 0;
        Format                         format = Format::UNDEFINED;
        bool                           sdl = false, vulkan = false;

        void clear_images()
        {
            for (const auto& [screen, image] : images)
            {
                if (image.descriptor)
                {
                    ImGui_ImplVulkan_RemoveTexture(image.descriptor);
                }
                device.destroy_texture(image.texture);
            }
            images.clear();
        }

        bool renderer()
        {
            device.wait_idle();
            clear_images();
            if (vulkan)
            {
                ImGui_ImplVulkan_Shutdown();
                vulkan = false;
            }
            if (pass)
            {
                device.destroy_render_pass(pass);
                pass = INVALID_HANDLE;
            }
            format      = device.get_swapchain_format();
            image_count = device.get_swapchain_image_count();
            if (image_count < 2)
            {
                ROVER_LOG_ERROR("ImGui requires at least two swapchain images");
                return false;
            }
            RenderPassDesc      desc{};
            ColorAttachmentDesc color{};
            color.format = format;
            desc.color_attachments.push_back(color);
            pass = device.create_render_pass(desc);
            if (!pass)
            {
                return false;
            }
            if (!ImGui_ImplVulkan_LoadFunctions(
                    VK_API_VERSION_1_3,
                    [](const char* name, void* user) {
                        return vkGetInstanceProcAddr(static_cast<Impl*>(user)->device.native_instance(), name);
                    },
                    this))
            {
                ROVER_LOG_ERROR("Cannot load ImGui Vulkan functions");
                return false;
            }
            const auto&               native = device.native_device();
            ImGui_ImplVulkan_InitInfo info{};
            info.ApiVersion                  = VK_API_VERSION_1_3;
            info.Instance                    = device.native_instance();
            info.PhysicalDevice              = native.physical();
            info.Device                      = native.logical();
            info.QueueFamily                 = native.queue_families().graphics;
            info.Queue                       = native.graphics_queue();
            info.DescriptorPoolSize          = 128;
            info.MinImageCount               = 2;
            info.ImageCount                  = image_count;
            info.PipelineInfoMain.RenderPass = device.native_render_pass(pass);
            info.CheckVkResultFn             = [](VkResult result) {
                if (result != VK_SUCCESS)
                {
                    ROVER_LOG_ERROR("ImGui Vulkan error: {}", static_cast<int>(result));
                }
            };
            vulkan = ImGui_ImplVulkan_Init(&info);
            return vulkan;
        }

        ~Impl()
        {
            pump.set_native_observer({});
            device.wait_idle();
            clear_images();
            if (vulkan)
            {
                ImGui_ImplVulkan_Shutdown();
            }
            if (sdl)
            {
                ImGui_ImplSDL3_Shutdown();
            }
            if (sampler)
            {
                vkDestroySampler(device.native_device().logical(), sampler, nullptr);
            }
            if (pass)
            {
                device.destroy_render_pass(pass);
            }
        }
    };

    EditorGuiBackend::EditorGuiBackend(GraphicsDevice& device, Window& window, EventPump& pump)
        : impl_(std::make_unique<Impl>(device, window, pump))
    {}

    EditorGuiBackend::~EditorGuiBackend() = default;

    bool EditorGuiBackend::initialize()
    {
        auto& b = *impl_;
        b.sdl   = ImGui_ImplSDL3_InitForVulkan(b.window.native());
        if (!b.sdl || !b.renderer())
        {
            return false;
        }
        VkSamplerCreateInfo sampler{};
        sampler.sType     = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(b.device.native_device().logical(), &sampler, nullptr, &b.sampler) != VK_SUCCESS)
        {
            ROVER_LOG_ERROR("Cannot create editor viewport sampler");
            return false;
        }
        b.pump.set_native_observer([](const SDL_Event& event) { ImGui_ImplSDL3_ProcessEvent(&event); });
        ROVER_LOG_INFO("Editor GUI ready: Dock, Scene Tree, Inspector and Scene viewport");
        return true;
    }

    bool EditorGuiBackend::new_frame()
    {
        auto& b = *impl_;
        if ((b.format != b.device.get_swapchain_format() || b.image_count != b.device.get_swapchain_image_count()) &&
            !b.renderer())
        {
            return false;
        }
        std::vector<TextureHandle> screens;
        for (u32 i = 0; i < b.device.get_swapchain_image_count(); ++i)
        {
            screens.push_back(b.device.get_swapchain_texture_at(i));
        }
        if (screens != b.screens)
        {
            b.device.wait_idle();
            b.clear_images();
            b.screens = std::move(screens);
        }
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        return true;
    }

    u64 EditorGuiBackend::viewport_image(u32 width, u32 height)
    {
        auto& b = *impl_;
        if (width != b.width || height != b.height)
        {
            b.device.wait_idle();
            b.clear_images();
            b.width  = width;
            b.height = height;
            ROVER_LOG_INFO("Editor viewport: {}x{}", width, height);
        }
        const auto screen = b.device.get_swapchain_texture();
        auto       found  = b.images.find(screen);
        if (found == b.images.end())
        {
            TextureDesc desc{};
            desc.width         = width;
            desc.height        = height;
            desc.format        = Format::R8G8B8A8_UNORM;
            desc.usage         = TextureUsage::ColorAttachment | TextureUsage::Sampled | TextureUsage::TransferSrc;
            const auto texture = b.device.create_texture(desc);
            if (!texture)
            {
                return 0;
            }
            const VkDescriptorSet descriptor = ImGui_ImplVulkan_AddTexture(
                b.sampler, b.device.native_texture_view(texture), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            if (!descriptor)
            {
                b.device.destroy_texture(texture);
                return 0;
            }
            found = b.images.emplace(screen, Impl::Image{texture, descriptor}).first;
        }
        return reinterpret_cast<u64>(found->second.descriptor);
    }

    TextureHandle EditorGuiBackend::viewport_texture() const
    {
        const auto found = impl_->images.find(impl_->device.get_swapchain_texture());
        return found == impl_->images.end() ? INVALID_HANDLE : found->second.texture;
    }

    void EditorGuiBackend::add_pass(FrameGraph& graph, RenderResourceId scene)
    {
        auto& b = *impl_;
        ImGui::Render();
        const auto screen = graph.import_texture("editor.screen",
                                                 b.device.get_swapchain_texture(),
                                                 b.device.get_swapchain_format(),
                                                 b.device.get_swapchain_width(),
                                                 b.device.get_swapchain_height());
        const auto pass   = graph.add_pass(
            "editor.gui",
            [=](PassBuilder& builder) { builder.read(scene, ResourceAccess::ShaderRead); },
            [&b](PassExecuteContext& ctx) {
                ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), b.device.native_command_list(ctx.cmd));
            });
        graph.set_render_target(pass, b.pass, screen, {});
    }
} // namespace rover
