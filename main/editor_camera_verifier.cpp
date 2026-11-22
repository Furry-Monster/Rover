#include "main/editor_camera_verifier.h"

#include "core/log/log.h"
#include "modules/serialization/scene_serializer.h"

namespace rover
{
    EditorCameraVerifier::EditorCameraVerifier(EventBus& events, World& world)
        : events_(events), scene_before_(SceneSerializer::to_variant(world))
    {}

    void EditorCameraVerifier::key(KeyCode key_code, bool pressed, u32 modifiers)
    {
        events_.publish(KeyEvent{key_code, pressed, false, modifiers});
    }

    void EditorCameraVerifier::button(MouseButton mouse_button, bool pressed)
    {
        events_.publish(MouseButtonEvent{mouse_button, pressed, 0, 0});
    }

    void EditorCameraVerifier::before_update(u32 frame)
    {
        switch (frame % 8)
        {
            case 1:
                key(KeyCode::LeftAlt, true, KeyMod_Alt);
                button(MouseButton::Left, true);
                events_.publish(MouseMoveEvent{0, 0, 30, -12});
                button(MouseButton::Left, false);
                key(KeyCode::LeftAlt, false);
                break;
            case 2:
                button(MouseButton::Middle, true);
                events_.publish(MouseMoveEvent{0, 0, 16, -10});
                button(MouseButton::Middle, false);
                break;
            case 3:
                events_.publish(MouseWheelEvent{0, 1});
                break;
            case 4:
                key(KeyCode::P, true);
                key(KeyCode::P, false);
                break;
            case 5:
                button(MouseButton::Right, true);
                key(KeyCode::W, true);
                events_.publish(MouseMoveEvent{0, 0, 12, -6});
                break;
            case 6:
                button(MouseButton::Right, true);
                key(KeyCode::W, true);
                events_.publish(WindowFocusEvent{false});
                events_.publish(MouseMoveEvent{0, 0, 100, 100});
                break;
            case 7:
                key(KeyCode::Home, true);
                key(KeyCode::Home, false);
                break;
            default:
                break;
        }
    }

    void EditorCameraVerifier::after_update(u32 frame)
    {
        if (frame % 8 == 5)
        {
            key(KeyCode::W, false);
            button(MouseButton::Right, false);
        }
        if (frame % 8 == 6)
        {
            events_.publish(WindowFocusEvent{true});
        }
    }

    bool EditorCameraVerifier::verify_frame(u32                    frame,
                                            const EditorCamera&    camera,
                                            f32                    aspect,
                                            const std::vector<u8>& pixels)
    {
        const auto view       = camera.view_matrix();
        const auto projection = camera.projection_matrix(aspect);
        const auto step       = frame % 8;
        if (step == 0)
        {
            first_view_       = view;
            first_projection_ = projection;
            first_pixels_     = pixels;
        }
        else if (step <= 5)
        {
            if (view == previous_view_ && projection == previous_projection_)
            {
                ROVER_LOG_ERROR("Editor camera verification: action {} did not change camera", step);
                return false;
            }
            if (pixels != previous_pixels_)
            {
                ++changed_readbacks_;
            }
        }
        else if (step == 6)
        {
            if (view != previous_view_ || projection != previous_projection_ || pixels != previous_pixels_ ||
                camera.wants_mouse_capture())
            {
                ROVER_LOG_ERROR("Editor camera verification: focus loss did not stop navigation");
                return false;
            }
        }
        else if (view != first_view_ || projection != first_projection_ || pixels != first_pixels_)
        {
            ROVER_LOG_ERROR("Editor camera verification: reset did not restore the initial view/readback");
            return false;
        }
        previous_view_       = view;
        previous_projection_ = projection;
        previous_pixels_     = pixels;
        ++verified_frames_;
        return true;
    }

    bool EditorCameraVerifier::finish(World& world) const
    {
        if (verified_frames_ < 8 || !changed_readbacks_ || SceneSerializer::to_variant(world) != scene_before_)
        {
            ROVER_LOG_ERROR("Editor camera verification: incomplete replay or modified scene state");
            return false;
        }
        ROVER_LOG_INFO("Editor camera verified: {} frames, {} changed readbacks, focus/reset and unchanged World",
                       verified_frames_,
                       changed_readbacks_);
        return true;
    }
} // namespace rover
