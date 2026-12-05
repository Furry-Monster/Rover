# Rover 引擎架构设计文档

本文说明 Rover 的分层、构建目标和注册流程。结构性变更先更新本文及相关 ADR，再修改代码。

---

## 1. 设计哲学

Rover 结合 Godot 的核心—服务—驱动分层和 Unity 的模块化组织，采用以下设计：

1. **依赖倒置 (Dependency Inversion)** —— `core` 定义抽象接口，`drivers` 实现接口，`services` 仅依赖抽象。具体绑定在 `main/` 完成。
2. **场景即模块** —— 场景管理位于 `modules/scene/`，支持 ECS（EnTT）与场景树共存或替换。
3. **双编辑器接口** —— `editor/gui/` 给人类用 ImGui 操作；`editor/cli/` 给 AI Agent 和脚本提供结构化命令。两者共享同一套编辑器基础设施。
4. **单一构建系统** —— 所有目标通过 CMake 装配，统一维护构建依赖。

---

## 2. 分层架构

```mermaid
graph BT
    L0["Layer 0 — vendor/<br/>SDL3, Vulkan(volk+VMA), ImGui,<br/>spdlog, EnTT, doctest, Slang"]
    L1["Layer 1 — core/<br/>类型/数学/分配器/事件/任务/时间/<br/>变体/对象模型 + 抽象接口"]
    L2D["Layer 2 — drivers/<br/>vulkan, d3d12, metal, ...<br/>实现 core 抽象接口"]
    L2P["Layer 2 — platform/<br/>linux, windows, mac, android, ios, web<br/>OS 入口、窗口、文件系统"]
    L3["Layer 3 — services/<br/>graphics, physics, audio, network<br/>重型单例系统，仅依赖抽象"]
    L4["Layer 4 — modules/<br/>scene, animation, particle, ui, ai, serialization<br/>可插拔功能模块"]
    L5["Layer 5 — editor/<br/>gui (ImGui) + cli (结构化命令)"]
    Main["main/ — 组合根<br/>装配抽象与具体绑定"]

    L1 --> L0
    L2D --> L1
    L2P --> L1
    L3 --> L1
    L3 -.->|"运行期通过抽象调用"| L2D
    L3 -.->|"通过 platform façade 调用"| L2P
    L4 --> L3
    L5 --> L4
    Main --> L5
    Main --> L2D
    Main --> L2P
```

层级编号意味着 **依赖方向**：编号越低依赖越少。任意层只能依赖编号更低的层（vendor 除外，编号 0 但不依赖任何 Rover 代码）。

### 2.1 各层职责速查表

| 层 | 职责 | 依赖与职责约束 |
|---|---|---|
| **vendor** | 引入第三方库，封装为 CMake target | 不放任何 Rover 业务代码 |
| **core** | 类型系统、数学、内存、事件、任务、变体、对象模型，**声明** `GraphicsDevice` 等抽象接口 | 不直接调用 Vulkan / SDL，不依赖 services / drivers |
| **drivers** | 实现 core 声明的设备抽象（GraphicsDevice 等） | 不调用 services，不感知场景 / 模块 |
| **platform** | 提供 OS 级入口、窗口、文件系统、时间源；通过 SDL3 抹平差异 | 不关心渲染细节 |
| **services** | 渲染、物理、音频、网络等重型单例系统；调用 core 的抽象接口 | 不直接 include 任何 driver 头文件 |
| **modules** | 场景、动画、粒子、UI、AI、序列化等可独立启停的功能 | 不应互相紧耦合（除非 `config.cmake` 显式声明依赖） |
| **editor** | 视觉编辑器 (gui) 与命令行编辑器 (cli) | 仅在 `ROVER_EDITOR=ON` 时构建 |
| **main** | `register_*_types()` 顺序调用、主循环驱动；**唯一**装配具体绑定的位置 | 不实现业务逻辑 |

---

## 3. 目录结构

