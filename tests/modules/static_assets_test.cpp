#include "core/os/file_access.h"
#include "modules/scene/world.h"
#include "modules/serialization/asset_paths.h"
#include "modules/serialization/asset_registry.h"
#include "modules/serialization/gltf_importer.h"
#include "modules/serialization/image_decoder.h"
#include "modules/serialization/mesh_asset_cache.h"
#include "modules/serialization/scene_serializer.h"
#include "platform/linux/file_access_linux.h"
#include "tests/mocks/mock_resource_graphics_device.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <limits>

using namespace rover;

namespace
{
    const auto        root     = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
    const auto        fixtures = root / "tests/fixtures/assets";
    const std::string bag      = "engine://models/3D_Retro_World 0.01/GLTF/Props/Camp/Bag.glb";

    struct TemporaryAssets
    {
        std::filesystem::path path;

        TemporaryAssets()
        {
            FileAccess::set_factory(&create_file_access_linux);
            auto pattern = (std::filesystem::temp_directory_path() / "rover_assets_XXXXXX").string();
            if (auto* result = mkdtemp(pattern.data()))
            {
                path = result;
            }
            REQUIRE(!path.empty());
            for (const auto& entry : std::filesystem::directory_iterator(fixtures))
            {
                std::filesystem::copy_file(entry.path(), path / entry.path().filename());
            }
        }

        ~TemporaryAssets()
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
            AssetRegistry::get().clear();
        }

        std::string file(const char* name) const { return (path / name).string(); }

        std::string change(const std::string& before, const std::string& after)
        {
            auto       text   = FileAccess::read_text_file(file("triangle.gltf"));
            const auto offset = text.find(before);
            REQUIRE(offset != std::string::npos);
            text.replace(offset, before.size(), after);
            REQUIRE(FileAccess::write_text_file(file("triangle.gltf"), text));
            return file("triangle.gltf");
        }
    };

    void two_instances(World& world, const std::string& path)
    {
        for (int i = 0; i < 2; ++i)
        {
            world.add_component<MeshComponent>(world.create_entity()).mesh_asset = path;
        }
    }
} // namespace

TEST_CASE("AssetPaths: normalized engine/project URIs stay within their roots")
{
    AssetPaths  paths{"/engine/assets", "/project/assets"};
    std::string result;
    REQUIRE(paths.normalize("engine://models/folder/../bag.glb", result));
    CHECK(result == "engine://models/bag.glb");
    REQUIRE(paths.resolve(result, result));
    CHECK(result == "/engine/assets/models/bag.glb");
    REQUIRE(paths.resolve("res://textures/color.png", result));
    CHECK(result == "/project/assets/textures/color.png");
    CHECK_FALSE(paths.resolve("engine://../../etc/passwd", result));
    CHECK_FALSE(paths.resolve("res:///absolute.glb", result));
    CHECK_FALSE(paths.resolve("http://model.glb", result));
    CHECK_FALSE(paths.resolve("builtin://meshes/cube", result));
    CHECK_FALSE(paths.normalize(std::string("engine://a\0b", 12), result));
}

TEST_CASE("AssetRegistry: disk snapshots preserve IDs and dependencies, failed loads preserve state")
{
    TemporaryAssets temporary;
    auto&           registry = AssetRegistry::get();
    registry.clear();
    const auto image = registry.register_asset(AssetKind::Texture, "res://image.png", "source.png");
    const auto model = registry.register_asset(AssetKind::Mesh, "res://model.glb", "source.glb", {"res://image.png"});
    REQUIRE(registry.save(temporary.file("registry.json")));
    registry.clear();
    REQUIRE(registry.load(temporary.file("registry.json")));
    CHECK(registry.find_id("res://model.glb") == model);
    REQUIRE(registry.find(image));
    CHECK(registry.find(model)->dependencies == std::vector<std::string>{"res://image.png"});
    CHECK(registry.register_asset(AssetKind::Scene, "res://scene.rscene") > model);
    REQUIRE(FileAccess::write_text_file(temporary.file("bad.json"), R"({"version":1,"assets":[{"id":0}]})"));
    CHECK_FALSE(registry.load(temporary.file("bad.json")));
    CHECK(registry.find_id("res://model.glb") == model);
    CHECK(registry.size() == 3);
}

TEST_CASE("ImageDecoder: RGBA PNG and RGB JPEG decode to sRGB RGBA without flipping rows")
{
    TemporaryAssets temporary;
    TextureData     image;
    std::string     error;
    auto            bytes = FileAccess::read_text_file(temporary.file("checker.png"));
    REQUIRE(decode_color_image({reinterpret_cast<const u8*>(bytes.data()), bytes.size()}, image, error));
    CHECK(image.width == 2);
    CHECK(image.height == 2);
    CHECK(image.format == Format::R8G8B8A8_SRGB);
    CHECK(image.pixels == std::vector<u8>{255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255});
    bytes = FileAccess::read_text_file(temporary.file("color.jpg"));
    REQUIRE(decode_color_image({reinterpret_cast<const u8*>(bytes.data()), bytes.size()}, image, error));
    CHECK(image.width == 2);
    CHECK(image.pixels[3] == 255);
    CHECK(image.pixels[0] > 180);
    CHECK(image.pixels[1] < 60);
    const auto previous = image.pixels;
    CHECK_FALSE(decode_color_image({}, image, error));
    CHECK(image.pixels == previous);
}

