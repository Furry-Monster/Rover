# Dock 编辑器

在仓库根目录使用 `ROVER_EDITOR=ON` 的构建：

```bash
cmake --build build --target rover rover_tests -j4
bin/debug/rover --editor --scene main/builtin_assets/scenes/demos/cube.rscene
```

`--editor` 启用 Dock 布局、Scene Tree、Inspector 和独立场景视口，并自动启用编辑相机。默认运行方式继续使用场景相机。GUI 需要 Linux / SDL3 / Vulkan；设计见 [ADR-0021](../product/adr/ADR-0021-editor-gui.md)。

## 编辑流程

1. 在 Scene Tree 点击实体，Inspector 显示其名称和局部 Transform。
2. 修改 Name、Position、Rotation 或 Scale，视口在同帧使用更新后的 World。Rotation 使用归一化的 xyzw 四元数；非法数值不写入 World。
3. 点击 Focus selected，或在 Scene 视口按 F，把编辑相机观察点移到实体世界位置。当前取景距离按世界变换的缩放估计。
4. 使用 File → Save 或 Ctrl+S 保存当前场景。路径后的 `*` 表示存在未保存修改；写入失败会显示状态并保留此标记。
5. 退出或关闭窗口时，未保存场景提供 Save and close / Discard / Cancel。重新打开原 `.rscene` 即可恢复已保存的名称、Transform 与层级。

面板可拖动停靠或分组，View → Reset layout 恢复默认布局。多原生窗口视口关闭，所有面板留在同一 SDL 窗口内；布局只在当前运行期间保留。

场景导航沿用 [编辑相机操作](EDITOR_CAMERA.md)：Alt+左键环绕、中键平移、右键+WASD/QE 飞行、滚轮缩放、P 切换投影、Home 复位。鼠标导航必须在 Scene 图像内开始，拖动期间允许越过边界；文本编辑、窗口失焦和隐藏视口取消导航。编辑相机状态独立于持久化场景相机。

## 接口与生命周期

- `editor/gui/scene_document.*`：World、路径、选中实体、未保存状态；验证编辑值，同目录临时写入后替换场景。
- `editor/gui/editor_gui.*`：ImGui context、Dock 与三个面板；基础 Inspector 显式处理 Name / Transform。
- `editor/viewport/viewport_input.*`：平台事件到相机独立 EventBus 的区域与焦点路由。
- `main/editor_gui_backend.*`：SDL3 原生事件观察、官方 ImGui SDL3/Vulkan 后端、每交换链图像的视口纹理及 GUI 图 pass。具体 driver 依赖仅在组合根。
- `PostProcessPipeline::prepare(width, height)` 支持独立尺寸；`add_passes(..., viewport_output)` 写入调用方拥有的 LDR 目标并省略原来的呈现 pass；`output_resource()` 供 GUI pass 声明 ShaderRead 依赖。

Frame Graph 负责 HDR → tone map → GUI 的依赖和纹理用途转换。纹理重建前等待 GPU idle；后处理资源池先于 GUI 后端释放，后端先于 ImGui context 和 GPU device 释放。

## 验证

```bash
ctest --test-dir build --output-on-failure
python3 misc/scripts/editor_gui_gpu_regression.py
```

CPU 测试覆盖文档选中失效、编辑值校验、层级变换、保存重载、失败保留状态、导航隔离及聚焦。真实 ImGui 控件测试通过鼠标和键盘事件完成实体选择、名称编辑、Ctrl+S 和未保存退出弹窗。

GPU 脚本在透视立方体和正交公路营地上运行 Dock 编辑器，各读回 8 帧并调整窗口尺寸，检查独立视口尺寸更新、可见几何体、源场景未被自动写入，以及 Vulkan 验证错误。日志、PPM 与报告保存在 `/tmp/rover-editor-gui-gpu/`。`--capture` 继续导出场景视口的 LDR 图像。

2026-12-05，Linux / Intel Iris Xe / Vulkan 1.3：Debug 与 ASan/UBSan/泄漏检查通过 224 项 C++ 测试、3959 条断言和 17 项 Python 测试。Debug 的编辑器 GUI 2 项、编辑相机 2 项、Phase 2 的 13 项及静态资产 5 项 GPU 回归全部通过；sanitizer 构建另通过两项 GUI GPU 回归，无 sanitizer 报告、Vulkan 验证错误或 SYNC-HAZARD。

`ROVER_EDITOR=OFF` 另通过编译、参数拒绝检查和两帧 GPU 读回。运行时兼容检查临时关闭 GCC 配置的 sanitizer（本机缺少 `libasan.so.8.0.0`），结束后恢复原缓存选项；ASan/UBSan 验证使用 `build/sanitizers` 的 Clang 配置。

## 后续工作

- Asset Browser、glTF 导入与拖放实例化。
- 基于反射的通用 Inspector、Undo / Redo 与变换 Gizmo。
- 基于模型包围盒的精确聚焦、视口拾取。
- 布局持久化与更多组件编辑。
