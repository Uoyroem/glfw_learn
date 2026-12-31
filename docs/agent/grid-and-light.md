# Grid and light

- Grid resolution is `kGridResolution`, currently 64. There are six levels, size 2 through 64. Move step `kGridStep` is 1 cell.
- Level 1 is 0.5 m, so 1 m = 64 cells now. That cell count follows the grid. A later 6→7 step doubles stored cell origins and raises the grid to 128.
- Positions stay in cells. Section, hash, light, camera, and physical constants convert from meters through `kCellsPerMeter`.
- `AddVoxel` takes a level. Level 1 gives size 2, level 2 gives size 4, level 6 gives size 64.
- A larger size is a smaller voxel: extent is `kGridResolution / size`. Size 4 is half the extent of size 2. The finest voxel is 1 cell.
- `kMaxVoxelSize` is currently 64 and matches the grid resolution. Raise it only through this constant.
- Placement requires the origin to be aligned to the voxel extent. Movement is a grid step.
- An adapter section is 4 m, 256 cells on the current grid. It is not the voxel size.
- The overlap hash cell is 0.125 m, 8 cells on the current grid.
- Mesh and face culling work in units of this grid. A neighbor covers only its own rectangle on a face, even if the voxel has already moved by a step and is no longer aligned to its own extent.
- Occupancy stays exact to the cell. There is no interpolation. The picture shows the last integer occupancy. If presentation lags, it jumps to that last integer state and does not queue poses.
- Light uses one shared occlusion ray for lamps and the sun. Flood fill is not used.
- A lamp uses inverse-square falloff. Distance is in meters, cutoff is 4 m, minimum distance is 0.25 m. Intensity is half of max at 1 m. Ambient is 0.05 of that intensity. The lamp is dark at the cutoff.
- The sun is directional with constant irradiance.
- `SampleLight` computes received light at the query cell. A foreign solid voxel on the ray occludes the source. Occlusion walks the overlap hash along the ray, not every cell of a 50 m sun query.
- A world change writes `LightUpdated`. Dirty bounds cover the lamp cutoff and the sun-shadow extrusion opposite the sun for `kSunRayMeters`. Presentation rebuilds sections that still have a voxel origin or an existing GPU mesh. Empty halo sections stay out of the first upload.
- The mesher samples light at the corners of a visible face and colors each vertex separately. If the corners differ, the face is split, but no deeper than 16×16 samples. One quad stays when the corner light is the same.
- A session keeps a source-split light sample cache. Bootstrap fills it on the caller thread. After the mesh worker starts, that worker owns the cache. Cache invalidation diffs occupancy of the last voxel list against the job snapshot. It ignores `LightUpdated` and `FaceChanged`. Split and merge replace lamp ids. A `Build` reads only cache entries of that job snapshot generation. The cache uses the same `DistanceToBox`, `LampFalloff`, and `SegmentHitsBox` rules as `Compute`.
