#ifdef ROVER_TEST_EDITOR_VIEWPORT
    #include "core/graphics/window_system.h"
    #include "core/math/quat.h"
    #include "editor/viewport/editor_camera.h"
    #include "modules/scene/components/camera_component.h"
    #include "modules/scene/components/hierarchy_component.h"
    #include "modules/scene/components/mesh_component.h"
    #include "modules/scene/components/transform_component.h"
    #include "modules/scene/scene_tree.h"
    #include "modules/scene/world.h"
    #include "modules/serialization/scene_serializer.h"

    #include <doctest/doctest.h>

    #include <cmath>
    #include <limits>

using namespace rover;

namespace
{
    bool close(const Vector3& a, const Vector3& b)
    {
        return (a - b).length() < 1e-4f;
    }

    bool close(const Mat4& a, const Mat4& b)
    {
        for (int c = 0; c < 4; ++c)
        {
            for (int r = 0; r < 4; ++r)
            {
                if (std::abs(a(c, r) - b(c, r)) > 1e-4f)
                {
                    return false;
                }
            }
        }
        return true;
    }

    void key(EventBus& bus, KeyCode value, bool pressed = true, u32 modifiers = 0, bool repeat = false)
    {
        bus.publish(KeyEvent{value, pressed, repeat, modifiers});
    }

    void button(EventBus& bus, MouseButton value, bool pressed = true)
    {
        bus.publish(MouseButtonEvent{value, pressed, 0, 0});
    }

    void move(EventBus& bus, float dx, float dy)
    {
        bus.publish(MouseMoveEvent{500, 500, dx, dy});
    }

    void drag(EventBus& bus, MouseButton value, float dx, float dy)
    {
        button(bus, value);
        move(bus, dx, dy);
        button(bus, value, false);
    }

    struct CaptureWindow : WindowSystem
    {
        bool              succeeds = true;
        std::vector<bool> changes;

        bool create_vulkan_surface(void*, void**) override { return false; }

        void get_vulkan_required_extensions(std::vector<const char*>&) override {}

        u32 get_width() const override { return 1600; }

        u32 get_height() const override { return 1200; }

        void get_logical_size(u32& width, u32& height) const override
        {
            width  = 800;
            height = 600;
        }

        bool should_close() const override { return false; }

        bool set_relative_mouse_mode(bool enabled) override
        {
            changes.push_back(enabled);
            return succeeds;
        }
    };
} // namespace

TEST_CASE("EditorCamera: scene initialization copies world pose and lens without changing persisted components")
{
    World      world;
    const auto parent                                        = world.create_entity();
    world.add_component<TransformComponent>(parent).position = {4, 2, -1};
    const auto entity                                        = world.create_entity();
    auto&      transform                                     = world.add_component<TransformComponent>(entity);
    transform.position                                       = {0, 0, 10};
    transform.rotation                                       = Quat::from_euler(.2f, .3f, .1f);
    world.add_component<ParentComponent>(entity).parent      = parent;
    auto& lens                                               = world.add_component<CameraComponent>(entity);
    lens.projection                                          = CameraProjection::Orthographic;
    lens.ortho_size                                          = 7;
    const auto   before                                      = SceneSerializer::to_variant(world);
    EventBus     events;
    EditorCamera camera(events);
    REQUIRE(camera.initialize_from_scene(world));
    CHECK(close(camera.view_matrix(), SceneTree::world_matrix(world, entity).inverse()));
    CHECK(camera.lens().orthographic);
    CHECK(camera.lens().ortho_size == 7);
    key(events, KeyCode::LeftAlt, true, KeyMod_Alt);
    drag(events, MouseButton::Left, 50, -20);
    camera.update(.016f);
    CHECK(SceneSerializer::to_variant(world) == before);
}

TEST_CASE("EditorCamera: orbit preserves pivot and radius, while pitch avoids a singular view")
{
    EventBus     events;
    EditorCamera camera(events);
    REQUIRE(camera.initialize(Mat4::translate({0, 0, 10}), {}, 10));
    const auto pivot = camera.pivot();
    key(events, KeyCode::LeftAlt, true, KeyMod_Alt);
    drag(events, MouseButton::Left, 80, -50);
    camera.update(.016f);
    CHECK(close(camera.pivot(), pivot));
    CHECK((camera.position() - pivot).length() == doctest::Approx(10));
    CHECK(camera.position().x() != doctest::Approx(0));
    drag(events, MouseButton::Left, 0, -100000);
    camera.update(.016f);
    CHECK(std::abs(camera.forward().y()) < 1);
    const auto matrix = camera.view_matrix();
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            CHECK(std::isfinite(matrix(c, r)));
        }
    }
}

