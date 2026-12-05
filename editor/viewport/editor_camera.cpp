#include "editor/viewport/editor_camera.h"

#include "core/graphics/window_system.h"
#include "modules/scene/components/camera_component.h"
#include "modules/scene/components/mesh_component.h"
#include "modules/scene/components/transform_component.h"
#include "modules/scene/scene_tree.h"
#include "modules/scene/world.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rover
{
    namespace
    {
        Vector3 column(const Mat4& matrix, i32 index)
        {
            return {matrix(index, 0), matrix(index, 1), matrix(index, 2)};
        }

        bool finite(const Vector3& value)
        {
            return std::isfinite(value.x()) && std::isfinite(value.y()) && std::isfinite(value.z());
        }
    } // namespace

    EditorCamera::EditorCamera(EventBus& events) : events_(events)
    {
        subscriptions_[0] = events_.subscribe<KeyEvent>([this](const auto& e) { on_key(e); });
        subscriptions_[1] = events_.subscribe<MouseButtonEvent>([this](const auto& e) { on_button(e); });
        subscriptions_[2] = events_.subscribe<MouseMoveEvent>([this](const auto& e) { on_move(e); });
        subscriptions_[3] = events_.subscribe<MouseWheelEvent>([this](const auto& e) { on_wheel(e); });
        subscriptions_[4] = events_.subscribe<WindowFocusEvent>([this](const auto& e) { on_focus(e); });
    }

    EditorCamera::~EditorCamera()
    {
        events_.unsubscribe<KeyEvent>(subscriptions_[0]);
        events_.unsubscribe<MouseButtonEvent>(subscriptions_[1]);
        events_.unsubscribe<MouseMoveEvent>(subscriptions_[2]);
        events_.unsubscribe<MouseWheelEvent>(subscriptions_[3]);
        events_.unsubscribe<WindowFocusEvent>(subscriptions_[4]);
    }

    bool EditorCamera::initialize(const Mat4& camera_world, const EditorCameraLens& lens, f32 orbit_distance)
    {
        const auto position = column(camera_world, 3);
        const auto forward  = -column(camera_world, 2);
        const auto up       = column(camera_world, 1);
        if (!finite(position) || !finite(forward) || !finite(up) || forward.length_squared() < 1e-12f ||
            forward.cross(up).length_squared() < 1e-12f || !std::isfinite(orbit_distance) || orbit_distance <= 0 ||
            !std::isfinite(lens.fov_y_radians) || lens.fov_y_radians <= 0 ||
            lens.fov_y_radians >= std::numbers::pi_v<f32> || !std::isfinite(lens.near_plane) ||
            !std::isfinite(lens.far_plane) || lens.near_plane <= 0 || lens.far_plane <= lens.near_plane ||
            !std::isfinite(lens.ortho_size) || lens.ortho_size <= 0)
        {
            return false;
        }
        State candidate;
        candidate.position = position;
        candidate.forward  = forward.normalized();
        candidate.right    = candidate.forward.cross(up.normalized()).normalized();
        if (!finite(candidate.right) || candidate.right.length_squared() == 0)
        {
            return false;
        }
        candidate.up       = candidate.right.cross(candidate.forward).normalized();
        candidate.distance = std::clamp(orbit_distance, lens.near_plane, lens.far_plane);
        candidate.lens     = lens;
        state_ = initial_ = candidate;
        cancel_navigation();
        return true;
    }

    bool EditorCamera::initialize_from_scene(World& world)
    {
        Mat4             camera_world;
        EditorCameraLens lens;
        bool             found = false;
        world.each<CameraComponent, TransformComponent>([&](auto entity, const CameraComponent& camera, const auto&) {
            if (found || !camera.primary)
            {
                return;
            }
            found        = true;
            camera_world = SceneTree::world_matrix(world, entity);
            lens         = {camera.projection == CameraProjection::Orthographic,
                            camera.fov_y_radians,
                            camera.near_plane,
                            camera.far_plane,
                            camera.ortho_size};
        });
        Vector3 center;
        u32     count = 0;
        world.each<MeshComponent, TransformComponent>([&](auto entity, const auto&, const auto&) {
            center += column(SceneTree::world_matrix(world, entity), 3);
            ++count;
        });
        if (count)
        {
            center = center / static_cast<f32>(count);
        }
        const auto depth = (center - column(camera_world, 3)).dot((-column(camera_world, 2)).normalized());
        return initialize(camera_world, lens, depth > 0 ? depth : 10.0f);
    }

    void EditorCamera::set_viewport(u32 width, u32 height)
    {
        viewport_valid_  = width > 0 && height > 0;
        viewport_height_ = height;
    }

    bool EditorCamera::alt() const
    {
        return down(KeyCode::LeftAlt) || down(KeyCode::RightAlt) || (modifiers_ & KeyMod_Alt);
    }

    bool EditorCamera::wants_mouse_capture() const
    {
        return focused_ && viewport_valid_ &&
               (buttons_[static_cast<usize>(MouseButton::Right)] || buttons_[static_cast<usize>(MouseButton::Middle)] ||
                (alt() && buttons_[static_cast<usize>(MouseButton::Left)]));
    }

    void EditorCamera::cancel_navigation()
    {
        keys_.fill(false);
        buttons_.fill(false);
        modifiers_ = 0;
        commands_.clear();
    }

    void EditorCamera::reset()
    {
        state_ = initial_;
        cancel_navigation();
    }

    bool EditorCamera::focus(const Vector3& center, f32 radius)
    {
        if (!std::isfinite(center.x()) || !std::isfinite(center.y()) || !std::isfinite(center.z()) ||
            !std::isfinite(radius) || radius <= 0)
        {
            return false;
        }
        cancel_navigation();
        state_.distance = std::max(radius * 2.5f, 0.5f);
        state_.position = center - state_.forward * state_.distance;
        if (state_.lens.orthographic)
        {
            state_.lens.ortho_size = std::max(radius * 2.5f, 0.5f);
        }
        return true;
    }

    void EditorCamera::on_key(const KeyEvent& event)
    {
        const auto key = static_cast<usize>(event.key);
        if (!focused_ || key >= keys_.size())
        {
            return;
        }
        keys_[key] = event.pressed;
        modifiers_ = event.modifiers;
        if (!event.pressed || event.repeat)
        {
            return;
        }
        if (event.key == KeyCode::Escape)
        {
            cancel_navigation();
        }
        else if (event.key == KeyCode::Home)
        {
            reset();
        }
        else if (event.key == KeyCode::P)
        {
            commands_.push_back({Action::ToggleProjection});
        }
    }

    void EditorCamera::on_button(const MouseButtonEvent& event)
    {
        const auto button = static_cast<usize>(event.button);
        if (focused_ && button < buttons_.size())
        {
            buttons_[button] = event.pressed;
        }
    }

    void EditorCamera::on_move(const MouseMoveEvent& event)
    {
        if (!focused_ || !std::isfinite(event.dx) || !std::isfinite(event.dy) || (event.dx == 0 && event.dy == 0))
        {
            return;
        }
        if (buttons_[static_cast<usize>(MouseButton::Right)])
        {
            commands_.push_back({Action::Look, event.dx, event.dy});
        }
        else if (buttons_[static_cast<usize>(MouseButton::Middle)])
        {
            commands_.push_back({Action::Pan, event.dx, event.dy});
        }
        else if (alt() && buttons_[static_cast<usize>(MouseButton::Left)])
        {
            commands_.push_back({Action::Orbit, event.dx, event.dy});
        }
    }

    void EditorCamera::on_wheel(const MouseWheelEvent& event)
    {
        if (focused_ && std::isfinite(event.dy) && event.dy != 0)
        {
            commands_.push_back({Action::Zoom, 0, event.dy});
        }
    }

    void EditorCamera::on_focus(const WindowFocusEvent& event)
    {
        focused_ = event.focused;
        if (!focused_)
        {
            cancel_navigation();
        }
    }

    void EditorCamera::rotate(f32 dx, f32 dy, bool orbit)
    {
        constexpr f32 sensitivity = 0.004f;
        constexpr f32 limit       = std::numbers::pi_v<f32> * 0.5f - 0.01f;
        const auto    target      = pivot();
        const f32     yaw = std::remainder(std::atan2(state_.forward.x(), -state_.forward.z()) + dx * sensitivity,
                                           2 * std::numbers::pi_v<f32>);
        const f32     pitch =
            std::clamp(std::asin(std::clamp(state_.forward.y(), -1.0f, 1.0f)) - dy * sensitivity, -limit, limit);
        state_.forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
        state_.right   = state_.forward.cross({0, 1, 0}).normalized();
        state_.up      = state_.right.cross(state_.forward).normalized();
        if (orbit)
        {
            state_.position = target - state_.forward * state_.distance;
        }
    }

    void EditorCamera::update(f32 delta_seconds)
    {
        if (!focused_ || !viewport_valid_)
        {
            cancel_navigation();
            return;
        }
        for (const auto& command : commands_)
        {
            switch (command.action)
            {
                case Action::Orbit:
                    rotate(command.x, command.y, true);
                    break;
                case Action::Look:
                    rotate(command.x, command.y, false);
                    break;
                case Action::Pan:
                {
                    const auto half_height = state_.lens.orthographic
                                                 ? state_.lens.ortho_size
                                                 : state_.distance * std::tan(state_.lens.fov_y_radians * .5f);
                    state_.position += (state_.right * -command.x + state_.up * command.y) *
                                       (2 * half_height / static_cast<f32>(viewport_height_));
                    break;
                }
                case Action::Zoom:
                {
                    const auto factor = std::exp(-std::clamp(command.y, -40.0f, 40.0f) * .15f);
                    if (state_.lens.orthographic)
                    {
                        state_.lens.ortho_size = std::clamp(state_.lens.ortho_size * factor, .001f, 1e6f);
                    }
                    else
                    {
                        const auto target = pivot();
                        state_.distance =
                            std::clamp(state_.distance * factor, state_.lens.near_plane, state_.lens.far_plane);
                        state_.position = target - state_.forward * state_.distance;
                    }
                    break;
                }
                case Action::ToggleProjection:
                {
                    const auto tangent = std::tan(state_.lens.fov_y_radians * .5f);
                    if (state_.lens.orthographic)
                    {
                        const auto target = pivot();
                        state_.distance =
                            std::clamp(state_.lens.ortho_size / tangent, state_.lens.near_plane, state_.lens.far_plane);
                        state_.position = target - state_.forward * state_.distance;
                    }
                    else
                    {
                        state_.lens.ortho_size = state_.distance * tangent;
                    }
                    state_.lens.orthographic = !state_.lens.orthographic;
                    break;
                }
            }
        }
        commands_.clear();
        if (!buttons_[static_cast<usize>(MouseButton::Right)] || !std::isfinite(delta_seconds) || delta_seconds <= 0)
        {
            return;
        }
        const f32  horizontal = static_cast<f32>(down(KeyCode::D)) - static_cast<f32>(down(KeyCode::A));
        const f32  forward    = static_cast<f32>(down(KeyCode::W)) - static_cast<f32>(down(KeyCode::S));
        const f32  vertical   = static_cast<f32>(down(KeyCode::E)) - static_cast<f32>(down(KeyCode::Q));
        const auto motion     = state_.right * horizontal + state_.forward * forward + Vector3{0, vertical, 0};
        const bool fast       = down(KeyCode::LeftShift) || down(KeyCode::RightShift) || (modifiers_ & KeyMod_Shift);
        state_.position += motion.normalized() * ((fast ? 20.0f : 5.0f) * std::min(delta_seconds, .1f));
    }

    Mat4 EditorCamera::view_matrix() const
    {
        const Mat4 world{state_.right.x(),
                         state_.right.y(),
                         state_.right.z(),
                         0,
                         state_.up.x(),
                         state_.up.y(),
                         state_.up.z(),
                         0,
                         -state_.forward.x(),
                         -state_.forward.y(),
                         -state_.forward.z(),
                         0,
                         state_.position.x(),
                         state_.position.y(),
                         state_.position.z(),
                         1};
        return world.inverse();
    }

    Mat4 EditorCamera::projection_matrix(f32 aspect) const
    {
        const auto& lens = state_.lens;
        return lens.orthographic ? Mat4::ortho(-lens.ortho_size * aspect,
                                               lens.ortho_size * aspect,
                                               -lens.ortho_size,
                                               lens.ortho_size,
                                               lens.near_plane,
                                               lens.far_plane)
                                 : Mat4::perspective(lens.fov_y_radians, aspect, lens.near_plane, lens.far_plane);
    }

    EditorMouseCapture::~EditorMouseCapture()
    {
        if (captured_)
        {
            window_.set_relative_mouse_mode(false);
        }
    }

    bool EditorMouseCapture::synchronize(bool capture)
    {
        if (capture == captured_)
        {
            return true;
        }
        if (!window_.set_relative_mouse_mode(capture))
        {
            return false;
        }
        captured_ = capture;
        return true;
    }
} // namespace rover
