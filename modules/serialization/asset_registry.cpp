#include "modules/serialization/asset_registry.h"

#include "core/os/file_access.h"
#include "modules/serialization/json_deserializer.h"
#include "modules/serialization/json_serializer.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace rover
{

    AssetRegistry& AssetRegistry::get()
    {
        static AssetRegistry instance;
        return instance;
    }

    AssetID AssetRegistry::register_asset(AssetKind                kind,
                                          std::string              virtual_path,
                                          std::string              source_path,
                                          std::vector<std::string> dependencies)
    {
        auto pit = by_path_.find(virtual_path);
        if (pit != by_path_.end())
        {
            // Already registered -- patch metadata in place so callers refresh
            // the source_path when re-importing.
            auto& entry        = by_id_[pit->second];
            entry.kind         = kind;
            entry.source_path  = std::move(source_path);
            entry.dependencies = std::move(dependencies);
            return pit->second;
        }

        if (virtual_path.empty() || next_id_ >= static_cast<AssetID>(std::numeric_limits<i64>::max()))
        {
            return INVALID_ASSET_ID;
        }
        AssetEntry entry{};
        entry.id           = next_id_++;
        entry.kind         = kind;
        entry.virtual_path = std::move(virtual_path);
        entry.source_path  = std::move(source_path);
        entry.dependencies = std::move(dependencies);

        const AssetID id             = entry.id;
        by_path_[entry.virtual_path] = id;
        by_id_[id]                   = std::move(entry);
        return id;
    }

    bool AssetRegistry::unregister(AssetID id)
    {
        auto it = by_id_.find(id);
        if (it == by_id_.end())
        {
            return false;
        }
        by_path_.erase(it->second.virtual_path);
        by_id_.erase(it);
        return true;
    }

    const AssetEntry* AssetRegistry::find(AssetID id) const
    {
        auto it = by_id_.find(id);
        return it == by_id_.end() ? nullptr : &it->second;
    }

    AssetID AssetRegistry::find_id(const std::string& virtual_path) const
    {
        auto it = by_path_.find(virtual_path);
        return it == by_path_.end() ? INVALID_ASSET_ID : it->second;
    }

    void AssetRegistry::clear()
    {
        by_path_.clear();
        by_id_.clear();
        next_id_ = 1;
    }

    bool AssetRegistry::save(const std::string& path) const
    {
        std::vector<AssetID> ids;
        for (const auto& [id, entry] : by_id_)
        {
            ids.push_back(id);
        }
        std::sort(ids.begin(), ids.end());
        VariantArray assets;
        for (auto id : ids)
        {
            const auto&  entry = by_id_.at(id);
            VariantArray dependencies;
            for (const auto& dependency : entry.dependencies)
            {
                dependencies.emplace_back(dependency);
            }
            assets.emplace_back(VariantDict{{"id", Variant{static_cast<i64>(id)}},
                                            {"kind", Variant{static_cast<i64>(entry.kind)}},
                                            {"path", Variant{entry.virtual_path}},
                                            {"source", Variant{entry.source_path}},
                                            {"dependencies", Variant{std::move(dependencies)}}});
        }
        JsonSerializer json;
        json.write_variant(Variant{VariantDict{{"version", Variant{i64{1}}}, {"assets", Variant{std::move(assets)}}}});
        return FileAccess::write_text_file(path, json.take_output());
    }

    bool AssetRegistry::load(const std::string& path)
    {
        JsonDeserializer json;
        if (!json.load(FileAccess::read_text_file(path)) || json.root().type() != Variant::Type::Dictionary)
        {
            return false;
        }
        const auto& root    = json.root().as_dict();
        const auto  version = root.find("version");
        const auto  assets  = root.find("assets");
        if (version == root.end() || version->second.type() != Variant::Type::Int || version->second.as_int() != 1 ||
            assets == root.end() || assets->second.type() != Variant::Type::Array)
        {
            return false;
        }
        std::unordered_map<AssetID, AssetEntry>  by_id;
        std::unordered_map<std::string, AssetID> by_path;
        AssetID                                  next = 1;
        for (const auto& value : assets->second.as_array())
        {
            if (value.type() != Variant::Type::Dictionary)
            {
                return false;
            }
            const auto& item  = value.as_dict();
            auto        field = [&](const char* key, Variant::Type type) -> const Variant* {
                auto it = item.find(key);
                return it != item.end() && it->second.type() == type ? &it->second : nullptr;
            };
            const auto* id           = field("id", Variant::Type::Int);
            const auto* kind         = field("kind", Variant::Type::Int);
            const auto* name         = field("path", Variant::Type::String);
            const auto* source       = field("source", Variant::Type::String);
            const auto* dependencies = field("dependencies", Variant::Type::Array);
            if (!id || id->as_int() <= 0 || id->as_int() == std::numeric_limits<i64>::max() || !kind ||
                kind->as_int() < 0 || kind->as_int() > static_cast<i64>(AssetKind::Shader) || !name ||
                name->as_string().empty() || !source || !dependencies)
            {
                return false;
            }
            AssetEntry entry{static_cast<AssetID>(id->as_int()),
                             static_cast<AssetKind>(kind->as_int()),
                             name->as_string(),
                             source->as_string(),
                             {}};
            for (const auto& dependency : dependencies->as_array())
            {
                if (dependency.type() != Variant::Type::String)
                {
                    return false;
                }
                entry.dependencies.push_back(dependency.as_string());
            }
            if (!by_path.emplace(entry.virtual_path, entry.id).second || !by_id.emplace(entry.id, entry).second)
            {
                return false;
            }
            next = std::max(next, entry.id + 1);
        }
        by_id_   = std::move(by_id);
        by_path_ = std::move(by_path);
        next_id_ = next;
        return true;
    }

} // namespace rover
