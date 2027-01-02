# Cells and bodies: plan for the new domain

Status: **plan, not implemented.** The code still follows `grid-and-light.md` and `physics.md`. Until a stage below lands, those files win. A stage that changes an invariant updates them in the same commit.

## Goal

- One voxel size: the finest cell. Levels stop being a game rule.
- Resolution changes through one constant, 64 or 128 cells per meter. Sizes, speeds, and strength stay in SI units.
- Matter holds together by cohesion. A hit breaks it and leaves pieces of any shape.
- Cohesion and stickiness depend on the material.
- Two materials can form a third one under pressure or on contact.
- Unchanged: whole-cell motion on one axis, no interpolation, no rotation, no elastic bounce, and a domain that knows nothing about platform or graphics.

## Terms

| Term | Meaning |
|---|---|
| Cell | The smallest unit of matter. It refers to an appearance. |
| Appearance | Palette entry: material, color, emission. |
| Brick | 8×8×8 cells with an occupancy bitmask. |
| Shape | Immutable set of bricks in a local grid. Shared by pointer. |
| Part | One connected piece: a shape plus an integer world origin. |
| Grain | Irregular region of a part, with a size in meters. Cracks run along grain boundaries. |
| Seam | Breakable adhesive joint between two parts. |
| Recipe | Table row: two materials and a minimum pressure give a third material. |
| Cluster | Parts joined by seams. The unit of motion: one velocity, mass, and step remainder. Usually one part. |

## Model

```cpp
struct Material {
  double density, friction, kinetic_friction, clamp_accel;
  double fracture_j_per_m2;  // cohesion
  double grain_m;
  double adhesion_pa;        // sustained load a seam holds
  double adhesion_j_per_m2;  // hit energy a seam holds
  bool is_static;
};
struct Appearance { MaterialId material; Rgb color; Emissive glow; };

struct Shape {               // immutable
  Vec3i dims;
  Vec3i material_frame;      // keeps the grain pattern in fragments
  std::vector<BrickRef> bricks;  // empty, full with one look, or shared brick
  std::int64_t cells;
  std::uint64_t version;
};
struct GrainEdge { GrainKey a, b; float broken_m2; };
struct Part {
  PartId id; ClusterId cluster; Vec3i origin;
  std::shared_ptr<const Shape> shape;
  std::vector<GrainEdge> damage;  // only damaged edges
};
struct Cluster {
  std::vector<PartId> parts;
  Vec3d velocity, remainder;
  double mass; bool anchored, awake;
};
struct Seam { PartId a, b; std::array<float, 3> area_m2; float broken_m2; };
enum class RecipeKind { Compact, Mix };  // 2 cells -> 1, 2 cells -> 2
struct Recipe { MaterialId a, b; double min_pressure_pa; RecipeKind kind; MaterialId result; };
```

## Rules

### Storage

- Moving a part changes only its origin. Cells are never rewritten by motion.
- A brick full of one appearance allocates nothing.
- Static ground is many tile parts, never one huge part.
- Rejected: one world grid, because every step would rewrite cells and share them with the mesher.

### Cohesion and fracture

- Cells of one part that share a face are bonded. Bonds are not stored per cell.
- Cracks run along grains, not single cells. Breaking every cell bond of a 0.5 m cube makes 23 m² of surface at 64 cells/m and 47 m² at 128, so a per-cell rule would change strength with resolution. Cutting along 0.125 m grains gives 3.85 and 4.01 m².
- A grain comes from a deterministic function of position in the material frame, in meters. An intact part stores nothing. Repeated hits continue the same cracks.
- A hit does not know its source. Player, fall, and collision all use the same rule.
- A hit has energy in joules, a part, a **local** cell, a face, and a direction. It frees grains outward from the hit point, each costing `fracture_j_per_m2` times its remaining boundary area. Energy too small to free a grain stays as `broken_m2`.
- A collision gives the kinetic energy lost in the inelastic contact. Breakable sides share it equally; if only one side can break, it takes all of it.
- Collision energy below a small minimum is ignored, so resting contact and calm pushes never collect damage.
- Example: a 0.5 m plain cube is 87.5 kg. A 2 m fall gives about 1700 J, a 10 m fall about 8600 J.
- Starting values: plain 2667 J/m², crate 2000 J/m². They come from today's threshold of a level-1 cube, 2000 J and 1500 J, over the 0.75 m² that a cut into eight opens.
- After a hit, connected components of the grain graph become new parts. A digitized grain can itself be disconnected, so check its cells too.
- Fragments inherit velocity, remainder, appearance, and damage. Total mass is conserved.
- A piece below the minimum fragment volume joins the neighbor with the largest shared area.
- At the dynamic part limit, a hit leaves damage and creates no pieces.

### Contact and motion

- Broadphase is a hash of part bounds. Narrowphase compares brick bitmasks.
- The push chain and the slowest-first shared momentum from `physics.md` stay, but work on clusters. The result must not depend on ids.
- A cluster is supported only if its downward contacts lead to the floor or static matter. Two interlocked parts must not hold each other in the air.
- Order of a stack comes from the contact graph, not from `origin.y`.
- Side clamp uses the real side contact.
- Slip: if the center of mass of a supported cluster lies outside the convex hull of its support contact, seen from above, the cluster accelerates sideways, away from the support and toward its center of mass. It still moves by whole cells and falls once nothing holds it. Ordinary support friction does not stop a slip.
- A center of mass inside the hull or exactly on its edge stays. Two supports with the center between them hold.
- A blocked slip pushes like any other motion and stops at static matter.
- At first only the cluster's own mass counts, not what rests on it.