```
Rover/
├── core/                       Layer 1
│   ├── allocator/              线性 / 池 / 栈 / Arena 分配器
│   ├── event/                  事件总线、信号槽、Delegate
│   ├── input/                  平台无关的输入事件载荷
│   ├── math/                   向量、矩阵、四元数、AABB、变换
│   ├── object/                 Object、ClassDB、反射
│   ├── task/                   Job system、Task graph、协程原语
│   ├── time/                   时钟、计时器、Δt、时间戳
│   ├── variant/                Variant 类型系统、Callable
│   ├── register_core_types.{h,cpp}
│   ├── typedefs.h
│   └── CMakeLists.txt          → rover_core (STATIC) / Rover::Core
│
├── drivers/                    Layer 2
│   ├── vulkan/                 Vulkan 后端
│   │   ├── register_types.{h,cpp}
│   │   └── CMakeLists.txt      → rover_driver_vulkan
│   ├── d3d12/                  (future)
│   ├── metal/                  (future)
│   ├── register_driver_types.{h,cpp}
│   └── CMakeLists.txt          → rover_drivers / Rover::Drivers
│
├── platform/                   Layer 2
│   ├── linux/                  X11 / Wayland，主入口
│   ├── windows/                Win32 (stub)
│   ├── mac/                    Cocoa (stub)
│   ├── android/                NativeActivity (stub)
│   ├── ios/                    UIApplicationMain (stub)
│   ├── web/                    Emscripten (stub)
│   ├── register_platform_apis.{h,cpp}
│   └── CMakeLists.txt          → rover_platform / Rover::Platform
│
├── services/                   Layer 3
│   ├── graphics/               GraphicsService、场景渲染、材质
│   ├── physics/                PhysicsService、碰撞、刚体
│   ├── audio/                  AudioService、混音、空间音频
│   ├── network/                NetworkService、传输、复制、RPC
│   ├── register_service_types.{h,cpp}
│   └── CMakeLists.txt          → rover_services / Rover::Services
│
├── modules/                    Layer 4
│   ├── scene/                  EnTT 世界、场景树
│   ├── animation/              骨骼动画、混合树、状态机
│   ├── particle/               GPU/CPU 粒子系统
│   ├── ui/                     UI 框架 (布局、控件、主题)
│   ├── ai/                     导航、行为树、黑板
│   ├── serialization/          资源格式、Asset 导入导出
│   ├── register_module_types.h
│   └── CMakeLists.txt          → rover_modules / Rover::Modules
│
├── editor/                     Layer 5
│   ├── viewport/               编辑相机、输入状态与鼠标捕获适配
│   ├── gui/                    ImGui 视觉编辑器
│   ├── cli/                    结构化命令行 (AI 友好)
│   ├── register_editor_types.{h,cpp}
│   └── CMakeLists.txt          → rover_editor / Rover::Editor
│
├── main/
│   ├── builtin_assets/         引擎内置资源（按资源类型组织）
│   │   └── scenes/demos/      九个 .rscene 示例场景（含静态 GLB）
│   ├── main.cpp                组合根
│   └── CMakeLists.txt          → rover (EXECUTABLE)
│
├── tests/
│   ├── main.cpp                doctest 入口
│   └── CMakeLists.txt          → rover_tests (EXECUTABLE)
│
├── docs/                       本文档
├── vendor/                     第三方库（不修改）
├── misc/cmake/                 构建支持
│   ├── RoverOptions.cmake      所有可配置开关
│   ├── RoverCompiler.cmake     编译器旗标 + Sanitizer
│   ├── RoverUtils.cmake        辅助函数
│   └── RoverVersion.h.in       版本头模板
│
├── CMakeLists.txt              根工程
├── .clangd / .clang-format / .clang-tidy / .editorconfig / .gitignore
```

---

## 4. CMake 目标依赖图

