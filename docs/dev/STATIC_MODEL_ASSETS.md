# 静态模型资产

serialization 模块将 glTF/GLB 转为 CPU 网格、材质、图片和节点 surface，再由 MeshAssetCache 上传并共享 GPU 资源。scene 组件保存稳定路径，运行时 surface 和 GPU 句柄由缓存恢复。设计见 [ADR-0019](../product/adr/ADR-0019-static-model-assets.md)。

## 路径与文件访问

| 路径 | 含义 |
|------|------|
| `builtin://meshes/cube`、`quad`、`sphere` | 原生程序化网格 |
| `engine://models/.../model.glb` | 相对 `main/builtin_assets/` 的内置模型 |
| `res://models/model.gltf` | 相对项目资源根的模型 |

`AssetPaths` 的 engine_root/project_root 可由调用方设置；demo 使用仓库默认值，从仓库根启动。URI 以词法方式规范化，拒绝越过资源根的 `..`、绝对后缀、未知协议与 NUL。文件读取继续通过 FileAccess，导入器为 cgltf 提供文件回调，外置 buffer/image 的路径相对模型解析并受同一资源根约束。

## 导入范围

- glTF 2.0 JSON 和 GLB；外置 buffer/image、GLB 内嵌图片、base64 data URI 图片。
- 三角形网格，索引统一为 u32；保留 POSITION、NORMAL 与基础颜色贴图选择的 UV 集。无索引时生成顺序索引，无 NORMAL 时生成面积加权法线。
- 选定默认 scene；未指定时选第一个 scene，无 scene 时遍历根节点。节点层级组合为模型内矩阵，相同 primitive 的节点共享一份几何数据。
- 不透明材质的 baseColorFactor 与 PNG/JPEG 基础颜色贴图，按 sRGB RGBA8 上传；保留采样过滤与 wrap 设置。当前无 mip 生成，mipmap filter 的空间过滤映射为 nearest/linear。
- 多 primitive、多材质、double-sided、非均匀与镜像变换。渲染使用基础漫反射与环境项，模型内变换再乘 ECS 实例的世界矩阵；法线按逆转置转换。

骨骼、动画、morph、稀疏 accessor、压缩网格、顶点色、透明/unlit 材质、texture transform 和必需扩展会明确失败。完整 PBR、独立材质资源与编辑器导入/导出继续按 Phase 3 推进。

导入器先检查 buffer view 和 accessor 的边界、步长、对齐及零数量，再调用 cgltf 的结构检查；错误返回包含模型路径。CPU 导入失败保留原 ModelData。

## 缓存、组件与生命周期

`ModelData` 分别存储 geometry、materials、images 和 surfaces。surface 引用 geometry/material 编号并保存节点矩阵。`MeshSurface` 是对应的运行时绘制数据；`MeshComponent::surfaces` 对外部模型保存这些借用引用，程序化网格继续使用组件继承的单份字段。

MeshAssetCache 按规范路径缓存。一个模型只上传一次；同一模型的两个 ECS 实例以及模型内多个节点共享网格/贴图。同一图片在模型内上传一次，材质可以使用不同采样器。缓存拥有 GPU 缓冲、图片和采样器，所有引用解析成功后才更新 World；候选对象创建失败会释放本次分配，先前成功缓存的资产可继续复用。

渲染方创建材质 bind group，FrameGraph 声明顶点、索引、相机与采样图片用途。关闭时等待 GPU，先销毁材质绑定和图资源池，再清理模型缓存，最后关闭设备。

## 场景和注册表

场景仍使用 version 2：

```json
{"mesh_asset": "engine://models/3D_Retro_World 0.01/GLTF/Props/Camp/Bag.glb"}
```

模型中的材质与图片依赖在加载时恢复。场景不保存 GPU 句柄或 runtime surface，也无需改变现有 JSON/RBIN 版本。

`AssetRegistry::save/load(path)` 保存 version 1 JSON 快照，包含顺序生成的稳定 ID、kind、规范路径、来源和依赖。模型图片使用 `<model-uri>#image/<slot>` 登记为内部子资源；该后缀供注册表识别，不是独立文件路径。外置文件来源也记录在模型依赖中。快照加载后保留既有 ID，新注册继续递增；重复 ID/路径、非法结构或版本使加载失败并保留原表。

调用方选择快照位置。demo 的 `--asset-registry` 在文件存在时先加载，模型解析成功后保存，不指定时只使用内存表。父目录须已存在。

```bash
bin/debug/rover --scene main/builtin_assets/scenes/demos/backpacks.rscene \
  --asset-registry /tmp/rover-assets.json --frames 8 --verify-rendering
# 再次执行相同命令，验证重新加载与稳定 ID。
bin/debug/rover --scene main/builtin_assets/scenes/demos/gas_pump.rscene --frames 8 --verify-rendering
```

## 验证

```bash
CCACHE_DISABLE=1 cmake --build build --target rover rover_tests -j4
ctest --test-dir build --output-on-failure
python3 misc/scripts/static_asset_gpu_regression.py --exe bin/debug/rover --output-dir /tmp/rover-static-assets-gpu
```

C++ 测试覆盖路径、注册表、PNG/JPEG、节点变换、几何共享、真实 Bag/Gas_Pump、JSON/RBIN 场景重载、畸形 accessor 与逐分配点回滚。第一方固定输入见 `tests/fixtures/assets/`。

GPU 脚本使用第一方四色 quad 检查实际颜色、UV 方向、镜像变换和采样器；再运行背包、注册表重启、多材质加油机，保留 PPM、日志和 report.json。旧场景与 FrameGraph 回归继续使用 `misc/scripts/phase2_gpu_regression.py`。执行需要显示、Vulkan 设备和验证层。

## 2026-11-22 验证记录

- Debug 构建通过；203 个 C++ 测试、3503 条断言，16 个 Python 测试通过。Clang ASan/UBSan 与泄漏检查使用独立构建目录通过相同测试集。
- Intel Iris Xe / Vulkan 1.3，5 项静态模型 GPU 回归全部通过：四色采样、镜像、Bag 双实例、注册表重启与 Gas_Pump 双材质。原有 13 项 Phase 2 GPU 回归全部通过，无 Vulkan 验证错误或 SYNC-HAZARD。
- 核心内存/资源 clang-analyzer 检查通过；源码归档 SHA-256 与保留文件逐项核对一致。
- 本机报告：`/tmp/rover-static-assets-gpu-debug/report.json`、`/tmp/rover-static-assets-phase2-regression/report.json`；单元与 sanitizer 日志：`/tmp/rover-static-assets-final-ctest.log`、`/tmp/rover-static-assets-sanitizers-final-ctest.log`。这些是本机临时产物，按上述命令重新生成。