### Adhesion

- A seam forms on contact at low relative speed if either material is sticky. The larger adhesion of the two counts.
- Strength is proportional to contact area in m².
- Joined parts stay separate parts in one cluster, so they tear at the seam.
- A seam fails from hits and from load. Compression does not break it.
- A seam to static matter makes the cluster immovable, but its load is still checked, so it can be torn off.
- A sharp push loads seams over `kSharpPushSeconds`, not over one tick.
- There is no leverage: a long arm loads its seam only by weight.

### Material fusion

- A cell always holds one material. Fusion replaces materials, it never stores two in one cell.
- Recipes are data: `a + b + minimum pressure -> result`. The order of `a` and `b` does not matter.
- **Compact**: two touching cells become one. The result density is the sum of both, for example stone + stone gives stone 2. The freed cell is empty and ordinary motion closes the gap.
- **Mix**: two touching cells stay two and both take the result, for example water + soil gives mud. The result density is the mean. The minimum pressure may be zero.
- Mass is conserved. A recipe whose result density does not match is rejected when the table loads.
- Pressure is normal force over contact area in Pa, from resting load, pushes, and collisions.
- Each compaction step needs a much higher pressure than the previous one, so a tall pile does not collapse to the densest material by itself. A calm push must not compact stone.
- Conversions per tick are limited. The rest wait for the next tick. The result must not depend on ids.

### Light and paint

- Color and emission are per cell. Separate colors per face go away.
- A lamp is one light per part, scaled by its emitting area, with a limit on lamp count and a stable id.

### Snapshot

- The snapshot holds part id, origin, and a shared shape pointer, plus the journal. Cells are not copied.
- The domain provides a ray cast that returns part, local cell, and face.

## Stages

Each stage leaves the game playable, passes `ctest`, and is a separate change.

1. **Preparation.** Split the large test `main` into cases. Make 64 or 128 cells/m a build option. Add a ray cast by cell and a hit that carries a point.
2. **Storage.** Add `Shape` and `Part`. Keep `AddVoxel(level)` as a wrapper that builds a cube. Feed the mesher and light through a bridge that exports shapes as boxes; each box needs its own stable id because the light cache works by id. Replace EnTT with a dense table: no code iterates a registry view. The game must look and behave the same.
3. **Contact.** Bitmask narrowphase, support by reachability, slip, clusters of one part.
4. **Fracture.** Grains and hits in joules, from the player, falls, and collisions. Remove levels, `Split`, `Merge`, `EditGrid`, and the 65536 voxel limit.
5. **Snapshot, mesher, light.** Share shapes, cull faces by bitmask, walk bricks for occlusion, remove the box bridge.
6. **Adhesion.** Sticky material, seams, load, tearing.
7. **Fusion.** Recipe table, contact pressure, compaction, mixing.
8. **128 cells/m.** Domain tests at both resolutions, then the phone.

Later, separately: granular matter, digging the ground. Liquids come last: they need their own flow rules. Pressure in a liquid grows with depth, and recipes then use it. Until then, mixing is checked with solid materials.

### Tests

- Keep: fall, friction, stacks, clamp, shared momentum, wake and sleep, runtime, menu, input.
- Change: cell literals to meters, voxel counts, paint, mesh and light fixtures, fixed demo ids.
- Remove with stage 4: levels, alignment, `Split`, `Merge`, force depth, voxel limit.
- Add: interlocked parts fall together; mass is conserved by fracture; the same hit opens a similar area at 64 and 128; a seam holds just below its strength and tears just above it; an overhanging block slips off and a centered one stays; resting never adds damage; fusion conserves mass.

## Cost

Measured on one thread of a cloud VM, in throwaway benchmarks. There is no phone data.

| Work | 64 cells/m | 128 cells/m |
|---|---|---|
| Two 0.5 m cubes, full touching-face scan | 0.5–0.8 µs | 2–3 µs |
| Label all grains of a 0.5 m cube | 3–4 ms | 17–19 ms |
| Label all grains of a 1 m cube | 34 ms | 150–260 ms |
| Boxes for a 0.5 m cube cut into all its grains | 3988 | 16276 |

- One physics tick is 16.7 ms. At 128, label grains only near the hit and cache them.
- The box bridge is temporary: it does not scale to broken shapes at 128.
- Solving seam load took about 0.1 ms for 100 parts and 6 ms for 1000, so cluster size needs a limit.
- Estimate: the demo world is 3.47 million cells. As 8-byte brick references it is about 54 KB at 64 and 434 KB at 128.

## Risks

- Mesh and light cost after fracture, above all on the phone.
- Large hits at 128 stalling the physics tick.
- Changed feel of stacks and hits. Slip also moves blocks that stand on a corner today.
- Chain reactions: falling pieces break others, and compaction moves what rests above.
- The rule that a warm mesh is byte-identical to a cold one must survive stage 5.

## Decisions

Agreed with the user:

- Hit strength is plain energy and does not depend on who hits.
- Falls and collisions break parts.
- Overhanging parts slip off.
- Two materials can fuse into a third. Liquids come last.

Defaults until the user decides otherwise:

| Question | Default |
|---|---|
| Crack detail | 0.125 m grains, set per material |
| Tiny slivers | Join a neighbor |
| Ground can be dug | No |
| A torn sticky part sticks again | Yes, on the next slow contact |
| Compaction can be undone | No |
