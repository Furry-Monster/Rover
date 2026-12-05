#ifdef ROVER_TEST_EDITOR_VIEWPORT
    #include "editor/gui/scene_document.h"
    #include "modules/scene/components/hierarchy_component.h"
    #include "modules/scene/components/name_component.h"
    #include "modules/scene/scene_tree.h"
    #include "modules/serialization/scene_serializer.h"
    #include "platform/linux/file_access_linux.h"

    #include <doctest/doctest.h>

    #include <cstdlib>
    #include <filesystem>
    #include <limits>

using namespace rover;

namespace
{
    struct DocumentDirectory
    {
        std::string path;

        DocumentDirectory()
        {
            FileAccess::set_factory(&create_file_access_linux);
            auto pattern = (std::filesystem::temp_directory_path() / "rover_editor_XXXXXX").string();
            if (auto* directory = mkdtemp(pattern.data()))
            {
                path = directory;
            }
        }

        ~DocumentDirectory()
        {
            if (!path.empty())
            {
                std::error_code error;
                std::filesystem::remove_all(path, error);
            }
        }
    };
} // namespace

TEST_CASE("SceneDocument: selection invalidates across entity destruction and generation reuse")
{
    World         world;
    SceneDocument doc(world, "unused.rscene");
    const auto    entity = world.create_entity();
    doc.select(entity);
    CHECK(doc.selected() == entity);
    world.destroy_entity(entity);
    world.create_entity();
    CHECK(doc.selected() == entt::null);
    CHECK_FALSE(doc.rename_selected("stale"));
    CHECK_FALSE(doc.dirty());
}

TEST_CASE("SceneDocument: edited child transform and name survive atomic save and reload")
{
    DocumentDirectory directory;
    REQUIRE_FALSE(directory.path.empty());
    World      world;
    const auto parent = world.create_entity();
    world.add_component<NameComponent>(parent, "parent");
    world.add_component<TransformComponent>(parent).position = {10, 0, 0};
    const auto child                                         = world.create_entity();
    world.add_component<TransformComponent>(child);
    SceneTree::set_parent(world, child, parent);
    SceneDocument doc(world, directory.path + "/scene.rscene");
    doc.select(child);
    REQUIRE(doc.rename_selected("edited child"));
    TransformComponent transform;
    transform.position = {1, 2, 3};
    transform.scale    = {-2, 3, 4};
    transform.rotation = Quat::from_euler(0.2f, 0.3f, 0.4f);
    REQUIRE(doc.transform_selected(transform));
    CHECK(doc.dirty());
    CHECK(SceneTree::world_matrix(world, child)(3, 0) == doctest::Approx(11));
    REQUIRE(doc.save());
    CHECK_FALSE(doc.dirty());
    CHECK_FALSE(std::filesystem::exists(doc.path() + ".rover-saving"));
    World loaded;
    REQUIRE(SceneSerializer::load_json(doc.path(), loaded));
    bool found = false;
    loaded.each<NameComponent, TransformComponent>(
        [&](auto entity, const NameComponent& name, const TransformComponent& value) {
            if (name.name == "edited child")
            {
                found = true;
                CHECK(value.position == transform.position);
                CHECK(value.scale == transform.scale);
                CHECK(value.rotation.x() == doctest::Approx(transform.rotation.x()));
                CHECK(SceneTree::world_matrix(loaded, entity)(3, 0) == doctest::Approx(11));
            }
        });
    CHECK(found);
    REQUIRE(doc.transform_selected(transform));
    CHECK_FALSE(doc.dirty());
    REQUIRE(doc.rename_selected("edited child"));
    CHECK_FALSE(doc.dirty());
}

TEST_CASE("SceneDocument: invalid transforms and failed saves preserve state")
{
    DocumentDirectory directory;
    REQUIRE_FALSE(directory.path.empty());
    World      world;
    const auto entity = world.create_entity();
    world.add_component<TransformComponent>(entity);
    SceneDocument doc(world, directory.path + "/missing/scene.rscene");
    doc.select(entity);
    TransformComponent transform;
    transform.position.x() = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(doc.transform_selected(transform));
    transform          = {};
    transform.rotation = Quat{0, 0, 0, 0};
    CHECK_FALSE(doc.transform_selected(transform));
    CHECK_FALSE(doc.dirty());
    CHECK(world.get_component<TransformComponent>(entity)->position == Vector3{});
    REQUIRE(doc.rename_selected("unsaved"));
    CHECK_FALSE(doc.save());
    CHECK(doc.dirty());
    CHECK(world.get_component<NameComponent>(entity)->name == "unsaved");
}
#endif
