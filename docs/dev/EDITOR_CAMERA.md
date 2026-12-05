# 编辑相机导航

编辑相机提供环绕、平移、缩放和自由飞行，可交互查看内置场景。它从主相机复制初始取景，后续导航保存在编辑状态中，场景文件与 World 中的相机保持原内容。设计见 [ADR-0020](../product/adr/ADR-0020-editor-camera-navigation.md)。

## 运行

在仓库根目录使用 `ROVER_EDITOR=ON` 的构建：

```bash
cmake --build build --target rover -j4
bin/debug/rover --scene main/builtin_assets/scenes/demos/highway_camp.rscene --camera editor
```

默认 `--camera scene` 使用场景中的固定相机。`--camera editor` 适用于 mesh demo；`ROVER_EDITOR=OFF` 的构建会拒绝该选项。

## 操作

| 输入 | 行为 |
|------|------|
| Alt + 左键拖动 | 围绕观察点旋转 |
| 中键拖动 | 沿视平面平移 |
| 滚轮 | 透视模式调整观察距离，正交模式调整可视范围 |
| 右键拖动 | 自由观察 |
| 按住右键 + WASD | 前后左右移动 |
| 按住右键 + Q / E | 沿世界竖直方向下降 / 上升 |
| Shift | 飞行速度从 5 提升到 20 单位/秒 |
| P | 切换透视 / 正交，保留观察点处的画面尺度 |
| Home | 恢复启动时的取景和投影 |
| Esc | 结束导航并释放鼠标 |

公路营地初始使用正交投影，可先按 P 切换透视再进入场景。松开拖动键会释放鼠标；失焦会清除按键、拖动和待处理位移。

## 接口与生命周期

- `core/input/input_events.h` 定义平台无关的输入载荷，SDL 翻译在 `platform/linux/event_pump.cpp`。
- `editor/viewport/editor_camera.{h,cpp}` 提供 `Rover::EditorViewport`。`EditorCamera` 订阅 EventBus，按事件顺序积累导航命令；调用方设置逻辑视口尺寸后调用 `update(delta_seconds)`。
- 平移使用窗口逻辑高度；渲染投影使用 drawable 像素宽高比。SDL 的 `xrel/yrel` 同时支持普通与相对鼠标模式。
- `EditorMouseCapture` 在事件轮询后同步相对鼠标模式，析构时释放鼠标。EventBus 和 WindowSystem 必须分别比相机、捕获对象活得更久；对象在主线程使用。
- `main/mesh_demo.cpp` 组装输入和相机，将视图与投影传入现有 Frame Graph。初始观察距离按网格实体位置估计，Home 恢复该取景。

## 验证

CPU 测试位于 `tests/editor/editor_camera_test.cpp`，覆盖初始世界变换、环绕半径、逻辑坐标平移、投影切换、缩放、帧率无关移动、失焦、复位与订阅/捕获生命周期。`tests/platform/input_event_test.cpp` 使用 SDL dummy 窗口检查相对位移和事件窗口归属。

真实 GPU 验证需要显示服务、Vulkan 设备和验证层：

```bash
python3 misc/scripts/editor_camera_gpu_regression.py
```

脚本在透视立方体和正交公路营地上各重放 8 帧，检查导航改变矩阵和像素、失焦停止移动、Home 恢复初始图像，以及 World 和源场景保持原内容。重放使用独立 EventBus，结果、日志和 PPM 保存到 `/tmp/rover-editor-camera-gpu/`。单场景入口为 `--verify-camera`，默认运行 8 帧。

2026-11-22，Linux / Intel Iris Xe / Vulkan 1.3：Debug 与 ASan/UBSan/泄漏检查均通过 213 项 C++ 测试、3611 条断言和 17 项 Python 测试。编辑相机两项 GPU 回放均观察到 5 次导航画面变化；已有 Phase 2 的 13 项和静态资源的 5 项 GPU 回归全部通过，无 Vulkan 验证错误或 SYNC-HAZARD。

## 后续工作

实体选中、聚焦、Scene Tree、基础 Inspector、视口输入路由与 Dock 独立视口已实现，见 [编辑器 GUI](EDITOR_GUI.md)。后续改进基于模型包围盒的精确聚焦与视口拾取。
