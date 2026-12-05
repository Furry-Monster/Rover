#pragma once

#include "core/event/event_bus.h"
#include "core/input/input_events.h"
#include "core/math/mat4.h"
#include "core/math/vector3.h"

#include <array>
#include <vector>

namespace rover
{
    class World;
    class WindowSystem;

    struct EditorCameraLens
    {
        bool orthographic  = false;
        f32  fov_y_radians = 1.0472f;
        f32  near_plane    = 0.1f;
        f32  far_plane     = 1000.0f;
        f32  ortho_size    = 10.0f;
    };

    // Editor-only view state. Input is queued on EventBus and applied once per
    // frame, after the caller supplies the logical viewport extent.
    class EditorCamera
    {
    public:
        explicit EditorCamera(EventBus& events);
        ~EditorCamera();
        EditorCamera(const EditorCamera&)            = delete;
        EditorCamera& operator=(const EditorCamera&) = delete;

        bool initialize(const Mat4& camera_world, const EditorCameraLens& lens, f32 orbit_distance);
        bool initialize_from_scene(World& world);
        void set_viewport(u32 logical_width, u32 logical_height);
        void update(f32 delta_seconds);
        void cancel_navigation();
        void reset();
        bool focus(const Vector3& center, f32 radius);

        [[nodiscard]] Mat4 view_matrix() const;
        [[nodiscard]] Mat4 projection_matrix(f32 aspect) const;

        [[nodiscard]] Vector3 position() const { return state_.position; }

        [[nodiscard]] Vector3 forward() const { return state_.forward; }

        [[nodiscard]] Vector3 pivot() const { return state_.position + state_.forward * state_.distance; }

        [[nodiscard]] f32 orbit_distance() const { return state_.distance; }

        [[nodiscard]] const EditorCameraLens& lens() const { return state_.lens; }

        [[nodiscard]] bool wants_mouse_capture() const;

    private:
        struct State
        {
            Vector3          position{0, 0, 5};
            Vector3          forward{0, 0, -1};
            Vector3          right{1, 0, 0};
            Vector3          up{0, 1, 0};
            f32              distance = 5;
            EditorCameraLens lens;
        };
        enum class Action
        {
            Orbit,
            Look,
            Pan,
            Zoom,
            ToggleProjection
        };

        struct Command
        {
            Action action;
            f32    x = 0;
            f32    y = 0;
        };

        void on_key(const KeyEvent& event);
        void on_button(const MouseButtonEvent& event);
        void on_move(const MouseMoveEvent& event);
        void on_wheel(const MouseWheelEvent& event);
        void on_focus(const WindowFocusEvent& event);
        void rotate(f32 dx, f32 dy, bool orbit);

        bool down(KeyCode key) const { return keys_[static_cast<usize>(key)]; }

        bool alt() const;

        EventBus&                                            events_;
        std::array<SlotId, 5>                                subscriptions_{};
        std::array<bool, static_cast<usize>(KeyCode::Count)> keys_{};
        std::array<bool, 5>                                  buttons_{};
        std::vector<Command>                                 commands_;
        State                                                state_, initial_;
        u32                                                  modifiers_       = 0;
        u32                                                  viewport_height_ = 720;
        bool                                                 viewport_valid_  = true;
        bool                                                 focused_         = true;
    };

    // Synchronize capture after polling events. The native window outlives this
    // guard; verification can drive EditorCamera without capturing the desktop.
    class EditorMouseCapture
    {
    public:
        explicit EditorMouseCapture(WindowSystem& window) : window_(window) {}

        ~EditorMouseCapture();
        EditorMouseCapture(const EditorMouseCapture&)            = delete;
        EditorMouseCapture& operator=(const EditorMouseCapture&) = delete;
        bool                synchronize(bool capture);

    private:
        WindowSystem& window_;
        bool          captured_ = false;
    };
} // namespace rover
