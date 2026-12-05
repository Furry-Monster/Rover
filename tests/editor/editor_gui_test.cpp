#ifdef ROVER_TEST_EDITOR_VIEWPORT
    #include "editor/gui/editor_gui.h"
    #include "editor/gui/scene_document.h"
    #include "editor/viewport/editor_camera.h"
    #include "editor/viewport/viewport_input.h"
    #include "modules/scene/components/name_component.h"
    #include "modules/serialization/scene_serializer.h"
    #include "platform/linux/file_access_linux.h"

    #include <doctest/doctest.h>
    #include <imgui.h>
    #include <imgui_internal.h>

    #include <cstdlib>
    #include <filesystem>

using namespace rover;

TEST_CASE("EditorGui: Dock panels select and rename an entity, keyboard save persists, dirty close can cancel")
{
    FileAccess::set_factory(&create_file_access_linux);
    auto  pattern   = (std::filesystem::temp_directory_path() / "rover_gui_XXXXXX").string();
    auto* directory = mkdtemp(pattern.data());
    REQUIRE(directory != nullptr);

    struct Cleanup
    {
        std::filesystem::path directory;

        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove_all(directory, error);
        }
    } cleanup{directory};

    World      world;
    const auto entity = world.create_entity();
    world.add_component<NameComponent>(entity, "Cube");
    world.add_component<TransformComponent>(entity);
    SceneDocument document(world, (cleanup.directory / "scene.rscene").string());
    EventBus      platform, events;
    EditorCamera  camera(events);
    REQUIRE(camera.initialize(Mat4::identity(), {}, 5));
    ViewportInput input(platform, events);
    EditorGui     gui;
    auto&         io          = ImGui::GetIO();
    io.DisplaySize            = {1280, 720};
    io.DeltaTime              = 1.0f / 60;
    unsigned char* pixels     = nullptr;
    int            font_width = 0, font_height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &font_width, &font_height);
    io.Fonts->SetTexID(1);
    const auto frame = [&] {
        ImGui::NewFrame();
        gui.draw(document, camera, input, [](u32 width, u32 height) -> u64 {
            CHECK(width > 100);
            CHECK(height > 100);
            return 42;
        });
        ImGui::Render();
        CHECK(ImGui::GetDrawData()->TotalVtxCount > 0);
    };
    for (int i = 0; i < 3; ++i)
    {
        frame();
    }
    auto* tree      = ImGui::FindWindowByName("Scene Tree");
    auto* inspector = ImGui::FindWindowByName("Inspector");
    auto* scene     = ImGui::FindWindowByName("Scene");
    REQUIRE(tree != nullptr);
    REQUIRE(inspector != nullptr);
    REQUIRE(scene != nullptr);
    CHECK(tree->DockId != 0);
    CHECK(inspector->DockId != 0);
    CHECK(scene->DockId != 0);
    const auto click = [&](ImVec2 position) {
        io.AddMousePosEvent(position.x, position.y);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
    };
    click({tree->DC.CursorStartPos.x + 45, tree->DC.CursorStartPos.y + 7});
    REQUIRE(document.selected() == entity);
    click({inspector->DC.CursorStartPos.x + 40, inspector->DC.CursorStartPos.y + 7});
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_A, true);
    frame();
    io.AddKeyEvent(ImGuiKey_A, false);
    frame();
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frame();
    io.AddInputCharactersUTF8("Renamed cube");
    frame();
    frame();
    CHECK(world.get_component<NameComponent>(entity)->name == "Renamed cube");
    CHECK(document.dirty());
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_S, true);
    frame();
    io.AddKeyEvent(ImGuiKey_S, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frame();
    CHECK_FALSE(document.dirty());
    World loaded;
    REQUIRE(SceneSerializer::load_json(document.path(), loaded));
    bool found = false;
    loaded.each<NameComponent>([&](auto, const NameComponent& name) { found |= name.name == "Renamed cube"; });
    CHECK(found);
    // Ctrl-click the first Position field to enter an exact local coordinate.
    const auto position_field =
        ImVec2{inspector->DC.CursorStartPos.x + 20,
               inspector->DC.CursorStartPos.y + 3 * (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y) + 7};
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    frame();
    click(position_field);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frame();
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_A, true);
    frame();
    io.AddKeyEvent(ImGuiKey_A, false);
    frame();
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frame();
    io.AddInputCharactersUTF8("2.5");
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    frame();
    CHECK(world.get_component<TransformComponent>(entity)->position.x() == doctest::Approx(2.5f));
    CHECK(document.dirty());
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_S, true);
    frame();
    io.AddKeyEvent(ImGuiKey_S, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frame();
    REQUIRE_FALSE(document.dirty());
    REQUIRE(SceneSerializer::load_json(document.path(), loaded));
    loaded.each<TransformComponent>(
        [](auto, const TransformComponent& value) { CHECK(value.position.x() == doctest::Approx(2.5f)); });
    REQUIRE(document.rename_selected("Unsaved"));
    gui.request_close();
    frame();
    CHECK_FALSE(gui.should_exit());
    CHECK_FALSE(GImGui->OpenPopupStack.empty());
    frame();
    const auto* popup = ImGui::FindWindowByName("Unsaved changes");
    REQUIRE(popup != nullptr);
    const auto& style    = ImGui::GetStyle();
    const float cancel_x = popup->DC.CursorStartPos.x + ImGui::CalcTextSize("Save and close").x +
                           ImGui::CalcTextSize("Discard").x + ImGui::CalcTextSize("Cancel").x * 0.5f +
                           style.FramePadding.x * 5 + style.ItemSpacing.x * 2;
    const float cancel_y =
        popup->DC.CursorStartPos.y + ImGui::GetTextLineHeight() + style.ItemSpacing.y + ImGui::GetFrameHeight() * 0.5f;
    click({cancel_x, cancel_y});
    CHECK(GImGui->OpenPopupStack.empty());
    CHECK_FALSE(gui.should_exit());
    CHECK(document.dirty());
}
#endif