```mermaid
graph LR
    subgraph vendor ["Layer 0 — vendor"]
        SDL3["SDL3::SDL3"]
        RoverVulkan["Rover::Vulkan<br/>(volk+VMA+Headers)"]
        ImGui["imgui"]
        spdlog["spdlog"]
        entt["entt"]
        doctest["Rover::Doctest"]
        platlibs["rover_platform_libs<br/>(dl/pthread or user32/ws2_32)"]
    end

    subgraph core_layer ["Layer 1"]
        Core["Rover::Core"]
    end

    subgraph driver_layer ["Layer 2 driver"]
        DrvVk["rover_driver_vulkan"]
        Drivers["Rover::Drivers"]
    end

    subgraph platform_layer ["Layer 2 platform"]
        PltLinux["rover_platform_linux"]
        Platform["Rover::Platform"]
    end

    subgraph svc_layer ["Layer 3"]
        Services["Rover::Services"]
    end

    subgraph mod_layer ["Layer 4"]
        ModScene["rover_module_scene"]
        ModOther["rover_module_*"]
        Modules["Rover::Modules"]
    end

    subgraph ed_layer ["Layer 5"]
        EdGui["rover_editor_gui"]
        EdCli["rover_editor_cli"]
        Editor["Rover::Editor"]
    end

    Main["rover (executable)"]
    Tests["rover_tests"]

    Core --> spdlog
    Core --> entt
    DrvVk --> Core
    DrvVk --> RoverVulkan
    Drivers --> DrvVk
    Drivers --> Core
    PltLinux --> Core
    PltLinux --> SDL3
    PltLinux --> platlibs
    Platform --> PltLinux
    Platform --> Core
    Services --> Core
    ModScene --> Services
    ModOther --> Services
    Modules --> ModScene
    Modules --> ModOther
    Modules --> Services
    EdGui --> Modules
    EdGui --> ImGui
    EdCli --> Modules
    Editor --> EdGui
    Editor --> EdCli
    Main --> Editor
    Main --> Modules
    Main --> Drivers
    Main --> Platform
    Tests --> Modules
    Tests --> doctest
```

### 4.1 全部 CMake target 列表

| Target | 别名 | 类型 | 所在文件 |
|---|---|---|---|
| `rover_core` | `Rover::Core` | STATIC | [core/CMakeLists.txt](../../core/CMakeLists.txt) |
| `rover_driver_vulkan` | — | STATIC | [drivers/vulkan/CMakeLists.txt](../../drivers/vulkan/CMakeLists.txt) |
| `rover_drivers` | `Rover::Drivers` | STATIC | [drivers/CMakeLists.txt](../../drivers/CMakeLists.txt) |
| `rover_platform_<os>` | — | STATIC | `platform/<os>/CMakeLists.txt` |
| `rover_platform` | `Rover::Platform` | STATIC | [platform/CMakeLists.txt](../../platform/CMakeLists.txt) |
| `rover_services` | `Rover::Services` | STATIC | [services/CMakeLists.txt](../../services/CMakeLists.txt) |
| `rover_module_<name>` | — | STATIC | `modules/<name>/CMakeLists.txt` |
| `rover_modules` | `Rover::Modules` | STATIC | [modules/CMakeLists.txt](../../modules/CMakeLists.txt) |
| `rover_editor_viewport` | `Rover::EditorViewport` | STATIC | [editor/viewport/CMakeLists.txt](../../editor/viewport/CMakeLists.txt) |
| `rover_editor_gui` | — | STATIC | [editor/gui/CMakeLists.txt](../../editor/gui/CMakeLists.txt) |
| `rover_editor_cli` | — | STATIC | [editor/cli/CMakeLists.txt](../../editor/cli/CMakeLists.txt) |
| `rover_editor` | `Rover::Editor` | STATIC | [editor/CMakeLists.txt](../../editor/CMakeLists.txt) |
| `rover` | — | EXECUTABLE | [main/CMakeLists.txt](../../main/CMakeLists.txt) |
| `rover_tests` | — | EXECUTABLE | [tests/CMakeLists.txt](../../tests/CMakeLists.txt) |
| `rover_compile_flags` | `Rover::CompileFlags` | INTERFACE | [misc/cmake/RoverCompiler.cmake](../../misc/cmake/RoverCompiler.cmake) |

> **Façade 模式**：`Rover::Drivers`、`Rover::Platform`、`Rover::Modules`、`Rover::Editor` 四个聚合 target 仅是为 `main/` 提供稳定的链接名，实际工作由其下属具体 target 完成。

---

## 5. 注册系统

每个层 / 模块 / 驱动都遵守相同的注册契约：

```cpp
// 头文件
namespace rover {
void register_<scope>_types();
void unregister_<scope>_types();
}
```

`scope` 命名规则：

| 层 | 函数名 |
|---|---|
| core | `register_core_types()` |
| services | `register_service_types()` |
| drivers | `register_driver_types()` (聚合)；`register_<driver>_driver()` (具体) |
| platform | `register_platform_apis()` (聚合)；`register_<os>_platform()` (具体) |
| modules | `register_module_types()` (聚合)；`register_<name>_types()` (具体) |
| editor | `register_editor_types()` (聚合)；`register_editor_gui()` / `register_editor_cli()` |