TEST_CASE("EditorCamera: pan scales in logical viewport units and shifts the orbit target")
{
    EventBus         events;
    EditorCamera     camera(events);
    EditorCameraLens lens;
    lens.orthographic = true;
    lens.ortho_size   = 5;
    REQUIRE(camera.initialize(Mat4::translate({0, 0, 10}), lens, 10));
    CaptureWindow window;
    u32           width = 0, height = 0;
    window.get_logical_size(width, height);
    camera.set_viewport(width, height);
    drag(events, MouseButton::Middle, 60, 30);
    camera.update(.016f);
    CHECK(close(camera.position(), {-1, .5f, 10}));
    CHECK(close(camera.pivot(), {-1, .5f, 0}));
    CHECK(camera.orbit_distance() == 10);
}

TEST_CASE("EditorCamera: wheel zoom preserves focus and respects projection-specific state")
{
    EventBus         events;
    EditorCamera     camera(events);
    EditorCameraLens lens;
    SUBCASE("perspective") {}
    SUBCASE("orthographic")
    {
        lens.orthographic = true;
    }
    REQUIRE(camera.initialize(Mat4::translate({0, 0, 10}), lens, 10));
    const auto position = camera.position(), pivot = camera.pivot();
    events.publish(MouseWheelEvent{0, 1});
    camera.update(0);
    if (lens.orthographic)
    {
        CHECK(close(camera.position(), position));
        CHECK(camera.lens().ortho_size < lens.ortho_size);
    }
    else
    {
        CHECK(close(camera.pivot(), pivot));
        CHECK(camera.orbit_distance() < 10);
        CHECK(camera.lens().fov_y_radians == lens.fov_y_radians);
    }
    for (int i = 0; i < 20; ++i)
    {
        events.publish(MouseWheelEvent{0, 1e6f});
    }
    camera.update(0);
    CHECK(camera.orbit_distance() > 0);
    CHECK(camera.lens().ortho_size > 0);
    CHECK(std::isfinite(camera.position().z()));
}

TEST_CASE("EditorCamera: fly is gated by RMB, frame independent, normalized and accelerated by Shift")
{
    auto displacement = [](int frames, float dt, bool diagonal, bool fast, bool held) {
        EventBus     events;
        EditorCamera camera(events);
        REQUIRE(camera.initialize(Mat4::translate({0, 0, 10}), {}, 10));
        if (held)
        {
            button(events, MouseButton::Right);
        }
        key(events, KeyCode::W);
        if (diagonal)
        {
            key(events, KeyCode::D);
        }
        if (fast)
        {
            key(events, KeyCode::LeftShift, true, KeyMod_Shift);
        }
        for (int i = 0; i < frames; ++i)
        {
            camera.update(dt);
        }
        return camera.position() - Vector3{0, 0, 10};
    };
    const auto sixty = displacement(60, 1.0f / 60, false, false, true);
    CHECK(close(sixty, displacement(30, 1.0f / 30, false, false, true)));
    CHECK(sixty.length() == doctest::Approx(5));
    CHECK(displacement(60, 1.0f / 60, true, false, true).length() == doctest::Approx(5));
    CHECK(displacement(60, 1.0f / 60, false, true, true).length() == doctest::Approx(20));
    CHECK(displacement(60, 1.0f / 60, false, false, false).length() == 0);
    CHECK(displacement(1, 10, false, false, true).length() == doctest::Approx(.5f));
}

