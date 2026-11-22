#pragma once

#include "modules/serialization/texture_data.h"

#include <span>
#include <string>

namespace rover
{
    // PNG/JPEG bytes -> tightly packed RGBA8 sRGB, retaining source row order.
    [[nodiscard]] bool decode_color_image(std::span<const u8> bytes, TextureData& output, std::string& error);
} // namespace rover
