#pragma once

#include "core/event/event_bus.h"
#include "core/input/input_events.h"

#include <array>

namespace rover
{
    // Routes platform events into a separate camera bus. Both buses outlive it.
    class ViewportInput
    {
    public:
        ViewportInput(EventBus& source, EventBus& camera);
        ~ViewportInput();
        ViewportInput(const ViewportInput&)            = delete;
        ViewportInput& operator=(const ViewportInput&) = delete;
        void           set_region(f32 x, f32 y, f32 width, f32 height, bool focused, bool text_input);
        void           cancel();

    private:
        [[nodiscard]] bool    contains(f32 x, f32 y) const;
        [[nodiscard]] bool    dragging() const;
        EventBus&             source_;
        EventBus&             camera_;
        std::array<SlotId, 5> slots_{};
        std::array<bool, 5>   buttons_{};
        f32                   x_ = 0, y_ = 0, width_ = 0, height_ = 0, mouse_x_ = 0, mouse_y_ = 0;
        bool                  focused_ = false, text_input_ = false, window_focused_ = true;
        u32                   modifiers_ = 0;
    };
} // namespace rover
