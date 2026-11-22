# ADR-0019: 静态 glTF 模型、贴图与持久资产引用

- **Status**: Accepted
- **Date**: 2026-11-22
- **Deciders**: core team

## Context

Phase 2 已提供场景保存加载、GPU 上传与 FrameGraph。现有 MeshAssetCache 只解析三个内置网格，场景材质固定。已准备的 Bag、Lantern 和 Gas_Pump GLB 可覆盖单网格、内嵌 PNG 与多材质。

## Decision

在 serialization 模块加入 AssetPaths、glTF CPU 导入器与图片解码器。路径协议 engine:// 相对 main/builtin_assets，res:// 相对项目资源根；原有 builtin://meshes 保持有效。规范化路径拒绝越过资源根，文件访问继续使用 FileAccess。AssetRegistry 支持保存加载稳定 ID、规范路径、来源和依赖；注册表保存位置由调用方指定。

选择 cgltf 解析 glTF/GLB，stb_image 解码 PNG/JPEG，固定上游提交与校验值并保留许可证。两者在 vendor/CMakeLists.txt 中封装，只作为 serialization 的私有依赖。与 tinygltf 相比，cgltf 提供所需 accessor、节点和材质数据而不引入额外 JSON 依赖；保留现有引擎数学与序列化接口。

首轮支持静态三角形、节点变换、多个 primitive、基础颜色因子、基础颜色贴图和不透明材质。图片可内嵌或相对模型引用，图片统一解码 RGBA8；基础颜色使用 sRGB 纹理。未支持的骨骼、动画、透明材质与必需扩展明确报错。

CPU ModelData 包含网格 surface、节点局部到模型变换、材质与图片。MeshAssetCache 拥有模型 GPU 缓冲、贴图和采样器；MeshComponent 保存稳定模型路径，运行时借用 surface。相同路径的实例共享 GPU 对象。模型内多节点实例共享相同 primitive 的缓冲；每个 surface 保留对应节点变换。

场景继续使用 version 2 的 mesh_asset 字符串，加载模型时恢复其材质与贴图依赖。保存不会写入 GPU 句柄。材质绑定由渲染调用方拥有，早于缓存资源释放；FrameGraph 声明顶点/索引及采样纹理访问。

## Validation

- CPU：合法/损坏文件、accessor 边界、节点变换、多 primitive、图片解码、路径与注册表往返。
- 缓存：两个实例共享句柄，失败清理，World 在全部解析成功后更新。
- GPU：Bag/Lantern 带贴图渲染，Gas_Pump 多材质，场景重载与像素回读；回归原有内置场景。

## References

- [cgltf](https://github.com/jkuhlmann/cgltf)
- [stb_image](https://github.com/nothings/stb)
- [glTF 2.0 specification](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html)
- [ADR-0011](ADR-0011-scene-mesh-resource-paths.md)、[ADR-0018](ADR-0018-texture-subresources.md)
