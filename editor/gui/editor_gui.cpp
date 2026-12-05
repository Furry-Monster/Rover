#include "editor/gui/editor_gui.h"

#include "editor/gui/scene_document.h"
#include "editor/viewport/editor_camera.h"
#include "editor/viewport/viewport_input.h"
#include "modules/scene/components/hierarchy_component.h"
#include "modules/scene/components/name_component.h"
#include "modules/scene/scene_tree.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

namespace rover
{
    EditorGui::EditorGui()
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
        // Keep launch independent of the current directory and reproducible for regressions.
        io.IniFilename = nullptr;
        ImGui::StyleColorsDark();
    }

    EditorGui::~EditorGui()
    {
        ImGui::DestroyContext();
    }

    void EditorGui::save(SceneDocument& document)
    {
        status_ = document.save() ? "Scene saved" : "Save failed; changes are still unsaved";
    }

    void EditorGui::focus_selected(SceneDocument& document, EditorCamera& camera)
    {
        const auto entity = document.selected();
        if (entity == entt::null)
        {
            return;
        }
        const auto    matrix = SceneTree::world_matrix(document.world(), entity);
        const Vector3 center{matrix(3, 0), matrix(3, 1), matrix(3, 2)};
        const auto    scale = std::max({Vector3{matrix(0, 0), matrix(0, 1), matrix(0, 2)}.length(),
                                        Vector3{matrix(1, 0), matrix(1, 1), matrix(1, 2)}.length(),
                                        Vector3{matrix(2, 0), matrix(2, 1), matrix(2, 2)}.length(),
                                        0.2f});
        camera.focus(center, scale);
    }

    void EditorGui::scene_tree(SceneDocument& document)
    {
        if (ImGui::Begin("Scene Tree"))
        {
            auto&                        world = document.world();
            std::vector<World::EntityId> entities;
            for (auto [entity] : world.registry().storage<World::EntityId>().each())
            {
                entities.push_back(entity);
            }
            std::sort(entities.begin(), entities.end(), [](auto a, auto b) {
                return entt::to_integral(a) < entt::to_integral(b);
            });
            std::unordered_set<World::EntityId> visited;
            const auto                          draw_entity = [&](auto&& self, World::EntityId entity) -> void {
                if (!world.valid(entity) || !visited.insert(entity).second)
                {
                    return;
                }
                const auto* name     = world.get_component<NameComponent>(entity);
                const auto* children = world.get_component<ChildrenComponent>(entity);
                auto        flags    = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
                if (!children || children->children.empty())
                {
                    flags |= ImGuiTreeNodeFlags_Leaf;
                }
                if (document.selected() == entity)
                {
                    flags |= ImGuiTreeNodeFlags_Selected;
                }
                ImGui::PushID(static_cast<int>(entt::to_integral(entity)));
                const bool open =
                    ImGui::TreeNodeEx("entity", flags, "%s", name ? name->name.c_str() : "Unnamed entity");
                if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
                {
                    document.select(entity);
                }
                if (open)
                {
                    if (children)
                    {
                        for (auto child : children->children)
                        {
                            self(self, child);
                        }
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            };
            for (auto entity : entities)
            {
                const auto* parent = world.get_component<ParentComponent>(entity);
                if (!parent || !world.valid(parent->parent))
                {
                    draw_entity(draw_entity, entity);
                }
            }
            if (entities.empty())
            {
                ImGui::TextDisabled("Scene is empty");
            }
        }
        ImGui::End();
    }

    void EditorGui::inspector(SceneDocument& document, EditorCamera& camera)
    {
        if (ImGui::Begin("Inspector"))
        {
            const auto selected = document.selected();
            if (selected == entt::null)
            {
                ImGui::TextDisabled("Select an entity in Scene Tree");
            }
            else
            {
                ImGui::PushID(static_cast<int>(entt::to_integral(selected)));
                const auto*       name = document.world().get_component<NameComponent>(selected);
                std::vector<char> buffer(std::max<usize>(1024, name ? name->name.size() + 256 : 1024), '\0');
                if (name)
                {
                    std::copy(name->name.begin(), name->name.end(), buffer.begin());
                }
                if (ImGui::InputText("Name", buffer.data(), buffer.size()))
                {
                    document.rename_selected(buffer.data());
                }
                if (ImGui::Button("Focus selected"))
                {
                    focus_selected(document, camera);
                }
                if (const auto* transform = document.world().get_component<TransformComponent>(selected))
                {
                    ImGui::SeparatorText("Local Transform");
                    auto  edited = *transform;
                    float position[]{edited.position.x(), edited.position.y(), edited.position.z()};
                    float rotation[]{
                        edited.rotation.x(), edited.rotation.y(), edited.rotation.z(), edited.rotation.w()};
                    float scale[]{edited.scale.x(), edited.scale.y(), edited.scale.z()};
                    bool  changed = ImGui::DragFloat3("Position", position, 0.05f);
                    changed |= ImGui::DragFloat4("Rotation (xyzw)", rotation, 0.005f);
                    changed |= ImGui::DragFloat3("Scale", scale, 0.01f);
                    if (changed)
                    {
                        edited.position = {position[0], position[1], position[2]};
                        edited.rotation = {rotation[3], rotation[0], rotation[1], rotation[2]};
                        edited.scale    = {scale[0], scale[1], scale[2]};
                        if (!document.transform_selected(edited))
                        {
                            status_ = "Transform requires finite values and a nonzero quaternion";
                        }
                    }
                }
                ImGui::PopID();
            }
        }
        ImGui::End();
    }

    void EditorGui::draw(SceneDocument&                      document,
                         EditorCamera&                       camera,
                         ViewportInput&                      input,
                         const std::function<u64(u32, u32)>& image)
    {
        bool save_requested = false;
        if (ImGui::BeginMainMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("Save", "Ctrl+S"))
                {
                    save_requested = true;
                }
                if (ImGui::MenuItem("Exit"))
                {
                    request_close();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View"))
            {
                if (ImGui::MenuItem("Reset layout"))
                {
                    layout_ = true;
                }
                ImGui::EndMenu();
            }
            ImGui::Text("%s%s", document.path().c_str(), document.dirty() ? " *" : "");
            if (!status_.empty())
            {
                ImGui::TextDisabled(" | %s", status_.c_str());
            }
            ImGui::EndMainMenuBar();
        }
        if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false))
        {
            save_requested = true;
        }
        const auto dock = ImGui::GetID("RoverDockSpace");
        if (layout_)
        {
            ImGui::DockBuilderRemoveNode(dock);
            ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodeSize(dock, ImGui::GetMainViewport()->WorkSize);
            ImGui::DockBuilderSetNodePos(dock, ImGui::GetMainViewport()->WorkPos);
            ImGuiID center = dock, left = 0, right = 0;
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.20f, &left, &center);
            ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.30f, &right, &center);
            ImGui::DockBuilderDockWindow("Scene Tree", left);
            ImGui::DockBuilderDockWindow("Inspector", right);
            ImGui::DockBuilderDockWindow("Scene", center);
            ImGui::DockBuilderFinish(dock);
            layout_ = false;
        }
        ImGui::DockSpaceOverViewport(dock, ImGui::GetMainViewport());
        scene_tree(document);
        inspector(document, camera);
        bool visible = ImGui::Begin("Scene");
        if (visible)
        {
            ImGui::TextDisabled("Alt+LMB orbit | MMB pan | RMB+WASD fly | P projection | F focus");
            const auto  size   = ImGui::GetContentRegionAvail();
            const auto  origin = ImGui::GetCursorScreenPos();
            const auto& io     = ImGui::GetIO();
            if (size.x >= 1 && size.y >= 1)
            {
                width_  = static_cast<u32>(std::max(1.0f, std::floor(size.x * io.DisplayFramebufferScale.x)));
                height_ = static_cast<u32>(std::max(1.0f, std::floor(size.y * io.DisplayFramebufferScale.y)));
                const auto texture = image(width_, height_);
                if (texture)
                {
                    ImGui::Image(static_cast<ImTextureID>(texture), size);
                }
                if (ImGui::IsItemClicked())
                {
                    ImGui::SetWindowFocus();
                }
                const bool popup_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
                const bool focused    = ImGui::IsWindowFocused() && !popup_open;
                // SDL events use window-local logical coordinates.
                const auto main_position = ImGui::GetMainViewport()->Pos;
                input.set_region(origin.x - main_position.x,
                                 origin.y - main_position.y,
                                 popup_open ? 0.0f : size.x,
                                 popup_open ? 0.0f : size.y,
                                 focused,
                                 io.WantTextInput);
                camera.set_viewport(static_cast<u32>(size.x), static_cast<u32>(size.y));
                if (focused && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F, false))
                {
                    focus_selected(document, camera);
                }
            }
            else
            {
                visible = false;
            }
        }
        if (!visible)
        {
            input.set_region(0, 0, 0, 0, false, false);
        }
        ImGui::End();
        if (save_requested)
        {
            save(document);
        }
        if (close_requested_)
        {
            close_requested_ = false;
            if (document.dirty())
            {
                ImGui::OpenPopup("Unsaved changes");
            }
            else
            {
                exit_ = true;
            }
        }
        if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            input.set_region(0, 0, 0, 0, false, true);
            ImGui::TextUnformatted("Save scene changes before closing?");
            if (ImGui::Button("Save and close"))
            {
                save(document);
                if (!document.dirty())
                {
                    exit_ = true;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard"))
            {
                exit_ = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }
} // namespace rover
