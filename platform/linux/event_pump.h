#pragma once

#include "core/event/event.h"
#include "core/input/input_events.h"
#include "core/typedefs.h"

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

    private:
        EventBus& bus_;
        Window&   window_;

        [[nodiscard]] KeyCode translate_scancode(int scancode) const;
        [[nodiscard]] u32     translate_modifiers(u16 sdl_mod) const;
    };

} // namespace rover
