#ifdef ROVER_TEST_EDITOR_VIEWPORT
    #include "editor/viewport/editor_camera.h"
    #include "editor/viewport/viewport_input.h"

    #include <doctest/doctest.h>

using namespace rover;

TEST_CASE("ViewportInput: panel interactions cannot navigate, viewport drag survives boundary crossing")
{
    EventBus     source, routed;
    EditorCamera camera(routed);
    REQUIRE(camera.initialize(Mat4::identity(), {}, 5));
    ViewportInput input(source, routed);
    input.set_region(200, 100, 500, 400, false, false);
    const auto initial = camera.position();
    source.publish(MouseButtonEvent{MouseButton::Right, true, 20, 20});
    source.publish(KeyEvent{KeyCode::W, true, false, 0});
    source.publish(MouseMoveEvent{30, 30, 100, 100});
    camera.update(0.1f);
    CHECK(camera.position() == initial);
    CHECK_FALSE(camera.wants_mouse_capture());
    source.publish(MouseButtonEvent{MouseButton::Right, true, 300, 200});
    source.publish(MouseMoveEvent{800, 600, 100, 10});
    camera.update(0.1f);
    CHECK(camera.wants_mouse_capture());
    CHECK(camera.forward().x() != doctest::Approx(0));
    source.publish(MouseButtonEvent{MouseButton::Right, false, 800, 600});
    camera.update(0.1f);
    CHECK_FALSE(camera.wants_mouse_capture());
}

TEST_CASE("ViewportInput: text editing, hidden viewport, Escape and focus loss release navigation")
{
    EventBus     source, routed;
    EditorCamera camera(routed);
    REQUIRE(camera.initialize(Mat4::identity(), {}, 5));
    ViewportInput input(source, routed);
    const auto    begin = [&] {
        input.set_region(0, 0, 500, 400, true, false);
        source.publish(MouseButtonEvent{MouseButton::Right, true, 200, 200});
        source.publish(KeyEvent{KeyCode::W, true, false, 0});
        camera.update(0.01f);
        REQUIRE(camera.wants_mouse_capture());
    };
    begin();
    input.set_region(0, 0, 500, 400, false, true);
    const auto stopped = camera.position();
    source.publish(KeyEvent{KeyCode::P, true, false, 0});
    camera.update(0.1f);
    CHECK(camera.position() == stopped);
    CHECK_FALSE(camera.lens().orthographic);
    CHECK_FALSE(camera.wants_mouse_capture());
    begin();
    source.publish(WindowFocusEvent{false});
    camera.update(0.1f);
    CHECK_FALSE(camera.wants_mouse_capture());
    source.publish(WindowFocusEvent{true});
    begin();
    input.set_region(0, 0, 0, 0, false, false);
    CHECK_FALSE(camera.wants_mouse_capture());
    begin();
    source.publish(KeyEvent{KeyCode::Escape, true, false, 0});
    CHECK_FALSE(camera.wants_mouse_capture());
}

TEST_CASE("ViewportInput: wheel affects only the viewport and subscriptions leave no dangling handlers")
{
    EventBus     source, routed;
    EditorCamera camera(routed);
    REQUIRE(camera.initialize(Mat4::identity(), {}, 5));
    {
        ViewportInput input(source, routed);
        input.set_region(100, 100, 500, 400, false, false);
        source.publish(MouseMoveEvent{20, 20, 0, 0});
        source.publish(MouseWheelEvent{0, 1});
        camera.update(0.01f);
        CHECK(camera.orbit_distance() == doctest::Approx(5));
        source.publish(MouseMoveEvent{200, 200, 0, 0});
        source.publish(MouseWheelEvent{0, 1});
        camera.update(0.01f);
        CHECK(camera.orbit_distance() < 5);
    }
    const auto distance = camera.orbit_distance();
    source.publish(MouseWheelEvent{0, 1});
    camera.update(0.01f);
    CHECK(camera.orbit_distance() == distance);
}

TEST_CASE("EditorCamera: focus preserves lens and reset pose")
{
    EventBus     bus;
    EditorCamera camera(bus);
    REQUIRE(camera.initialize(Mat4::identity(), {}, 5));
    const auto initial = camera.position();
    REQUIRE(camera.focus({10, 2, 3}, 2));
    CHECK((camera.pivot() - Vector3{10, 2, 3}).length() < 1e-4f);
    CHECK(camera.orbit_distance() == doctest::Approx(5));
    camera.reset();
    CHECK(camera.position() == initial);
    CHECK_FALSE(camera.focus({}, 0));
}

TEST_CASE("ViewportInput: Alt pressed in a panel is restored when orbit starts in Scene")
{
    EventBus     source, routed;
    EditorCamera camera(routed);
    REQUIRE(camera.initialize(Mat4::identity(), {}, 5));
    ViewportInput input(source, routed);
    input.set_region(100, 100, 500, 400, false, false);
    source.publish(KeyEvent{KeyCode::LeftAlt, true, false, KeyMod_Alt});
    source.publish(MouseButtonEvent{MouseButton::Left, true, 200, 200});
    source.publish(MouseMoveEvent{220, 210, 20, 10});
    camera.update(0.01f);
    CHECK(camera.wants_mouse_capture());
    CHECK(camera.position() != Vector3{});
    source.publish(MouseButtonEvent{MouseButton::Left, false, 220, 210});
    CHECK_FALSE(camera.wants_mouse_capture());
}

TEST_CASE("ViewportInput: modifier shortcuts do not swallow movement key releases")
{
    EventBus     source, routed;
    EditorCamera camera(routed);
    REQUIRE(camera.initialize(Mat4::identity(), {}, 5));
    ViewportInput input(source, routed);
    input.set_region(0, 0, 500, 400, true, false);
    source.publish(MouseButtonEvent{MouseButton::Right, true, 200, 200});
    source.publish(KeyEvent{KeyCode::W, true, false, 0});
    camera.update(0.01f);
    source.publish(KeyEvent{KeyCode::W, false, false, KeyMod_Ctrl});
    const auto stopped = camera.position();
    camera.update(0.1f);
    CHECK(camera.position() == stopped);
}
#endif
