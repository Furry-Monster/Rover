#include "editor/gui/scene_document.h"

#include "core/log/log.h"
#include "modules/scene/components/name_component.h"
#include "modules/serialization/scene_serializer.h"

#include <cmath>
#include <filesystem>
#include <utility>

namespace rover
{
    SceneDocument::SceneDocument(World& world, std::string path) : world_(world), path_(std::move(path)) {}

    World::EntityId SceneDocument::selected() const
    {
        return world_.valid(selected_) ? selected_ : entt::null;
    }

    void SceneDocument::select(World::EntityId entity)
    {
        selected_ = world_.valid(entity) ? entity : entt::null;
    }

    bool SceneDocument::rename_selected(const std::string& name)
    {
        if (selected() == entt::null || name.find('\0') != std::string::npos)
        {
            return false;
        }
        const auto* previous = world_.get_component<NameComponent>(selected_);
        if (!previous || previous->name != name)
        {
            world_.add_component<NameComponent>(selected_, name);
            dirty_ = true;
        }
        return true;
    }

    bool SceneDocument::transform_selected(const TransformComponent& transform)
    {
        auto*      current = selected() == entt::null ? nullptr : world_.get_component<TransformComponent>(selected_);
        const auto finite  = [](const Vector3& v) {
            return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
        };
        const auto& q = transform.rotation;
        if (!current || !finite(transform.position) || !finite(transform.scale) || !std::isfinite(q.x()) ||
            !std::isfinite(q.y()) || !std::isfinite(q.z()) || !std::isfinite(q.w()) ||
            !std::isfinite(q.length_squared()) || q.length_squared() < 1e-8f)
        {
            return false;
        }
        auto normalized     = transform;
        normalized.rotation = q.normalized();
        if (current->position != normalized.position || current->scale != normalized.scale ||
            current->rotation.x() != normalized.rotation.x() || current->rotation.y() != normalized.rotation.y() ||
            current->rotation.z() != normalized.rotation.z() || current->rotation.w() != normalized.rotation.w())
        {
            *current = normalized;
            dirty_   = true;
        }
        return true;
    }

    bool SceneDocument::save()
    {
        // Same-directory rename preserves the previous scene if writing fails.
        const auto temporary = path_ + ".rover-saving";
        if (!SceneSerializer::save_json(world_, temporary))
        {
            ROVER_LOG_ERROR("Editor: could not write scene '{}'", temporary);
            std::error_code cleanup_error;
            std::filesystem::remove(temporary, cleanup_error);
            return false;
        }
        std::error_code error;
        std::filesystem::rename(temporary, path_, error);
        if (error)
        {
            ROVER_LOG_ERROR("Editor: could not replace scene '{}': {}", path_, error.message());
            std::filesystem::remove(temporary, error);
            return false;
        }
        dirty_ = false;
        return true;
    }
} // namespace rover