TEST_CASE("GltfImporter: selected scene transforms and shared primitives retain material and image data")
{
    TemporaryAssets temporary;
    SUBCASE("indexed with normals") {}
    SUBCASE("generated normals")
    {
        temporary.change("\"NORMAL\": 1,", "");
    }
    SUBCASE("generated indices")
    {
        temporary.change("\"indices\": 3,", "");
    }
    ModelData   model;
    std::string error;
    REQUIRE_MESSAGE(GltfImporter::load(temporary.file("triangle.gltf"), model, error, temporary.path.string()), error);
    REQUIRE(model.geometry.size() == 1);
    CHECK(model.geometry[0].vertices.size() == 3);
    CHECK(model.geometry[0].indices == std::vector<u32>{0, 1, 2});
    CHECK(model.geometry[0].vertices[0].normal == Vector3{0, 0, 1});
    REQUIRE(model.surfaces.size() == 2);
    CHECK(model.surfaces[0].geometry == model.surfaces[1].geometry);
    CHECK(model.surfaces[0].transform(3, 0) == doctest::Approx(1));
    CHECK(model.surfaces[0].transform(3, 2) == doctest::Approx(4));
    CHECK(model.surfaces[1].transform(3, 0) == doctest::Approx(3));
    CHECK(model.surfaces[1].transform.determinant() == doctest::Approx(-2));
    REQUIRE(model.materials.size() == 1);
    CHECK(model.materials[0].base_color.x() == doctest::Approx(0.5));
    CHECK(model.materials[0].sampler.min_filter == Filter::Nearest);
    CHECK(model.materials[0].sampler.address_u == SamplerAddressMode::ClampToEdge);
    CHECK(model.materials[0].sampler.address_v == SamplerAddressMode::MirroredRepeat);
    REQUIRE(model.images.size() == 1);
    CHECK(model.images[0].width == 2);
    CHECK(model.dependencies.size() == 3);
}

TEST_CASE("GltfImporter: malformed storage, references and unsupported features fail without replacing output")
{
    TemporaryAssets temporary;
    ModelData       model;
    model.geometry.resize(1);
    std::string error;
    SUBCASE("zero accessor count")
    {
        temporary.change("\"count\": 3", "\"count\": 0");
    }
    SUBCASE("accessor count overflow")
    {
        temporary.change("\"count\": 3", "\"count\": 18446744073709551615");
    }
    SUBCASE("view offset overflow")
    {
        temporary.change("\"byteOffset\": 0", "\"byteOffset\": 18446744073709551615");
    }
    SUBCASE("invalid index")
    {
        auto bytes = FileAccess::read_text_file(temporary.file("triangle.bin"));
        bytes[96]  = 99;
        REQUIRE(FileAccess::write_text_file(temporary.file("triangle.bin"), bytes));
    }
    SUBCASE("missing texture")
    {
        std::filesystem::remove(temporary.file("checker.png"));
    }
    SUBCASE("broken texture")
    {
        REQUIRE(FileAccess::write_text_file(temporary.file("checker.png"), "broken image"));
    }
    SUBCASE("NUL in image URI")
    {
        temporary.change("checker.png", "checker.png%00ignored");
    }
    SUBCASE("sparse accessor")
    {
        temporary.change(
            "\"bufferView\": 0",
            R"("bufferView":0,"sparse":{"count":1,"indices":{"bufferView":3,"componentType":5123},"values":{"bufferView":0}})");
    }
    SUBCASE("unsupported required extension")
    {
        temporary.change("\"asset\":", "\"extensionsRequired\":[\"EXT_not_supported\"],\"asset\":");
    }
    SUBCASE("transparent material")
    {
        temporary.change("\"pbrMetallicRoughness\":", "\"alphaMode\":\"BLEND\",\"pbrMetallicRoughness\":");
    }
    SUBCASE("cycle")
    {
        temporary.change("\"children\": [", "\"children\": [0,");
    }
    SUBCASE("escaping dependency")
    {
        temporary.change("checker.png", "../outside.png");
    }
    CHECK_FALSE(GltfImporter::load(temporary.file("triangle.gltf"), model, error, temporary.path.string()));
    CHECK_FALSE(error.empty());
    CHECK(model.geometry.size() == 1);
    CHECK(model.surfaces.empty());
}

