# 测试规范

本规范说明 [doctest](https://github.com/doctest/doctest) 测试的组织、依赖隔离、覆盖要求和运行方式。

---

## 1. 框架与基础设施

- **框架**：[doctest](https://github.com/doctest/doctest) — header-only，编译快，C++20 友好
- **入口**：[`tests/main.cpp`](../../tests/main.cpp) — 初始化日志系统，运行 doctest 后关闭日志
- **运行**：在仓库根目录执行，CTest 使用实际的构建目录，如 `build` 或 `build/debug`
  - `./bin/<config>/rover_tests`
  - `./misc/scripts/rover-cli test`
  - `ctest --test-dir build --output-on-failure`

---

## 2. 目录组织

测试文件镜像被测代码的目录结构：

```
tests/
├── main.cpp                       doctest 入口
├── core/
│   ├── allocator_test.cpp        测试 core/allocator/
│   ├── event_test.cpp             测试 core/event/
│   ├── math_test.cpp              测试 core/math/
│   ├── object_test.cpp            测试 core/object/
│   └── task_test.cpp              测试 core/task/
├── services/
│   ├── frame_graph_test.cpp       依赖编译与执行（mock）
│   └── frame_graph_sync_test.cpp  barrier 与导出同步（mock）
├── modules/
│   └── scene_test.cpp             测试 modules/scene/
└── drivers/
    └── vulkan_sync_test.cpp       CPU 上的 Vulkan 访问范围测试
```

- 一个被测目录对应一个或多个 `*_test.cpp` 文件
- 文件名 `<topic>_test.cpp`（topic 是被测主题，如 `math`、`event`）
- 不混搭多个无关主题在同一文件

---

## 3. 测试分类

### 3.1 单元测试（unit）

单元测试验证单个类、函数或模块的行为。GPU、网络和时钟接口使用 mock；文件读写使用 RAII 临时目录，保持测试输入与清理过程可控。

例：

```cpp
// tests/core/math_test.cpp
#include <doctest/doctest.h>
#include "core/math/vector3.h"

TEST_CASE("Vector3 dot product")
{
    rover::Vector3 a{1, 2, 3};
    rover::Vector3 b{4, 5, 6};
    CHECK(a.dot(b) == doctest::Approx(32.0));
}

TEST_CASE("Vector3 normalization")
{
    rover::Vector3 v{3, 0, 4};
    auto n = v.normalized();
    CHECK(n.length() == doctest::Approx(1.0));
}
```

### 3.2 集成测试（integration）

跨多个组件的协作测试。例：
- `services/graphics/` + Mock `GraphicsDevice`
- `modules/scene/` + `core/event/`
- `editor/cli/` + 真实 import 流程

```cpp
#include <doctest/doctest.h>
#include "services/graphics/graphics_service.h"
#include "tests/mocks/mock_graphics_device.h"

TEST_CASE("GraphicsService routes to device")
{
    rover::MockGraphicsDevice mock;
    auto& svc = rover::GraphicsService::get();
    auto& graph = svc.frame_graph();
    graph.reset();
    svc.bind_device(&mock);
    graph.add_pass("empty pass", {}, {});

    svc.render_frame();
    CHECK(mock.events == std::vector<std::string>{"begin_cmd", "end_cmd"});

    graph.reset();
    svc.unbind_device();
}
```

### 3.3 端到端测试（e2e）

端到端测试使用真实 driver 和 platform，在具备对应 GPU、显示服务和验证层的环境运行。当前 GPU 验证入口见 [Frame Graph](../dev/FRAME_GRAPH.md#当前边界与验证)。

| 测试类型 | 当前状态 | 何时跑 |
|---------|---------|-------|
| Unit | 已就绪 | 常规构建验证，CI 使用相同入口 |
| Integration | 已有 Frame Graph、场景加载等测试 | 随 doctest 测试集运行 |
| E2E | 13 项 GPU 回归脚本已就绪，自动 CI 接入待完成 | 具备 GPU 与显示服务的本地或 CI 环境 |

---

## 4. doctest 模式

### 4.1 基本结构

```cpp
#include <doctest/doctest.h>
#include "<被测头文件>"

TEST_CASE("人类可读的描述")
{
    // arrange
    rover::Foo foo;

    // act
    auto result = foo.bar();

    // assert
    CHECK(result == 42);
}
```

### 4.2 SUBCASE 共享 setup

```cpp
TEST_CASE("LinearAllocator behavior")
{
    rover::LinearAllocator alloc(1024);   // setup（每个 SUBCASE 重新初始化）

    SUBCASE("allocates aligned blocks")
    {
        void* p = alloc.allocate(64, 16);
        CHECK(p != nullptr);
        CHECK(reinterpret_cast<uintptr_t>(p) % 16 == 0);
    }

    SUBCASE("reset reuses memory")
    {
        alloc.allocate(512);
        alloc.reset();
        CHECK(alloc.bytes_used() == 0);
    }
}
```

### 4.3 断言宏选择

| 宏 | 行为 |
|----|------|
| `CHECK(cond)` | 失败继续执行（推荐，多个失败一次报告） |
| `REQUIRE(cond)` | 失败立即终止当前 TEST_CASE（用于前提条件） |
| `CHECK_FALSE(cond)` | 检查表达式为 false |
| `CHECK_THROWS(expr)` | 检查抛异常（Rover 不用异常，所以罕用） |
| `CHECK_NOTHROW(expr)` | 检查不抛异常 |
| `CHECK(a == doctest::Approx(b))` | 浮点近似比较 |

**默认用 `CHECK`**，仅当后续断言依赖前提时用 `REQUIRE`：

```cpp
TEST_CASE("Buffer create returns valid handle")
{
    auto handle = device.create_buffer(desc);
    REQUIRE(handle != INVALID_HANDLE);   // 前提：handle 必须有效
    
    auto* res = device.get_buffer(handle);
    CHECK(res != nullptr);
    CHECK(res->size == desc.size);
}
```

---

## 5. 测试命名

- TEST_CASE 描述使用**人类可读句子**，不写代码风格名
- 描述应当回答："这个测试在验证什么？"

```cpp
// ✅
TEST_CASE("Vector3 normalization preserves direction")
TEST_CASE("EventBus delivers events in publish order")
TEST_CASE("LinearAllocator returns nullptr when out of space")

// ❌
TEST_CASE("vector3_test_1")
TEST_CASE("test_normalize")
```

---

## 6. Mock 与 Fake

### 6.1 抽象接口的 mock

`GraphicsDevice` / `WindowSystem` / `FileSystem` 等抽象接口都有 mock 实现，放在 `tests/mocks/`：

```cpp
// tests/mocks/mock_graphics_device.h
#pragma once
#include "core/graphics/graphics_device.h"

namespace rover {

class MockGraphicsDevice : public GraphicsDevice
{
public:
    bool init(WindowSystem& window) override
    {
        init_call_count++;
        return true;
    }
    // ... 其他纯虚方法的简单实现 + 调用计数

    u32 init_call_count            = 0;
    u32 create_buffer_call_count   = 0;
    // ...
};

} // namespace rover
```

### 6.2 何时用 mock vs 真实实现

| 情况 | 推荐 |
|------|------|
| 测试纯逻辑（不依赖 GPU/IO） | 真实实现（如直接用 `LinearAllocator`） |
| 测试 services（需要 GraphicsDevice） | Mock |
| 测试 driver 自身 | 真实 GPU（仅在 e2e CI 节点） |
| 测试事件路由 | 真实 EventBus |

---

## 7. 测试覆盖要求

### 7.1 覆盖要求

PR 引入新代码时**必须**有对应测试，下列情况除外：

- 仅 GPU 操作（待 e2e 框架）
- 仅平台特定 API（无法在 CI 中复现）
- 纯绑定 / 透传代码（如 register_*_types 函数）

### 7.2 优先级

| 子系统 | 测试优先级 |
|--------|-----------|
| `core/` 全部 | 🔴 最高（单元覆盖） |
| `services/` 路由逻辑 | 🟠 高（mock 集成） |
| `modules/` 业务逻辑 | 🟠 高 |
| `drivers/` GPU 路径 | 🟡 中（e2e） |
| `platform/` OS 适配 | 🟡 中（按平台） |
| `editor/` UI | 🟢 低（可视化测试） |

### 7.3 当前测试覆盖

- ✅ `tests/core/allocator_test.cpp` — 全部分配器
- ✅ `tests/core/event_test.cpp` — Delegate / Signal / EventBus
- ✅ `tests/core/math_test.cpp` — Vector / Mat4 / Quat / AABB / Transform
- ✅ `tests/core/object_test.cpp` — Object / ClassDB / RefCounted
- ✅ `tests/core/task_test.cpp` — JobSystem / WorkStealingQueue
- `tests/core/variant_test.cpp`、`os_test.cpp` — Variant、Callable 和文件系统
- `tests/services/frame_graph*_test.cpp` — 依赖编译、版本、mip/layer/aspect、访问声明、同步与失败处理
- `tests/services/transient_resource_pool_test.cpp`、`post_process_pipeline_test.cpp` — 物理复用、在途提交、缓存、失败回滚与后处理
- `tests/modules/scene*_test.cpp`、`serialization_test.cpp`、`mesh_texture_test.cpp` — 场景、序列化与资源恢复
- `tests/modules/static_assets_test.cpp` — glTF/GLB、PNG/JPEG、路径、注册表、GPU 缓存共享与失败回滚；固定输入在 tests/fixtures/assets
- `tests/editor/editor_camera_test.cpp` — 编辑相机数学、输入状态和生命周期；需要 `ROVER_EDITOR=ON`
- `tests/platform/input_event_test.cpp` — SDL dummy 窗口下的事件翻译；相机真实 GPU 回放使用 `misc/scripts/editor_camera_gpu_regression.py`，见 [编辑相机](../dev/EDITOR_CAMERA.md)
- `tests/drivers/vulkan_sync_test.cpp` — Vulkan 访问范围和布局映射，纯 CPU 测试
- `misc/scripts/tests/` — shader 工具、lint CLI 和 GPU 回归报告的证据检查
- 真实 GPU 路径通过 `misc/scripts/phase2_gpu_regression.py` 验证，验收结果见 [Phase 2](../dev/PHASE2_ACCEPTANCE.md)，自动化 CI 接入列为后续工作

### 7.4 ASan / UBSan

使用独立 Debug 构建树与输出根目录，可同时启用 AddressSanitizer 和 UndefinedBehaviorSanitizer。下面的命令构建引擎、测试及其依赖；`rover_tests` 目标包含 CPU 驱动状态测试，运行时不创建 GPU 窗口。

```bash
cmake -S . -B build/sanitizers -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DROVER_ENABLE_ASAN=ON -DROVER_ENABLE_UBSAN=ON \
  -DROVER_OUTPUT_ROOT="$PWD/build/sanitizers/bin" -DROVER_EDITOR=ON
cmake --build build/sanitizers --target rover_tests -j4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  ctest --test-dir build/sanitizers --output-on-failure
```

需要对应编译器的 sanitizer 运行库。编译选项应用于 Rover 目标，vendor 库沿用各自选项；真实 GPU 回归通过上述独立脚本验证。

---

## 8. 性能 / 基准测试（计划）

基准测试规划为 `tests/bench/` 下的独立可执行程序，与 doctest 功能测试分别运行：

- 在 `tests/bench/` 单独放 benchmark
- 候选框架：Google Benchmark / nanobench
- `rover bench` 子命令（[F-607](../product/REQUIREMENTS.md)）

---

## 9. CI 集成

### 9.1 当前

```bash
./misc/scripts/rover-cli test                  # 本地
ctest --test-dir build/debug --output-on-failure   # CTest
```

### 9.2 GitHub Actions（计划）

```yaml
matrix:
  os: [ubuntu-latest, windows-latest, macos-latest]
  build_type: [Debug, Release]

steps:
  - configure
  - build
  - test                    # rover_tests，必须全绿
  - lint                    # clang-tidy 与编译数据库
```

PR 必须全平台 + 全配置全绿才能合入。

---

## 10. 反例

```cpp
// ❌ 测试依赖外部状态
TEST_CASE("Reads config file")
{
    auto cfg = read_config("/etc/rover.conf");   // 测试在 CI 中找不到此文件
    CHECK(cfg.valid);
}

// ✅ 改为接收路径或注入 FileSystem mock
TEST_CASE("Reads config file")
{
    rover::TmpDir dir;
    dir.write("rover.conf", "key=value\n");
    auto cfg = read_config(dir.path() / "rover.conf");
    CHECK(cfg.valid);
}

// ❌ 测试名晦涩
TEST_CASE("test1") { ... }
TEST_CASE("foobar") { ... }

// ❌ 一个 TEST_CASE 测多个不相关行为
TEST_CASE("everything")
{
    CHECK(vector_dot_works());
    CHECK(allocator_works());
    CHECK(event_bus_works());
    // 失败时无法定位是哪个组件
}

// ❌ 用 sleep 等待异步事件
TEST_CASE("Async job completes")
{
    job_system.submit(...);
    std::this_thread::sleep_for(100ms);   // flaky！
    CHECK(done);
}

// ✅ 使用同步原语等待
TEST_CASE("Async job completes")
{
    auto handle = job_system.submit(...);
    handle.wait();
    CHECK(done);
}
```

---

## 11. 参考

- [doctest 文档](https://github.com/doctest/doctest/blob/master/doc/markdown/readme.md)
- [`tests/main.cpp`](../../tests/main.cpp)
- [`docs/dev/CORE.md`](../dev/CORE.md) — 被测系统的设计
- [`docs/dev/MISC.md`](../dev/MISC.md) §5.6 `rover test` 子命令
- [`docs/product/REQUIREMENTS.md`](../product/REQUIREMENTS.md) §2.4 可测试性需求

编辑器 GUI 测试见 `tests/editor/editor_gui_test.cpp`、`scene_document_test.cpp` 与 `viewport_input_test.cpp`；包含真实 ImGui 鼠标/键盘事件驱动的选择、改名、保存和退出弹窗。GPU 回归运行 `python3 misc/scripts/editor_gui_gpu_regression.py`，前提和证据路径见 [EDITOR_GUI](../dev/EDITOR_GUI.md)。