TEST_CASE("EditorCamera: focus loss and Escape clear held keys, dragging and pending motion")
{
    EventBus     events;
    EditorCamera camera(events);
    REQUIRE(camera.initialize(Mat4::translate({0, 0, 10}), {}, 10));
    button(events, MouseButton::Right);
    key(events, KeyCode::W);
    move(events, 100, 100);
    CHECK(camera.wants_mouse_capture());
    SUBCASE("focus loss")
    {
        events.publish(WindowFocusEvent{false});
        events.publish(WindowFocusEvent{true});
    }
    SUBCASE("Escape")
    {
        key(events, KeyCode::Escape);
    }
    const auto before = camera.view_matrix();
    camera.update(.1f);
    CHECK(close(before, camera.view_matrix()));
    CHECK_FALSE(camera.wants_mouse_capture());
    button(events, MouseButton::Right);
    camera.update(.1f);
    CHECK(close(before, camera.view_matrix())); // Old W press is no longer held.
}

TEST_CASE("EditorCamera: projection toggles preserve pivot-plane scale and Home restores the initial view")
{
    EventBus         events;
    EditorCamera     camera(events);
    EditorCameraLens lens;
    lens.orthographic = true;
    lens.ortho_size   = 5;
    REQUIRE(camera.initialize(Mat4::translate({0, 0, 10}), lens, 10));
    const auto original = camera.view_matrix();
    const auto project  = [&]() {
        const auto clip = camera.projection_matrix(1.5f) * (camera.view_matrix() * Vector4{1, 1, 0, 1});
        return clip.x() / clip.w();
    };
    const auto initial_x = project();
    key(events, KeyCode::P);
    camera.update(0);
    CHECK_FALSE(camera.lens().orthographic);
    CHECK(project() == doctest::Approx(initial_x));
    key(events, KeyCode::P, true, 0, true);
    camera.update(0);
    CHECK_FALSE(camera.lens().orthographic);
    button(events, MouseButton::Right);
    move(events, 20, 30);
    camera.update(.016f);
    key(events, KeyCode::Home);
    camera.update(.016f);
    CHECK(close(camera.view_matrix(), original));
    CHECK(camera.lens().orthographic);
    CHECK(camera.lens().ortho_size == 5);
    CHECK_FALSE(camera.wants_mouse_capture());
}

TEST_CASE("EditorCamera: invalid inputs and minimized viewports preserve finite state")
{
    EventBus     events;
    EditorCamera camera(events);
    REQUIRE(camera.initialize(Mat4::translate({0, 0, 10}), {}, 10));
    const auto       initial = camera.view_matrix();
    EditorCameraLens bad;
    bad.near_plane = 0;
    CHECK_FALSE(camera.initialize(Mat4{}, bad, 10));
    CHECK(close(initial, camera.view_matrix()));
    key(events, static_cast<KeyCode>(999999));
    button(events, static_cast<MouseButton>(255));
    button(events, MouseButton::Right);
    move(events, std::numeric_limits<float>::quiet_NaN(), 0);
    events.publish(MouseWheelEvent{0, std::numeric_limits<float>::infinity()});
    camera.update(std::numeric_limits<float>::quiet_NaN());
    CHECK(close(initial, camera.view_matrix()));
    key(events, KeyCode::W);
    camera.set_viewport(0, 0);
    camera.update(.016f);
    CHECK_FALSE(camera.wants_mouse_capture());
    CHECK(close(initial, camera.view_matrix()));
}

TEST_CASE("EditorCamera: capture is synchronized once and released on failure, focus change and destruction")
{
    EventBus      events;
    CaptureWindow window;
    {
        EditorCamera       camera(events);
        EditorMouseCapture capture(window);
        button(events, MouseButton::Right);
        REQUIRE(capture.synchronize(camera.wants_mouse_capture()));
        REQUIRE(capture.synchronize(camera.wants_mouse_capture()));
        CHECK(window.changes == std::vector<bool>{true});
        events.publish(WindowFocusEvent{false});
        REQUIRE(capture.synchronize(camera.wants_mouse_capture()));
        CHECK(window.changes == std::vector<bool>{true, false});
        events.publish(WindowFocusEvent{true});
        button(events, MouseButton::Middle);
        REQUIRE(capture.synchronize(camera.wants_mouse_capture()));
    }
    CHECK(window.changes == std::vector<bool>{true, false, true, false});
    // Publishing after destruction verifies that every subscription was removed.
    key(events, KeyCode::P);
    move(events, 10, 10);
    events.publish(WindowFocusEvent{false});
    window.succeeds = false;
    {
        EditorMouseCapture capture(window);
        CHECK_FALSE(capture.synchronize(true));
    }
    CHECK(window.changes.back());
}
#endif
