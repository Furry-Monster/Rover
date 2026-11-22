#include "modules/serialization/asset_paths.h"

#include <filesystem>

namespace rover
{
    bool AssetPaths::normalize(const std::string& uri, std::string& result) const
    {
        const auto split = uri.find("://");
        if (split == std::string::npos || uri.find('\0') != std::string::npos || uri.find('\\') != std::string::npos)
        {
            return false;
        }
        const auto scheme = uri.substr(0, split + 3);
        if (scheme != "engine://" && scheme != "res://" && scheme != "builtin://")
        {
            return false;
        }
        const std::filesystem::path path(uri.substr(split + 3));
        if (path.empty() || path.is_absolute() || path.has_root_name())
        {
            return false;
        }
        const auto normalized = path.lexically_normal();
        if (normalized.empty() || normalized == "." || *normalized.begin() == "..")
        {
            return false;
        }
        result = scheme + normalized.generic_string();
        return true;
    }

    bool AssetPaths::resolve(const std::string& uri, std::string& native_path) const
    {
        std::string normalized;
        if (!normalize(uri, normalized) || normalized.starts_with("builtin://"))
        {
            return false;
        }
        const bool engine = normalized.starts_with("engine://");
        native_path = (std::filesystem::path(engine ? engine_root : project_root) / normalized.substr(engine ? 9 : 6))
                          .lexically_normal()
                          .string();
        return true;
    }
} // namespace rover
