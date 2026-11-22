# Rover 示例场景

本目录存放九个示例场景，包含默认立方体和静态 GLB 模型。引擎资源的目录约定见 [builtin_assets/README.md](../../README.md)。

在仓库根目录构建后，通过 `--scene` 加载：

```bash
cmake --build build -j 4
./bin/debug/rover --scene main/builtin_assets/scenes/demos/primitives.rscene
```

| 场景 | 内容 | 运行参数 |
|------|------|----------|
| [公路营地](highway_camp.rscene) | 公路、双加油机顶棚与双帐篷营地，99 个实体共享 26 个资源 | `--scene main/builtin_assets/scenes/demos/highway_camp.rscene` |
| [默认立方体](cube.rscene) | 立方体、透视相机与平行光 | 默认加载，或 `--scene main/builtin_assets/scenes/demos/cube.rscene` |
| [几何体展台](primitives.rscene) | 立方体、球体、倾斜 quad 与展台，冷色平行光 | `--scene main/builtin_assets/scenes/demos/primitives.rscene` |
| [父子层级](hierarchy.rscene) | 旋转总装、四条支臂、二级卫星与缩小的独立组件 | `--scene main/builtin_assets/scenes/demos/hierarchy.rscene` |
| [深度遮挡](depth.rscene) | 前后交错的立方体、球体、薄板与背景，验证深度遮挡 | `--scene main/builtin_assets/scenes/demos/depth.rscene` |
| [正交建筑](orthographic.rscene) | 正交相机下的六座高低建筑、屋顶与连桥 | `--scene main/builtin_assets/scenes/demos/orthographic.rscene` |
| [背包实例](backpacks.rscene) | 两个实例共享同一 Bag GLB 的网格和内嵌贴图 | `--scene main/builtin_assets/scenes/demos/backpacks.rscene` |
| [多材质加油机](gas_pump.rscene) | 两个实例共享 Gas_Pump GLB，包含两个 primitive 和两份贴图材质 | `--scene main/builtin_assets/scenes/demos/gas_pump.rscene` |
| [棋盘庭院](courtyard.rscene) | 25 块高低交错地砖、六根立柱与中心雕塑，共 40 个网格 | `--scene main/builtin_assets/scenes/demos/courtyard.rscene` |

例如：

```bash
./bin/debug/rover --scene main/builtin_assets/scenes/demos/hierarchy.rscene
./bin/debug/rover --scene main/builtin_assets/scenes/demos/depth.rscene
./bin/debug/rover --scene main/builtin_assets/scenes/demos/orthographic.rscene
./bin/debug/rover --scene main/builtin_assets/scenes/demos/courtyard.rscene
```

这些是静态场景，使用基础颜色或贴图材质和单平行光。GLB 场景使用仓库内 `3D_Retro_World 0.01` 的素材。关闭窗口退出，附加 `--frames 5` 可有限帧运行。不传 `--scene` 时加载本目录的 `cube.rscene`；`--demo triangle` 使用三角形演示。

场景加载不会改写文件。可复制一份修改后重新运行：

```bash
cp main/builtin_assets/scenes/demos/hierarchy.rscene /tmp/my-hierarchy.rscene
./bin/debug/rover --scene /tmp/my-hierarchy.rscene
```

调整 `components.transform` 中的 `position`、`rotation`、`scale`，或更换 `components.mesh.mesh_asset`。hierarchy 场景中的 `parent.index` 指向 `entities` 数组位置，修改父节点会影响整组子节点。正交场景中，`camera.ortho_size` 表示可视范围的半高。

加载格式与资源生命周期见 [SCENE_LOADING.md](../../../../docs/dev/SCENE_LOADING.md)。

本地验证：5 个场景均通过真实 Vulkan 加载并完成 5 帧渲染，未记录验证层 error，场景文件未改写；全量 130 个测试、972 条断言通过。新增回归检查覆盖球体外向绕序与正交投影的 Y 方向。

静态模型与注册表的运行方式见 [STATIC_MODEL_ASSETS.md](../../../../docs/dev/STATIC_MODEL_ASSETS.md)。

## 交互查看

附加 `--camera editor` 开启编辑相机：

```bash
bin/debug/rover --scene main/builtin_assets/scenes/demos/highway_camp.rscene --camera editor
```

Alt + 左键环绕，中键平移，滚轮缩放；右键观察并配合 WASD/QE 移动。P 切换投影，Home 复位。完整操作见 [编辑相机](../../../../docs/dev/EDITOR_CAMERA.md)。

## 公路营地

```bash
bin/debug/rover --scene main/builtin_assets/scenes/demos/highway_camp.rscene
```

左侧为铺装加油区，右侧为双帐篷营地，前方公路连接两区。场景按 Terrain、Highway、Fuel Station、Camp、Border 和 Rocks 分组，使用斜俯视正交相机。重复路面、加油机、帐篷和岩石共享模型资源。场景仅使用当前支持的不透明静态材质。

![公路营地 GPU 预览](../../../../docs/dev/images/highway_camp.png)

预览来自 1280×720 GPU 读回，按交换链的 sRGB 编码保存。2026-11-22：4 帧像素读回通过，无 Vulkan 验证错误或 SYNC-HAZARD。
