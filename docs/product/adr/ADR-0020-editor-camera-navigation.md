# ADR-0020: 独立编辑相机与视口输入

- **Status**: Accepted
- **Date**: 2026-11-22
- **Deciders**: core team

## Context

静态模型和公路营地已可以加载渲染，查看细节需要可交互视角。编辑导航需要独立于持久化场景相机，复用现有 EventBus，并正确处理相对鼠标、失焦和退出时的光标释放。

## Decision

平台无关的键鼠和窗口事件移到 core/input/input_events.h。Linux EventPump 将 SDL 事件转换为这些类型，只转发所属窗口事件；鼠标位移使用 SDL 的 xrel/yrel，避免相对模式下绝对坐标停留在窗口中心而丢失运动。

editor/viewport 新建独立 target，提供 EditorCamera 和相对鼠标生命周期适配。相机从 World 复制主相机的世界位置、方向和投影参数，并按场景实体位置估计环绕深度；之后只维护编辑状态，不写回 World。事件与窗口必须比编辑相机活得更久，析构时取消订阅并释放光标。

Alt+左键环绕，中键平移，右键自由观察并启用 WASD/QE 移动，Shift 提速，滚轮缩放，P 切换正交/透视，Home 恢复初始取景，Esc 结束当前导航。平移按视口逻辑高度换算，适配像素缩放。旋转限制俯仰角，移动按帧时间计算并限制暂停恢复后的单步时间；失焦清除按键、拖拽和待处理位移。

WindowSystem 提供逻辑尺寸与相对鼠标模式接口，SDL 实现留在 platform。相机数学和输入状态不调用 SDL，鼠标捕获在事件轮询后同步，避免重入改变输入队列。

mesh demo 通过 --camera editor 开启；默认 --camera scene 保持已有固定视角。ROVER_EDITOR=OFF 时保留场景渲染并明确拒绝编辑相机选项。新增验证入口使用独立 EventBus 重放导航动作，不接管实际用户输入和鼠标。

## Validation

- CPU：视图初始化、环绕半径、平移、正交/透视缩放、投影切换、帧率无关移动、失焦、重置和订阅/光标生命周期。
- SDL dummy 窗口：相对运动转换、窗口事件归属和逻辑尺寸。
- GPU：导航改变视图与读回，失焦后停止，重置恢复原图，World 与场景文件保持原内容；回归现有场景。

## References

- [ADR-0001](ADR-0001-three-layer-architecture.md)、[ADR-0019](ADR-0019-static-model-assets.md)
- 本地 SDL API：vendor/SDL/include/SDL3/SDL_mouse.h、SDL_video.h。
