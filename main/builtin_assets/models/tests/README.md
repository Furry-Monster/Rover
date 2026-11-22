# Model verification assets

textured_quad.glb is a first-party generated glTF 2.0 asset: a two-triangle XY quad from (-1,-1,0) to (1,1,0), +Z normals, an embedded 2x2 RGBA PNG and a nearest/clamp sampler. Its image is red/green on the top row, blue/white on the bottom row; UV (0,0) selects the top-left image corner.

It is referenced by scenes/tests/texture_check.rscene and texture_mirrored.rscene. The GPU regression verifies known pixel colors, UV orientation, sampler behavior, lighting and mirrored transforms.
