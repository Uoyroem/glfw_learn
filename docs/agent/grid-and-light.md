# Grid and light

- Grid resolution is `kGridResolution`, currently 4096. Move step `kGridStep` is 1 unit of that grid, so movement looks smooth.
- Level 1 is 0.5 m, so 1 m = 4096 cells. Positions stay in cells. Physical constants are given in meters.
- `AddVoxel` takes a level. Level 1 gives size 2, level 2 gives size 4, level 3 gives size 8.
- A larger size is a smaller voxel: extent is `kGridResolution / size`. Size 4 is half the extent of size 2.
- `kMaxVoxelSize` is currently 4096 and matches the grid resolution. Raise it, for example to 8192, only through this constant.
- Placement requires the origin to be aligned to the voxel extent. Movement is a grid step.
- An adapter section is scaled with the grid. It is not the voxel size.
- Mesh and face culling work in units of this grid. A neighbor covers only its own rectangle on a face, even if the voxel has already moved by a step and is no longer aligned to its own extent.
- Light lives on the level-12 grid. One brightness step is `kLightStepCells`, currently 1 cell. Range `kMaxLightReachCells` is 3840, about 1 m. Maximum `kMaxLightLevel` is 15. Ambient `kAmbientLight` is 4.
- An emissive block stores `Emissive` on the voxel, not on a face. The field is not stored in every cell: `SampleLight` computes brightness at the query point, and one cell of distance removes one brightness step. A foreign solid voxel on the ray occludes the lamp. A world change writes `LightUpdated` and rebuilds sections inside the light radius.
- The mesher samples light at the corners of a visible face and colors each vertex separately. If the corners differ, the face is split, but no deeper than 16×16 samples. One quad stays when the corner light is the same.
