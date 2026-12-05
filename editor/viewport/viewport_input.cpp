#include "editor/viewport/viewport_input.h"

#include <algorithm>

namespace rover
{
    ViewportInput::ViewportInput(EventBus& source, EventBus& camera) : source_(source), camera_(camera)
    {
        slots_[0] = source_.subscribe<KeyEvent>([this](const KeyEvent& e) {
            modifiers_ = e.modifiers;
            if (e.key == KeyCode::Escape && e.pressed)
            {
                cancel();
            }
            else if (window_focused_ && !text_input_ && (focused_ || dragging()) &&
                     (!e.pressed || !(e.modifiers & (KeyMod_Ctrl | KeyMod_Super))))
            {
                camera_.publish(e);
            }
        });
        slots_[1] = source_.subscribe<MouseButtonEvent>([this](const MouseButtonEvent& e) {
            mouse_x_         = e.x;
            mouse_y_         = e.y;
            const auto index = static_cast<usize>(e.button);
            if (index >= buttons_.size())
            {
                return;
            }
            if (e.pressed && window_focused_ && !text_input_ && contains(e.x, e.y))
            {
                focused_        = true;
                buttons_[index] = true;
                // A modifier may have been pressed while another panel had focus.
                camera_.publish(KeyEvent{KeyCode::Unknown, false, false, modifiers_});
                camera_.publish(e);
            }
            else if (!e.pressed && buttons_[index])
            {
                buttons_[index] = false;
                camera_.publish(e);
            }
            else if (e.pressed)
            {
                focused_ = false;
                cancel();
            }
        });
        slots_[2] = source_.subscribe<MouseMoveEvent>([this](const MouseMoveEvent& e) {
            mouse_x_ = e.x;
            mouse_y_ = e.y;
            if (dragging())
            {
                camera_.publish(e);
            }
        });
        slots_[3] = source_.subscribe<MouseWheelEvent>([this](const MouseWheelEvent& e) {
            if (window_focused_ && !text_input_ && contains(mouse_x_, mouse_y_))
            {
                camera_.publish(e);
            }
        });
        slots_[4] = source_.subscribe<WindowFocusEvent>([this](const WindowFocusEvent& e) {
            window_focused_ = e.focused;
            if (!e.focused)
            {
                modifiers_ = 0;
                cancel();
            }
            camera_.publish(e);
        });
    }

    ViewportInput::~ViewportInput()
    {
        cancel();
        source_.unsubscribe<KeyEvent>(slots_[0]);
        source_.unsubscribe<MouseButtonEvent>(slots_[1]);
        source_.unsubscribe<MouseMoveEvent>(slots_[2]);
        source_.unsubscribe<MouseWheelEvent>(slots_[3]);
        source_.unsubscribe<WindowFocusEvent>(slots_[4]);
    }

    bool ViewportInput::contains(f32 x, f32 y) const
    {
        return width_ > 0 && height_ > 0 && x >= x_ && y >= y_ && x < x_ + width_ && y < y_ + height_;
    }

    bool ViewportInput::dragging() const
    {
        return std::any_of(buttons_.begin(), buttons_.end(), [](bool b) { return b; });
    }

    void ViewportInput::cancel()
    {
        buttons_.fill(false);
        camera_.publish(WindowFocusEvent{false});
        if (window_focused_)
        {
            camera_.publish(WindowFocusEvent{true});
        }
    }

    void ViewportInput::set_region(f32 x, f32 y, f32 width, f32 height, bool focused, bool text_input)
    {
        if (text_input || width <= 0 || height <= 0 || (!focused && !dragging()))
        {
            cancel();
        }
        x_          = x;
        y_          = y;
        width_      = width;
        height_     = height;
        focused_    = focused;
        text_input_ = text_input;
    }
} // namespace rover