### 5.1 模块注册自动化

`modules/CMakeLists.txt` 在配置时：

1. 调用 `rover_collect_modules()` 扫描子目录，按 `ROVER_MODULE_<NAME>` 选项筛选
2. 调用 `rover_generate_module_registration()` 生成 `register_module_types.gen.cpp`，内容形如：

```cpp
#include "modules/register_module_types.h"
#include "modules/scene/register_types.h"
#include "modules/animation/register_types.h"
// ...

namespace rover {
void register_module_types() {
    register_scene_types();
    register_animation_types();
    // ...
}
void unregister_module_types() {
    // 反序调用 unregister_*_types()
}
}
```

**新增模块时不需要手写注册聚合代码**，只需创建 `modules/<name>/{CMakeLists.txt,register_types.h,register_types.cpp}` 并 reconfigure。

---

## 6. 初始化与关闭顺序

[main/main.cpp](../../main/main.cpp) 中的标准启动顺序：

```
1. register_core_types()        类型系统、数学、分配器
2. register_service_types()     服务单例（持有抽象接口指针）
3. register_driver_types()      具体后端注册到核心抽象
4. register_platform_apis()     OS 服务挂入 core
5. register_module_types()      所有启用的模块
6. register_editor_types()      （仅 ROVER_EDITOR_BUILD）
7. run_main_loop()              主循环
8. unregister_*()               严格反序关闭
```

**关键规则**：服务先于驱动注册（服务持有抽象指针，驱动注册时把自己绑定到服务）。这与 Godot 的初始化顺序一致。

---

## 7. 依赖规则

### 7.1 允许的 include 方向

| 目录 | 可 include | 不可 include |
|---|---|---|
| `core/` | `core/*` | 任何上层目录 |
| `drivers/<x>/` | `core/*`, vendor 目录 | `services/*`, `modules/*`, `editor/*`, 其他 driver |
| `platform/<os>/` | `core/*`, `SDL3/*` | `services/*`, `modules/*`, `editor/*` |
| `services/` | `core/*` | `drivers/*` (仅通过 core 抽象), `modules/*`, `editor/*` |
| `modules/<x>/` | `core/*`, `services/*` | `drivers/*` (仅通过 services), `editor/*`, 其他 module（除非显式声明） |
| `editor/` | 上述所有 | — |
| `main/` | 任意 | — |

> **强制约束**：服务层 (`services/`) 在编译期 **不可** include 任何具体 driver 头文件。要调用 GPU，只能通过 `core/graphics/graphics_device.h` 之类的抽象。

### 7.2 引用风格

所有 include 使用 **仓库根相对路径**：

```cpp
#include "core/math/vector3.h"             // 推荐
#include "services/graphics/graphics_service.h"
#include "modules/scene/scene_tree.h"

#include "../../math/vector3.h"            // 禁止
```

`rover_add_library()` 已自动把 `ROVER_ROOT_DIR` 加入 `target_include_directories(... PUBLIC)`。

---

## 8. 命名约定

| 范畴 | 约定 | 示例 |
|---|---|---|
| 命名空间 | 一律 `rover::` | `namespace rover { ... }` |
| CMake target | `rover_<area>[_<sub>]` | `rover_core`, `rover_module_scene` |
| CMake 别名 | `Rover::<Area>`（PascalCase） | `Rover::Core`, `Rover::Services` |
| 类 | `PascalCase` | `GraphicsService`, `SceneTree` |
| 函数 / 变量 | `snake_case` | `register_core_types`, `frame_dt` |
| 常量 | `UPPER_SNAKE` 或 `kPascal` | `MAX_TEXTURE_UNITS` 或 `kMaxTextureUnits` |
| 文件名 | `snake_case` | `graphics_device.h` |
| 编译宏 | `ROVER_<AREA>_<NAME>` | `ROVER_PLATFORM_LINUX`, `ROVER_DRIVER_VULKAN` |
| 头文件守卫 | `#pragma once` | — |
| 注册函数 | `register_<scope>_types` / `unregister_<scope>_types` | `register_scene_types` |

> 命名空间嵌套（如 `rover::math`、`rover::gfx`）是允许的，但不强制。倾向于扁平。

---

## 9. CMake 配置选项

