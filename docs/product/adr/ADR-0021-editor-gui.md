# ADR-0021: Dock 编辑器与场景编辑闭环

- **Status**: Accepted
- **Date**: 2026-12-05

## Decision

使用官方 ImGui v1.92.5-docking 源码副本，归档及 SHA-256 登记到 vendor manifest。GUI 提供 DockSpace、Scene Tree、基础 Inspector 和独立场景视口。首版 Inspector 显式编辑 Name 与 Transform；通用反射 Inspector 后续扩展。

编辑文档持有场景路径、选中实体和未保存状态；修改作用于当前 World，只有显式保存才写入场景。关闭时对未保存修改提供保存、放弃和取消选项。保存使用同目录临时文件和原子替换，失败保留未保存状态。

PostProcessPipeline 支持调用方指定视口尺寸及外部 LDR 目标；HDR、深度仍由 Frame Graph 管理。GUI pass 声明读取 LDR、写入交换链，使同步继续由图负责。视口纹理按交换链图像隔离，尺寸变化和释放前等待 GPU 完成。

SDL3 / Vulkan 的 ImGui 后端适配位于 main 组合根。Vulkan driver 仅提供非拥有的原生互操作句柄，不扩展 GraphicsDevice 抽象，不允许 editor 依赖具体 driver。平台事件泵提供原生事件观察回调，生命周期事件始终传递。

视口输入路由使用独立 EventBus；鼠标必须在视口开始导航，拖动可跨越边界直至释放。失焦、文本输入或隐藏视口取消导航；面板键盘操作不会移动编辑相机。编辑相机状态不写入 World。

## Validation

CPU 验证选中失效、Transform 校验、层级世界变换、保存重载、保存失败与输入隔离。GPU 验证真实 Dock 视口渲染、面板和窗口缩放，并回归已有场景与编辑相机。
