#pragma once

#include <string>

namespace rover
{
    // URI normalization is lexical; filesystem access stays behind FileAccess.
    class AssetPaths
    {
    public:
        std::string engine_root  = "main/builtin_assets";
        std::string project_root = ".";

        [[nodiscard]] bool normalize(const std::string& uri, std::string& result) const;
        [[nodiscard]] bool resolve(const std::string& uri, std::string& native_path) const;
    };
} // namespace rover
