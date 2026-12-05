#pragma once

#include "core/graphics/graphics_types.h"
#include "services/graphics/render_resource.h"

#include <memory>

namespace rover
{
    class GraphicsDevice;
    class Window;
    class EventPump;
    class FrameGraph;

    // Concrete SDL/Vulkan integration belongs to the composition root.
    class EditorGuiBackend
    {
    public:
        EditorGuiBackend(GraphicsDevice& device, Window& window, EventPump& pump);
        ~EditorGuiBackend();
        EditorGuiBackend(const EditorGuiBackend&)                      = delete;
        EditorGuiBackend&           operator=(const EditorGuiBackend&) = delete;
        bool                        initialize();
        bool                        new_frame();
        u64                         viewport_image(u32 width, u32 height);
        [[nodiscard]] TextureHandle viewport_texture() const;
        void                        add_pass(FrameGraph& graph, RenderResourceId scene);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
} // namespace rover