定义于 [misc/cmake/RoverOptions.cmake](../../misc/cmake/RoverOptions.cmake)：

| 选项 | 默认 | 说明 |
|---|---|---|
| `ROVER_PLATFORM` | 自动检测 | `linux` / `windows` / `mac` / `android` / `ios` / `web` |
| `ROVER_VULKAN` | `ON` | 构建 Vulkan 驱动 |
| `ROVER_D3D12` | `OFF` | 构建 D3D12 驱动（仅 Windows） |
| `ROVER_METAL` | `OFF` | 构建 Metal 驱动（仅 mac/iOS） |
| `ROVER_EDITOR` | `ON` | 构建编辑器（gui + cli） |
| `ROVER_TESTS` | `ON` | 构建测试套件 |
| `ROVER_MODULE_SCENE` | `ON` | 启用 scene 模块（其他模块同名规则） |
| `ROVER_MODULE_ANIMATION` | `ON` | |
| `ROVER_MODULE_PARTICLE` | `ON` | |
| `ROVER_MODULE_UI` | `ON` | |
| `ROVER_MODULE_AI` | `ON` | |
| `ROVER_MODULE_SERIALIZATION` | `ON` | |
| `ROVER_WARNINGS_AS_ERRORS` | `OFF` | `-Werror` / `/WX` |
| `ROVER_ENABLE_ASAN` | `OFF` | AddressSanitizer (Debug) |
| `ROVER_ENABLE_UBSAN` | `OFF` | UndefinedBehaviorSanitizer (Debug) |
| `ROVER_ENABLE_TSAN` | `OFF` | ThreadSanitizer (Debug，与 ASan/UBSan 互斥) |

### 9.1 编译期宏

由 `Rover::CompileFlags` 注入：

| 宏 | 何时定义 |
|---|---|
| `ROVER_PLATFORM_LINUX` 等 | 当前平台 |
| `ROVER_DEBUG` / `ROVER_RELEASE` | 当前 build type |
| `ROVER_DRIVER_VULKAN` | 由 `rover_driver_vulkan` PUBLIC 暴露 |
| `ROVER_EDITOR_BUILD` | 由 `rover` 可执行文件在编辑器构建时定义 |

### 9.2 输出目录

```
bin/<config>/                  可执行文件 (rover, rover_tests)
bin/<config>/lib/              静态库 (lib*.a / *.lib)
build/<config>/generated/      生成的头文件 (rover_version.h, ...)
compile_commands.json          自动同步到仓库根（供 clangd 用）
```

`<config>` = `debug` 或 `release`（小写）。

---

## 10. 开发指南

### 10.1 新增一个模块

1. 创建目录 `modules/<name>/`
2. 写 `register_types.h`：
   ```cpp
   #pragma once
   namespace rover {
   void register_<name>_types();
   void unregister_<name>_types();
   }
   ```
3. 写 `register_types.cpp`：实现两个函数
4. 写 `CMakeLists.txt`：
   ```cmake
   rover_glob_sources(_srcs "${CMAKE_CURRENT_SOURCE_DIR}")
   rover_add_library(rover_module_<name>
       SOURCES ${_srcs}
       PUBLIC_DEPS Rover::Core Rover::Services
       FOLDER "Rover/Modules"
   )
   ```
5. 在 [misc/cmake/RoverOptions.cmake](../../misc/cmake/RoverOptions.cmake) 添加 `option(ROVER_MODULE_<NAME> "..." ON)`
6. 重新 `cmake -B build/debug`，自动生成的 `register_module_types.gen.cpp` 会调用新模块

### 10.2 新增一个驱动

1. 创建 `drivers/<name>/{CMakeLists.txt, register_types.h, register_types.cpp}`
2. 在 `drivers/<name>/CMakeLists.txt` 中 `target_compile_definitions(rover_driver_<name> PUBLIC ROVER_DRIVER_<NAME>=1)`
3. 在 [drivers/CMakeLists.txt](../../drivers/CMakeLists.txt) 加入条件分支：
   ```cmake
   if (ROVER_<NAME> AND <平台/条件>)
       add_subdirectory(<name>)
       list(APPEND ROVER_ENABLED_DRIVERS rover_driver_<name>)
   endif ()
   ```
4. 在 [drivers/register_driver_types.cpp](../../drivers/register_driver_types.cpp) 加 `#ifdef ROVER_DRIVER_<NAME>` 调用入口

