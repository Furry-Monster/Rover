#ifdef ROVER_PLATFORM_LINUX
    #include "core/input/input_events.h"
    #include "platform/linux/event_pump.h"
    #include "platform/linux/window.h"

    #include <SDL3/SDL.h>
    #include <doctest/doctest.h>

    #include <string>

using namespace rover;

namespace
{
    struct DummyVideo
    {
        bool        had_hint = false;
        std::string old_hint;

        DummyVideo()
        {
            if (const auto* hint = SDL_GetHint(SDL_HINT_VIDEO_DRIVER))
            {
                had_hint = true;
                old_hint = hint;
            }
            REQUIRE(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
            REQUIRE(SDL_Init(SDL_INIT_VIDEO));
        }

        ~DummyVideo()
        {
            SDL_Quit();
            if (had_hint)
            {
                SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, old_hint.c_str(), SDL_HINT_OVERRIDE);
            }
            else
            {
                SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
            }
        }
    };
} // namespace

TEST_CASE("EventPump: logical deltas survive stationary absolute coordinates and other windows are ignored")
{
    DummyVideo video;
    Window     window;
    REQUIRE(window.init({"Input test", 640, 480, false, false}));
    EventBus  bus;
    EventPump pump(bus, window);
    pump.poll();
    std::vector<MouseMoveEvent> moves;
    std::vector<KeyEvent>       keys;
    std::vector<bool>           focuses;
    bus.subscribe<MouseMoveEvent>([&](const auto& e) { moves.push_back(e); });
    bus.subscribe<KeyEvent>([&](const auto& e) { keys.push_back(e); });
    bus.subscribe<WindowFocusEvent>([&](const auto& e) { focuses.push_back(e.focused); });
    const auto id = SDL_GetWindowID(window.native());
    for (auto window_id : {id, id, id + 1})
    {
        SDL_Event event{};
        event.type            = SDL_EVENT_MOUSE_MOTION;
        event.motion.windowID = window_id;
        event.motion.x        = 50;
        event.motion.y        = 50;
        event.motion.xrel     = 3;
        event.motion.yrel     = -7;
        REQUIRE(SDL_PushEvent(&event));
    }
    for (auto window_id : {id, id + 1})
    {
        SDL_Event event{};
        event.type         = SDL_EVENT_KEY_DOWN;
        event.key.windowID = window_id;
        event.key.scancode = SDL_SCANCODE_W;
        event.key.down     = true;
        REQUIRE(SDL_PushEvent(&event));
        event                 = {};
        event.type            = SDL_EVENT_WINDOW_FOCUS_LOST;
        event.window.windowID = window_id;
        REQUIRE(SDL_PushEvent(&event));
    }
    pump.poll();
    REQUIRE(moves.size() == 2);
    for (const auto& motion : moves)
    {
        CHECK(motion.dx == 3);
        CHECK(motion.dy == -7);
    }
    REQUIRE(keys.size() == 1);
    CHECK(keys[0].key == KeyCode::W);
    CHECK(focuses == std::vector<bool>{false});
    u32 width = 0, height = 0;
    window.get_logical_size(width, height);
    CHECK(width == 640);
    CHECK(height == 480);
}
#endif
