# 渲染验证场景

- texture_check.rscene：第一方四色 quad、白色平行光与透视相机，验证纹理解码及采样的准确颜色。
- texture_mirrored.rscene：同一 quad，X 方向镜像并缩放 Y，验证绕序、法线与 UV。

由 misc/scripts/static_asset_gpu_regression.py 自动运行。人工可使用 `bin/debug/rover --scene main/builtin_assets/scenes/tests/texture_check.rscene --frames 8 --verify-rendering`。
