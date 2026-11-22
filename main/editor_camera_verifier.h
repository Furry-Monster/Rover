#pragma once

#include "core/event/event_bus.h"
#include "core/math/mat4.h"
#include "core/variant/variant.h"
#include "editor/viewport/editor_camera.h"

#include <vector>

namespace rover
{
    class World;

    // Deterministic integration replay, isolated from desktop input/capture.
    class EditorCameraVerifier
    {
    public:
        EditorCameraVerifier(EventBus& events, World& world);
        void before_update(u32 frame);
        void after_update(u32 frame);
        bool verify_frame(u32 frame, const EditorCamera& camera, f32 aspect, const std::vector<u8>& pixels);
        bool finish(World& world) const;

    private:
        void            key(KeyCode key, bool pressed, u32 modifiers = 0);
        void            button(MouseButton button, bool pressed);
        EventBus&       events_;
        Variant         scene_before_;
        Mat4            first_view_, first_projection_, previous_view_, previous_projection_;
        std::vector<u8> first_pixels_, previous_pixels_;
        u32             changed_readbacks_ = 0;
        u32             verified_frames_   = 0;
    };
} // namespace rover
