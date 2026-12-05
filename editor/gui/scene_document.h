#pragma once

#include "modules/scene/components/transform_component.h"
#include "modules/scene/world.h"

#include <string>

namespace rover
{
    class SceneDocument
    {
    public:
        SceneDocument(World& world, std::string path);

        [[nodiscard]] World& world() const { return world_; }

        [[nodiscard]] const std::string& path() const { return path_; }

        [[nodiscard]] bool dirty() const { return dirty_; }

        [[nodiscard]] World::EntityId selected() const;
        void                          select(World::EntityId entity);
        bool                          rename_selected(const std::string& name);
        bool                          transform_selected(const TransformComponent& transform);
        bool                          save();

    private:
        World&          world_;
        std::string     path_;
        World::EntityId selected_ = entt::null;
        bool            dirty_    = false;
    };
} // namespace rover
