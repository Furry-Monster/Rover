#pragma once

#include "core/typedefs.h"

#include <functional>
#include <string>

namespace rover
{
    class SceneDocument;
    class EditorCamera;
    class ViewportInput;

    class EditorGui
    {
    public:
        EditorGui();
        ~EditorGui();
        EditorGui(const EditorGui&)            = delete;
        EditorGui& operator=(const EditorGui&) = delete;
        // Image provider receives drawable pixels, returns a backend texture ID.
        void draw(SceneDocument&                      document,
                  EditorCamera&                       camera,
                  ViewportInput&                      input,
                  const std::function<u64(u32, u32)>& image);

        void request_close() { close_requested_ = true; }

        [[nodiscard]] bool should_exit() const { return exit_; }

        [[nodiscard]] u32 viewport_width() const { return width_; }

        [[nodiscard]] u32 viewport_height() const { return height_; }

    private:
        void        scene_tree(SceneDocument& document);
        void        inspector(SceneDocument& document, EditorCamera& camera);
        void        focus_selected(SceneDocument& document, EditorCamera& camera);
        void        save(SceneDocument& document);
        std::string status_;
        u32         width_ = 640, height_ = 480;
        bool        layout_ = true, close_requested_ = false, exit_ = false;
    };
} // namespace rover