### 10.3 新增一个平台

1. 创建 `platform/<os>/{CMakeLists.txt, register_types.h, register_types.cpp}`
2. 在 [misc/cmake/RoverOptions.cmake](../../misc/cmake/RoverOptions.cmake) 的 `set_property(... STRINGS ...)` 中加入 `<os>`
3. 在 [misc/cmake/RoverCompiler.cmake](../../misc/cmake/RoverCompiler.cmake) 中为新 `ROVER_PLATFORM` 分支加宏定义
4. 在 [platform/register_platform_apis.cpp](../../platform/register_platform_apis.cpp) 加 `#elif defined(ROVER_PLATFORM_<OS>)` 分支

### 10.4 新增一个服务

1. 在 `services/<name>/` 下放抽象接口 + 单例实现
2. 抽象接口（如 `IGraphicsDevice`）应放在 `core/graphics/`，由 driver 实现
3. 在 [services/register_service_types.cpp](../../services/register_service_types.cpp) 中创建并注册单例
4. **不需要**新建 CMake target；`services/CMakeLists.txt` 已经 glob 整个目录

### 10.5 第一次构建

```bash
cmake -S . -B build/debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug
./bin/debug/rover                  # 引擎入口
./bin/debug/rover_tests            # 单测
ctest --test-dir build/debug       # 同上，CTest 形式
```

---

## 11. 测试

