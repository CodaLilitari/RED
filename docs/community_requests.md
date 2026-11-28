# Requests from the JK editing community

Ideas from the community's #editing discussion for what a modern JK editor should do, and their implementation status
in RED.

| Request | Status in RED |
|---|---|
| **Terrain with optimized adjoins.** | Implemented in core (`levelBuildOptimizedHeightmapTerrain` in `terrain_water_tools.hpp`): merges contiguous coplanar/near-coplanar cell regions into larger convex sectors and adjoins neighboring patches to stay within retail sector-per-frame budgets. |
| **Flowing water.** | Implemented in core & GUI (`levelBuildFlowingWaterChannel` and **Sector → Build Flowing Water Channel…**): configures underwater sectors/surfaces, derives tangent flow vectors along ordered chains, and generates retail-verified `SectorThrust` + `SlideWall` COGs. |
| **Sector thrust flow.** | Implemented alongside flowing water (including optional door/floodgate-gated startup and `arrived` thrust control verified via `compileCog`); full arbitrary fluid-fill simulation across branching graphs remains future work. |
| **Sculpted and painted terrain split into a 3DO per sector.** | Implemented in core (`levelBuildPerSectorTerrainModels` + `terrainSculptHeights` Raise/Lower/Smooth/Flatten strokes): exports seamless per-sector 3DO terrain tiles sharing exact boundary heights for retail per-sector frustum culling. |

The [community authoring priorities](product_roadmap.md#community-authoring-priorities) cover additional requests and
authoring problems from the editing communities. The [editor comparison](editor_comparison.md) covers GeoSith.
