# Static asset fixtures

These are first-party, generated inputs for the glTF importer and image decoder.

- triangle.gltf + triangle.bin: one indexed triangle with position, normal and UV; two nodes share its mesh beneath a translated parent. The second node has a mirrored, nonuniform scale.
- checker.png: 2x2 RGBA8. Source rows are red/green, then blue/white. It tests channel decoding and row orientation.
- color.jpg: 2x2 RGB, approximately (200, 40, 20); JPEG checks use a tolerance.

Tests copy these files into temporary directories before mutating them. Production loader code reads through FileAccess.