TEST_CASE("GltfImporter: real Bag and Gas_Pump GLB contain embedded textures and distinct material surfaces")
{
    FileAccess::set_factory(&create_file_access_linux);
    const auto  base = root / "main/builtin_assets/models/3D_Retro_World 0.01/GLTF";
    ModelData   model;
    std::string error;
    REQUIRE_MESSAGE(GltfImporter::load((base / "Props/Camp/Bag.glb").string(), model, error), error);
    REQUIRE(model.geometry.size() == 1);
    CHECK(model.geometry[0].vertex_count() == 355);
    CHECK(model.geometry[0].index_count() == 1332);
    CHECK(model.images.size() == 1);
    REQUIRE_MESSAGE(GltfImporter::load((base / "Props/Gas_Station/Gas_Pump.glb").string(), model, error), error);
    CHECK(model.geometry.size() == 2);
    CHECK(model.materials.size() == 2);
    CHECK(model.images.size() == 2);
    REQUIRE(model.surfaces.size() == 2);
    CHECK(model.surfaces[0].material != model.surfaces[1].material);
}

TEST_CASE("MeshAssetCache: scene roundtrip restores two instances sharing model buffers and textures")
{
    TemporaryAssets temporary;
    World           source;
    two_instances(source, bag);
    REQUIRE(SceneSerializer::save_json(source, temporary.file("scene.rscene")));
    REQUIRE(SceneSerializer::save_binary(source, temporary.file("scene.rbin")));
    const auto json = FileAccess::read_text_file(temporary.file("scene.rscene"));
    CHECK(json.find("vertex_buffer") == std::string::npos);
    CHECK(json.find("albedo_texture") == std::string::npos);
    for (bool binary : {false, true})
    {
        World restored;
        REQUIRE((binary ? SceneSerializer::load_binary(temporary.file("scene.rbin"), restored)
                        : SceneSerializer::load_json(temporary.file("scene.rscene"), restored)));
        MockResourceGraphicsDevice device;
        {
            MeshAssetCache cache(device, {(root / "main/builtin_assets").string(), "."});
            REQUIRE(cache.resolve(restored));
            CHECK(cache.size() == 1);
            CHECK(device.buffers.size() == 2);
            CHECK(device.textures.size() == 1);
            BufferHandle  vertex = 0;
            TextureHandle image  = 0;
            restored.each<MeshComponent>([&](auto, const MeshComponent& component) {
                REQUIRE(component.surfaces.size() == 1);
                const auto& surface = component.surfaces[0];
                if (!vertex)
                {
                    vertex = surface.vertex_buffer;
                    image  = surface.albedo_texture;
                }
                CHECK(surface.vertex_buffer == vertex);
                CHECK(surface.albedo_texture == image);
                CHECK(surface.albedo_texture != INVALID_HANDLE);
            });
        }
        CHECK(device.live.empty());
    }
}

TEST_CASE("MeshAssetCache: each failed GPU allocation rolls back the model and leaves World unchanged")
{
    TemporaryAssets temporary;
    for (u64 fail_at : {1, 2, 3, 4})
    {
        World world;
        two_instances(world, bag);
        MockResourceGraphicsDevice device;
        device.fail_at = fail_at;
        {
            MeshAssetCache cache(device, {(root / "main/builtin_assets").string(), "."});
            CHECK_FALSE(cache.resolve(world));
            CHECK(cache.size() == 0);
            CHECK(device.live.empty());
            world.each<MeshComponent>([&](auto, const MeshComponent& mesh) {
                CHECK(mesh.vertex_buffer == INVALID_HANDLE);
                CHECK(mesh.surfaces.empty());
            });
            device.fail_at = 0;
            REQUIRE(cache.resolve(world));
            CHECK(cache.size() == 1);
        }
        CHECK(device.live.empty());
    }
}

TEST_CASE("MeshAssetCache: model nodes share geometry and custom sampler failure rolls back")
{
    TemporaryAssets temporary;
    World           world;
    two_instances(world, "res://triangle.gltf");
    MockResourceGraphicsDevice device;
    {
        MeshAssetCache cache(device, {".", temporary.path.string()});
        device.fail_at = 5; // VB, IB, texture, default sampler, custom material sampler.
        CHECK_FALSE(cache.resolve(world));
        CHECK(device.live.empty());
        device.fail_at = 0;
        REQUIRE(cache.resolve(world));
        CHECK(device.buffers.size() == 2);
        CHECK(device.textures.size() == 1);
        world.each<MeshComponent>([&](auto, const MeshComponent& mesh) {
            REQUIRE(mesh.surfaces.size() == 2);
            CHECK(mesh.surfaces[0].vertex_buffer == mesh.surfaces[1].vertex_buffer);
            CHECK(mesh.surfaces[0].albedo_sampler == mesh.surfaces[1].albedo_sampler);
            CHECK(mesh.surfaces[0].local_transform != mesh.surfaces[1].local_transform);
        });
    }
    CHECK(device.live.empty());
}
