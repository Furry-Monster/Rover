#include "modules/serialization/image_decoder.h"

#include <stb_image.h>

#include <limits>
#include <memory>

namespace rover
{
    bool decode_color_image(std::span<const u8> bytes, TextureData& output, std::string& error)
    {
        if (bytes.empty() || bytes.size() > static_cast<usize>(std::numeric_limits<int>::max()))
        {
            error = "empty or oversized image payload";
            return false;
        }
        int                                                  width = 0, height = 0, channels = 0;
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 4),
            &stbi_image_free);
        if (!pixels || width <= 0 || height <= 0)
        {
            const auto* reason = stbi_failure_reason();
            error              = reason ? reason : "image decode failed";
            return false;
        }
        TextureData candidate;
        candidate.width  = static_cast<u32>(width);
        candidate.height = static_cast<u32>(height);
        const auto size  = static_cast<usize>(width) * static_cast<usize>(height) * 4;
        candidate.pixels.assign(pixels.get(), pixels.get() + size);
        output = std::move(candidate);
        error.clear();
        return true;
    }
} // namespace rover
