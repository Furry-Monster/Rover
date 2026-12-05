#pragma once

#include "core/event/event.h"
#include "core/input/input_events.h"
#include "core/typedefs.h"

#include <functional>

union SDL_Event;

namespace rover
{

    class Window;

    // ---------------------------------------------------------------------------
    // EventPump -- drains SDL's event queue once per frame and republishes
    // translated POD payloads on the engine's EventBus.
    // ---------------------------------------------------------------------------
    class EventPump
    {
    public:
        EventPump(EventBus& bus, Window& window);

        // Drain all pending SDL events. Call once per frame.
        void poll();

        // Observer is called before translation; owner must clear it before destruction.
        void set_native_observer(std::function<void(const SDL_Event&)> observer) { observer_ = std::move(observer); }

    private:
        EventBus&                             bus_;
        Window&                               window_;
        std::function<void(const SDL_Event&)> observer_;

        [[nodiscard]] KeyCode translate_scancode(int scancode) const;
        [[nodiscard]] u32     translate_modifiers(u16 sdl_mod) const;
    };

} // namespace rover