- 框架：[doctest](https://github.com/doctest/doctest)（vendor 中）
- 入口：[tests/main.cpp](../../tests/main.cpp) 仅含 `DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN`
- 测试文件：放在 `tests/` 任意子目录，文件名建议 `<area>_<topic>_test.cpp`
- 自动收集：`rover_glob_sources()` 会包含全部 cpp 文件
- 链接：测试可访问 `Rover::Core` / `Rover::Services` / `Rover::Modules`

写测试示例：

```cpp
// tests/math/vector3_test.cpp
#include <doctest/doctest.h>
#include "core/math/vector3.h"

TEST_CASE("Vector3 dot product") {
    rover::Vector3 a{1, 2, 3};
    rover::Vector3 b{4, 5, 6};
    CHECK(a.dot(b) == doctest::Approx(32.0));
}
```

---

## 12. 关键设计决策（FAQ）

> 历史 FAQ 已沉淀为独立的 ADR。完整决策记录见 [`docs/product/adr/INDEX.md`](../product/adr/INDEX.md)。

| 关注点 | ADR |
|--------|-----|
| 为什么 core 在 Layer 1，drivers 在 Layer 2？ | [ADR-0001](../product/adr/ADR-0001-three-layer-architecture.md) |
| 为什么不用 SCons / Bazel / Bee？ | [ADR-0002](../product/adr/ADR-0002-cmake-as-single-build-system.md) |
| 为什么把 scene 放进 modules？ | [ADR-0003](../product/adr/ADR-0003-modules-over-fixed-scene-tree.md) |
| 为什么用 `services` 而不是 `servers`？ | [ADR-0004](../product/adr/ADR-0004-services-vs-servers-naming.md) |
| 为什么 cli 在 editor 下？ | [ADR-0005](../product/adr/ADR-0005-cli-under-editor.md) |
| 为什么没有 `core/io/`？ | [ADR-0006](../product/adr/ADR-0006-io-split-platform-and-serialization.md) |

Editor 位于 Layer 5，依赖 services 与 modules，以驱动编辑器功能和 Play-In-Editor。

---

## 13. 后续工作 (TODO)

> 此章节随实现推进而更新。

### Phase 1：引擎基础（让三角形亮起来）

- [x] **core/object/**：实现 `Object` 基类、`ClassDB`、`RefCounted`、`ROVER_CLASS` 宏
- [x] **core/math/**：实现 `Vector{2,3,4}`、`Mat4`、`Quat`、`AABB`、`Transform3D`
- [x] **core/allocator/**：实现 `LinearAllocator`、`PoolAllocator`、`ArenaAllocator`
- [x] **core/task/**：基于 `std::jthread` + 工作窃取队列的 Job system；本地队列以 mutex 保护任务所有权，满时回退全局队列（[ADR-0012](../product/adr/ADR-0012-task-queue-synchronization.md)）
- [x] **core/event/**：`Delegate`、`Signal`、`EventBus`
- [x] **core/log/**：spdlog 封装的双通道日志系统
- [x] **core/graphics/graphics_device.h**：GraphicsDevice 抽象（缓冲、纹理、管线、命令）
- [x] **core/graphics/window_system.h**：WindowSystem 抽象（platform↔driver 桥接）
- [x] **drivers/vulkan/**：实现 `GraphicsDeviceVulkan`，封装 volk + VMA
- [x] **platform/linux/**：SDL3 窗口、surface 创建、事件泵、time source
- [x] **里程碑**：在窗口中渲染彩色三角形 ✓（2026-04 完成）
- [x] **tests/**：core 子系统单元测试（75 cases / 255 assertions），doctest 框架就绪
- [x] **misc/scripts/**：`rover-cli` 工程化 Python 开发者 CLI（configure / build / clean / run / debug / test / format / shaders / status）

### Phase 2 (v0.2 — 已验收)

完整收尾与证据见 [Phase 2 验收](PHASE2_ACCEPTANCE.md)。纹理范围、图依赖、视图与 Vulkan 状态按 [ADR-0018](../product/adr/ADR-0018-texture-subresources.md) 统一处理。瞬态资源、图内绑定及按提交完成回收遵循 [ADR-0017](../product/adr/ADR-0017-frame-graph-transient-resources.md)。

离屏场景后处理见 [使用与验证](POST_PROCESS.md)，按 [ADR-0015](../product/adr/ADR-0015-offscreen-post-process.md) 实施：Slang 源位于 `main/builtin_assets/shaders/`，`services/graphics/PostProcessPipeline` 管理 HDR 场景、RGBA8 色调映射和交换链呈现目标；main 提供 ECS 绘制回调与逐交换链图像的相机 UBO。

- [x] **core/variant/**：`Variant` (union+tag, 64B inline) + `Callable` 类型擦除调用
- [x] **core/os/**：`FileAccess` / `DirAccess` 抽象 + `platform/linux/` POSIX 实现
- [x] **core/object/**：ClassDB 增强 (`register_property` + `PropertyInfo` getter/setter)
- [x] **core/graphics/**：BindGroupLayout / BindGroup / PipelineLayout / push constants 抽象
- [x] **drivers/vulkan/**：descriptor pool、staging buffer 自动上传、`update_texture` 完整实现
- [x] **services/graphics/**：`GraphicsService` 单例 + `FrameGraph`（导入资源、单生产者依赖 DAG、确定性拓扑排序、用途声明与跨 pass 自动 barrier、导出状态）。每个逻辑版本的每个子资源单元只允许一个写入 pass；同一物理资源通过显式版本链依次覆盖，并由 RAW/WAR/WAW 依赖保证旧版本读取先完成，见 [ADR-0016](../product/adr/ADR-0016-frame-graph-resource-versions.md)。无生产者的导入版本由调用方保证初始内容。驱动持续跟踪实际资源状态，串行记录并在呈现前转换交换链，见 [Frame Graph](FRAME_GRAPH.md)、[ADR-0013](../product/adr/ADR-0013-frame-graph-compilation.md) 与 [ADR-0014](../product/adr/ADR-0014-resource-barriers.md)。
- [x] **modules/scene/**：EnTT 4 `World` 包装、Entity handle、内置 components（Transform/Mesh/Camera/Light/Name/Hierarchy）+ SceneTree 父子链
- [x] **modules/serialization/**：JSON / 二进制 (`RBIN`) 序列化 + Asset Registry + 场景往返
- [x] **modules/serialization/**（mesh/texture）：原生 `MeshData` + 立方体/quad/球面生成器 + GPU `MeshUploader` / `TextureUploader`（GLTF / KTX2 vendoring 推迟到 Phase 3）
- [x] **main/mesh_demo**：ECS 立方体 + 相机 + 平行光 demo，FrameGraph 驱动
- [x] **main/builtin_assets/scenes/demos/**：Phase 2 的六个 version 2 场景示例（默认立方体、几何体展台、父子层级、深度遮挡、正交建筑、棋盘庭院），通过同一 `--scene` 入口加载，见 [运行说明](../../main/builtin_assets/scenes/demos/README.md)。内置 cube / quad / sphere 使用与外法线一致的三角形绕序，支持背面剔除。
- [x] **Phase 2 场景加载闭环**（[ADR-0011](../product/adr/ADR-0011-scene-mesh-resource-paths.md)）：场景 version 2 持久化 `MeshComponent::mesh_asset` 路径，运行时句柄不落盘；serialization 模块中的 `MeshAssetCache` 通过 `GraphicsDevice` 恢复并共享 cube / quad / sphere 缓冲。缓存独占 GPU 缓冲，组件借用句柄，缓存销毁早于设备关闭。加载成功替换目标 World，失败保留原 World；JSON 组件恢复向量与四元数字典。demo 的 `--scene` 文件只在不存在时初始化，渲染实际加载的 World。
- [x] **editor/gui/**：ImGui 主循环、Dock、独立视口、Scene Tree、基础 Inspector 与场景保存（[操作与架构](EDITOR_GUI.md)）
- [ ] **editor/gui/**：Asset Browser、通用反射 Inspector、Undo/Redo 与 Gizmo（Phase 3）
- [ ] **editor/cli/**：命令解析、暴露 `import / export / build`（Phase 3）
- [ ] **tests/services & drivers/**：`GraphicsDevice` mock 已落地 ([tests/services/frame_graph_test.cpp](../../tests/services/frame_graph_test.cpp))；穿过 driver 层的集成测试推迟到有 headless GPU CI

### Phase 3 静态模型资源

按照 [ADR-0019](../product/adr/ADR-0019-static-model-assets.md)，serialization 解析 glTF/GLB 与 PNG/JPEG，缓存共享网格、图片和采样器；scene 持有路径与借用的 runtime surface。AssetRegistry 提供来源/依赖与持久 ID 快照，demo 管理材质绑定并向图声明采样用途。路径、支持范围与重现步骤见 [静态模型资产](STATIC_MODEL_ASSETS.md)。

### Phase 3 编辑相机

按照 [ADR-0020](../product/adr/ADR-0020-editor-camera-navigation.md)，core 定义输入载荷，platform 翻译原生事件并实现相对鼠标模式，editor/viewport 维护独立于 World 的编辑取景。main 装配相机与输入，沿用现有渲染图；操作和验证见 [编辑相机](EDITOR_CAMERA.md)。

### 子系统详细文档

- [docs/dev/FRAME_GRAPH.md](FRAME_GRAPH.md) — 资源访问契约、依赖编译与执行边界
- [docs/dev/CORE.md](CORE.md) — Layer 1 全部子系统的详细 API 与设计
- [docs/dev/PLATFORM.md](PLATFORM.md) — Linux 平台层与跨平台扩展
- [docs/dev/DRIVERS.md](DRIVERS.md) — Vulkan 驱动实现细节
- [docs/dev/MISC.md](MISC.md) — 工程工具（rover-cli + CMake 模块）

### 设计决策与规范

- [docs/product/adr/INDEX.md](../product/adr/INDEX.md) — 架构决策记录（ADR）
- [docs/product/ROADMAP.md](../product/ROADMAP.md) — 演进路线图与支持矩阵
- [docs/standard/ARCHITECTURE_RULES.md](../standard/ARCHITECTURE_RULES.md) — 必须遵守的层依赖与 include 约束

---

场景格式、加载流程与运行示例见 [SCENE_LOADING.md](SCENE_LOADING.md)。

## 14. 参考资料

- Godot Engine: <https://github.com/godotengine/godot> (架构灵感)
- Tuanjie / Unity Native: 模块注册 + UPM 思想
- C++ Core Guidelines: <https://isocpp.github.io/CppCoreGuidelines/>
- Modern CMake: <https://cliutils.gitlab.io/modern-cmake/>
- EnTT: <https://github.com/skypjack/entt> (ECS)
- VkGuide: <https://vkguide.dev/> (Vulkan 启动)

---

*Rover Engine v0.1.0 — 文档版本与项目版本同步。*

GUI 后端位于 `main/editor_gui_backend.*`，在组合根连接 ImGui 的 SDL3/Vulkan 适配；editor 层只依赖平台无关事件、场景模块与 ImGui 核心 API。视口 LDR 纹理由组合根拥有，PostProcessPipeline 与 GUI pass 通过 Frame Graph 声明写入和采样依赖。见 [ADR-0021](../product/adr/ADR-0021-editor-gui.md)。
