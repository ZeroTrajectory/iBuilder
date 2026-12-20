# Metal 3 API migration matrix

Status: the selector and a CPU-testable GPU-address interval helper are now present as engine patch artifacts; no runtime NVN Metal 3 queue / encoder / binding path has yet been ported into iBuilder.
Date: 2026-12-20.
Target: iPad Pro 12.9-inch (2021), M1 / 16 GB, iPadOS 18.7.

## Exact sources compared

- iBuilder engine base: `seedds/nxnative` `c0c465fae981cc9b35f61e4042525d8ab8767568`, `dm/gfx/nvn/nvn_mtl.m` (35,761 lines; 632 textual MTL4 identifiers across 54 distinct identifier names). This is the engine base selected by this fork's `scripts/make-next-base.sh`, not the Swift app repository alone.
- D2R Mobile reference: `jhaizhou-ops/d2r-mobile` `13fe1eddf8377c59b90ee943922cf340d875abcb`, `dm/gfx/nvn/nvn_mtl.m` (6,603 lines; 66 `DM_NVN_M3` guards). Its `docs/OLDER_SYSTEMS.md` documents an iOS 18.0 / macOS 15.0 build.
- Manosaba Mobile reference: `iceorange-dev/manosaba-mobile` and its split `gfx/nvn/mtl/` / `gfx/nvn/core/` implementation. Its development records report the same graphics tests on Metal 4 and Metal 3.
- S2Arm reference: `jhaizhou-ops/S2Arm` commit `8860002a02aa7c21d3e80a9193be3037e14e125d`. Its direct NVN source has a runtime-selected M3 / M4 backend in one translation unit, a classic `MTLCommandQueue` + `MTLFence` path, per-slot `DmTable3` bindings, and an M3 sparse-texture implementation using `MTLHeapTypeSparse` + `MTLResourceStateCommandEncoder`. The repo declares iOS/iPadOS 18+ and macOS 15+ support. Its outer project is Apache-2.0; imported `graphics/nvn` code retains nxnative's MIT attribution, with kartnative-derived sparse placement work separately attributed.

These are design references, **not source-compatible drop-in patches**. iBuilder's pinned engine is substantially larger and has more advanced sparse / aliasing / 3D paths than these references.

## API migration matrix

| Area | iBuilder's current Metal 4 implementation | Existing Metal 3 reference pattern | Work required in iBuilder |
|---|---|---|---|
| Device and queue creation | Creates `MTL4CommandQueue` objects for the NVN stream and optional presentation queue; owns MTL4 allocator and command-buffer rings. | D2R creates a classic `MTLCommandQueue`; the M3 compile branch does not create the MTL4 queue or allocators. | Add a compile-time backend switch. For M3, use classic queue / command-buffer submission and completion handlers. Preserve the single NVN stream ordering assumptions; give uploads and presentation explicit queue/event rules. |
| Submission completion and fences | Uses MTL4 commit feedback, command-buffer allocators, and shared-event fence values. | D2R M3 uses `MTLCommandBuffer`, `addCompletedHandler:`, `encodeSignalEvent:value:`, `commit`, and the command buffer's GPU start/end times. | Translate every commit / wait / completion callback, including deferred releases, visibility results, upload completion, and frame pacing. Reuse cannot occur before the completion fence. |
| Render / compute / blit encoders | Uses MTL4 render / compute encoders and MTL4 encoder barriers; the M4 path folds some blits into compute encoders. | D2R M3 opens ordinary `MTLRenderCommandEncoder`, `MTLComputeCommandEncoder`, and `MTLBlitCommandEncoder`; its M3 `m4_end` wrapper simply ends encoding. | Add separate classic encoder wrappers. Do not mechanically retain M4 barriers: classic Metal's resource tracking and queue ordering have different semantics. Audit read-after-write, write-after-read, aliasing and pass continuation. |
| GPU-address binding | MTL4 argument tables retain GPU addresses and bind tables by shader stage. | D2R M3 keeps a GPU-address → `MTLBuffer` range table, resolves each address to buffer + offset, then calls `setVertexBuffer`, `setFragmentBuffer`, `setBuffer` and classic indexed draw methods. Manosaba has a more developed buffer-table implementation. | Replace address-table writes with indexed buffer/texture/sampler binding. The table must support iBuilder's dynamic pools, buffer replacement, subranges, aliasing, descriptor pools and every shader stage. A small fixed-capacity linear table is not sufficient evidence for iBuilder's workloads. |
| Residency | Uses `MTLResidencySet`, but M4-specific per-command-buffer naming and resource/alias visibility rules are intertwined with submission. | D2R's M3 path still creates an `MTLResidencySet`, registers allocations with `addAllocation:`, and attaches it to the classic queue. The newer iBuilder source comments that both classic and MTL4 command buffers can answer `useResidencySet:`. | This may be partially reusable on iOS 18: do not discard the residency-set model without measurement. Rework when and where sets are committed/named, especially across game, upload and present queues. Verify every allocation and parent texture / backing buffer remains resident for the complete GPU-use interval. |
| Barriers and cross-queue ordering | Contains explicit `MTL4VisibilityOptions`, before/after queue-stage barriers, and resource-alias visibility handling. | D2R M3 uses the classic command stream and completion events; Manosaba documents classic resource declarations / automatic tracking instead of M4 barriers. | High-risk correctness work. A same-queue path may rely on classic Metal's automatic hazard tracking, but cross-queue work needs explicit events and lifetime rules. Reproduce the dependency graph; do not delete barrier calls blindly. |
| Sparse textures and physical-page aliasing | Uses `MTL4UpdateSparseTextureMappingOperation`, placement heaps, tile allocation / retirement, 2D and 3D page mapping, and shared physical-page mappings. | S2Arm has a partial M3 route: `MTLHeapTypeSparse` + `MTLResourceStateCommandEncoder.updateTextureMapping`; live sparse heaps are declared with `useHeaps` on each M3 render / compute encoder. The implementation explicitly avoids adding sparse heaps to `MTLResidencySet` because its AGX tests reportedly crashed during residency enumeration. It covers eligible 2D / 2D-array textures, not 3D. D2R's inspected M3 source has no equivalent. | **Still a major unresolved blocker, but no longer a blank page.** Reuse S2Arm as a design reference for eligible 2D / array texture uploads. Separately preserve iBuilder's 3D sparse layout, virtual-pool aliasing, GPU-written tiles, page retirement and cross-pool writeback. S2Arm rebuilds the sparse texture when the NVN mapping generation changes and falls back to full-size textures for ineligible cases; neither behavior can be assumed safe for all iBuilder games. Do not globally disable sparse support. |
| Standard render / compute pipelines | Uses MTL4 compiler descriptors, specialized function descriptors and MTL4 pipeline descriptors. | D2R's M3 path uses ordinary `MTLDevice` / `MTLRenderPipelineDescriptor` / `MTLComputePipelineDescriptor` pipeline creation. | Route the complete M3 pipeline path through classic `MTLDevice` APIs. The existing `DM_PSO_MTL4=0` switch is only a pipeline-compiler choice; it does not switch the rest of NVN execution. |
| Pipeline archives and compile-time specialization | Uses `MTL4Compiler`, `MTL4Archive`, and `MTL4PipelineDataSetSerializer` for prebuild / capture / reuse. | S2Arm's NVN backend uses classic `MTLBinaryArchive` for M3 pipeline lookup / writing and keeps package / device archives keyed to GPU, OS and shader chain. Its code disables archive writes on iOS 18.0–18.3 after reported Metal writer crashes, while its notes report successful writes on 18.4 / 18.7.x. D2R's inspected M3 implementation has classic pipeline creation but no equivalent archive layer. | Port classic `MTLBinaryArchive` as an optional M3 cache with OS/GPU/chain identity and safe failure fallback. Validate the exact iOS 18.7 writer/read behavior; do not let archive failure block game launch. Keep M4 serializer APIs out of the M3 execution path. |
| Mesh / task pipeline path | Current engine builds `MTL4MeshRenderPipelineDescriptor` variants for native mesh pipelines. | S2Arm has M3 object / mesh argument-table emulation (`m3_bind_mesh`), classic per-slot object / mesh buffer and texture recording, and calls `drawMeshThreadgroups` / indirect draw on the older render encoder. Its `t_nvn_mesh.m` test exercises task + mesh, mesh without task, indirect arguments, and archive use in both M4 and forced M3 runs. D2R's inspected M3 source does not provide this coverage. | The route is demonstrably feasible, not an unknown API. Still rebase it against iBuilder's newer shader ABI, MTL4 mesh descriptors, task payload layout, indirect address handling and Metal3-family check. Require the M3 mesh test before supporting games that use NVN2 mesh/task draws. |
| MetalFX spatial / temporal scaling | Uses `MTL4FXSpatialScaler` / `MTL4FXTemporalScaler` and an MTL4 compiler. | No M3 implementation of these specific MTL4 scalers was found in D2R's older-API path. | Optional for initial correctness. Disable the M4-only scaler in the first M3 build and use the existing render/present fallback; add a classic scaler only after the main NVN path works. |
| GPU counters / timing | Uses `MTL4CounterHeap` and encoder timestamp writes. | D2R's M3 path uses `MTLCounterSampleBuffer` and stage-boundary counter sampling where supported. | Diagnostics only, not a game-rendering prerequisite. Port to stage-boundary sampling behind a support check; never let missing counters prevent the game from booting. |
| Runtime MSL compilation | The pinned engine has a runtime source path that explicitly sets `MTLLanguageVersion4_0`. | S2Arm's build emits separate helper metallibs: `metal4.0` for M4 and `metal3.2` with iOS 18.0 minimum for M3. | Port a truly separate MSL 3.2-compatible shader output / helper bundle and classic pipeline creation; audit dynamic shader source as well as embedded helpers. Keep runtime compile options / shader cache keys aligned, and re-stamp the shader chain whenever output changes. |
| Presentation | Has M4 command submission, feedback and optional separate present queue / MetalFX paths. | D2R M3 presents with classic `presentDrawable:` / `presentDrawable:afterMinimumDuration:` from a classic command buffer and its completion handler. | Port the complete drawable lifetime and swapchain synchronization. Start with one classic queue and a correct present; add independent presentation queues only after cross-queue synchronization is proven. |

## S2Arm M3 sparse-texture findings and limits

The S2Arm implementation is the first inspected reference in this audit to supply a concrete older-API mapping path for sparse NVN textures:

- `graphics/nvn/gfx/nvn/nvn_sparse_tex.inc` keeps two implementations: MTL4 placement-sparse mappings on the M4 path; classic sparse heaps on the M3 path.
- M3 creates a `MTLHeapTypeSparse` and a texture from that heap, then maps regions with `MTLResourceStateCommandEncoder` and `updateTextureMapping:mode:region:mipLevel:slice:`.
- Its comments report that adding the old sparse heap to the residency set caused an AGX driver crash while `commit` enumerated resources. Instead, the heap remains outside the residency set, is held by the texture, and is declared to each live M3 render / compute encoder using `useHeaps`. `m3_wait` performs the declarations; blit encoders do not call `useHeaps`.
- The implementation is deliberately selective: 2D / 2D-array, non-multisampled, supported compressed formats, device sparse support, NVN page / Metal tile alignment, and a minimum nominal size (default 64 MiB). It maps only pages reported as resident in the NVN virtual pool and deswizzles/uploads them in batches. It handles the Metal mip tail separately. A changed NVN mapping generation currently triggers a full rebuild / re-upload, not an incremental sparse remap.
- Its own source comments describe a GPU readback diagnostic, `DM_NVN_SPARSE_METAL_CHECK`, which compares uploaded pages against the intended bytes. The separate `t_nvn_sparse_tex.c` test is a core page-table / content-source test with a simulated page table; it does **not** by itself prove that the Metal sparse heap mapping works on an iOS device.
- iBuilder's c0 engine has additional 3D placement-sparse mapping, physical-page sharing / aliasing, GPU-write semantics, pool replacement, and shadow writeback. The S2Arm path is therefore a useful starting point for a subset of sparse uploads, not a complete substitute for iBuilder's MTL4 placement-sparse path.

S2Arm also has a native dual-backend smoke test, `graphics/nvn/tests/t_nvn_m3.m`, which is designed to run against a real Metal device and checks backend selection, submission completion/fence advancement, buffer copies, GPU texture upload/deswizzle readback, address lookup and presentation. The Makefile runs a forced `NXGAL_BE=mtl3` child as well as the default Metal 4 child. Its separate `t_nvn_be.c` is a pure-C selector test and needs no GPU. These test designs are useful, but the checked-in real-device compatibility list at the inspected commit contains no iPad entry; the public README's iPadOS 18+ platform claim should not be represented as proof of an M1 iPadOS 18.7 game run.

## Important source evidence

- iBuilder queue / allocator / argument-table creation: [nxnative c0, NVN initialization](https://github.com/seedds/nxnative/blob/c0c465fae981cc9b35f61e4042525d8ab8767568/dm/gfx/nvn/nvn_mtl.m#L1390-L1470).
- iBuilder MTL4 render binding and encoder wrappers: [nxnative c0, encoder / argument-table path](https://github.com/seedds/nxnative/blob/c0c465fae981cc9b35f61e4042525d8ab8767568/dm/gfx/nvn/nvn_mtl.m#L3370-L3475).
- iBuilder sparse tile operations: [nxnative c0, sparse mapping](https://github.com/seedds/nxnative/blob/c0c465fae981cc9b35f61e4042525d8ab8767568/dm/gfx/nvn/nvn_mtl.m#L7450-L7710).
- iBuilder runtime MSL 4.0 compile option: [nxnative c0, runtime source compilation](https://github.com/seedds/nxnative/blob/c0c465fae981cc9b35f61e4042525d8ab8767568/dm/gfx/nvn/nvn_mtl.m#L12270-L12295).
- iBuilder MTL4 archive / pipeline compiler: [nxnative c0, pipeline archive](https://github.com/seedds/nxnative/blob/c0c465fae981cc9b35f61e4042525d8ab8767568/dm/gfx/nvn/nvn_mtl.m#L17220-L17250).
- D2R classic queue and residency set: [D2R Mobile, initialization](https://github.com/jhaizhou-ops/d2r-mobile/blob/13fe1eddf8377c59b90ee943922cf340d875abcb/dm/gfx/nvn/nvn_mtl.m#L330-L360).
- D2R GPU-address buffer lookup and classic bindings: [D2R Mobile, M3 buffer table](https://github.com/jhaizhou-ops/d2r-mobile/blob/13fe1eddf8377c59b90ee943922cf340d875abcb/dm/gfx/nvn/nvn_mtl.m#L145-L195) and [classic encoder wrappers](https://github.com/jhaizhou-ops/d2r-mobile/blob/13fe1eddf8377c59b90ee943922cf340d875abcb/dm/gfx/nvn/nvn_mtl.m#L630-L710).
- D2R classic commit, completion and event fence: [D2R Mobile, submission](https://github.com/jhaizhou-ops/d2r-mobile/blob/13fe1eddf8377c59b90ee943922cf340d875abcb/dm/gfx/nvn/nvn_mtl.m#L850-L915).
- D2R dual-backend counter sampling: [D2R Mobile, GPU counters](https://github.com/jhaizhou-ops/d2r-mobile/blob/13fe1eddf8377c59b90ee943922cf340d875abcb/dm/gfx/nvn/nvn_mtl.m#L1625-L1740).
- S2Arm M3 backend selector: [`nvn_be.h`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_be.h) and [`t_nvn_be.c`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/tests/t_nvn_be.c).
- S2Arm M3 sparse heap mapping and encoder heap declarations: [`nvn_sparse_tex.inc`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_sparse_tex.inc) and [`m3_wait / m3_use_sparse_heaps`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_mtl.m#L2260-L2300).
- S2Arm page-table semantics test (simulated page table, not an iOS Metal device test): [`t_nvn_sparse_tex.c`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/tests/t_nvn_sparse_tex.c) and [its Make target](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/runtime/tests/mk/nvn_sparse_tex.mk).
- S2Arm dual-backend GPU smoke: [`t_nvn_m3.m`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/tests/t_nvn_m3.m) and [`graphics/nvn/Makefile`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/Makefile).
- S2Arm M3 mesh/task stages: [`m3_bind_mesh` and classic `drawMeshThreadgroups`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_mtl.m#L2460-L2575), [M3 mesh integration test](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/tests/t_nvn_mesh.m), and [dual-backend mesh Make target](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/runtime/tests/mk/nvn_mesh.mk).
- S2Arm M3 pipeline archive: [classic `MTLBinaryArchive` implementation](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/pso_archive.h) and [M3 archive / platform gate notes](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/pso_archive.h#L22-L70).
- S2Arm M3 offline helper shader builds: [`graphics/metal/Makefile`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/metal/Makefile), which builds a separate iOS 18 / Metal 3.2 helper-metallib set.
- S2Arm platform and evidence limits: [`README.md`](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/README.md), [validation evidence](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/docs/validation/EVIDENCE.md), and [real-device game list](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/docs/兼容性清单.md).

## Newly confirmed blocker: the command recorder is also Metal 4-specific

The first implementation slice is larger than the entry points in `nvn_mtl.m`. iBuilder's recorder/replay layer is a second, separately compiled NVN component and currently records Metal 4 object types and selectors directly:

- In the pinned iBuilder `nvn_rec.h`, the replay switch creates a Metal 4 command buffer (`RO_CB_NEW`), begins it with an `MTL4CommandAllocator`, ends it, and handles commits through `MTL4CommitOptions` and `g_q4` (`RO_CB_NEW` through `RO_COMMIT_REAL`, approximately lines 246–271).
- The same replay switch creates `MTL4RenderCommandEncoder` / `MTL4ComputeCommandEncoder`, sets `MTL4ArgumentTable` objects and resource IDs, and dispatches MTL4-only draw/copy/acceleration-structure/timestamp operations (approximately lines 273–338). Merely making `mtl_init_once()` choose a classic queue would leave this layer calling unavailable APIs.
- The S2Arm reference makes the corresponding change in its own `nvn_rec.h`: it adds M3-specific recorder operations such as `RO_M3_WAIT`, `RO_M3_UPD`, `RO_M3_BUF`, `RO_M3_TEX`, `RO_M3_SMP`, `RO_CB_BLIT`, `RO_CE_BEGIN_D` and `RO_COMMIT_M3`; the replay then uses classic render/compute encoders, classic per-stage buffer/texture/sampler setters, and a completion-handler-based commit. See its replay switch at lines 144–248 and the `rec_cb_new` / `rec_commit_m3` adapters at lines 459–471.
- S2Arm's `m3_cb()` creates a classic `MTLCommandBuffer`; `m3_commit()` translates feedback callbacks to `addCompletedHandler:`, encodes an optional `MTLSharedEvent` signal, and commits. It deliberately has no MTL4 allocator / begin / end lifecycle. Its M3 encoder path also resolves GPU addresses to real buffer + offset before binding. These are semantic changes, not typedef substitutions.

Source references:
- [iBuilder pinned recorder/replay source, `nvn_rec.h`](https://github.com/seedds/nxnative/blob/c0c465fae981cc9b35f61e4042525d8ab8767568/dm/gfx/nvn/nvn_rec.h#L240-L338).
- [S2Arm dual-backend recorder/replay switch](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_rec.h#L136-L248).
- [S2Arm classic command-buffer / commit adapter](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_rec.h#L459-L471).
- [S2Arm M3 buffer-address resolver and binding support](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_mtl.m#L410-L470).

### First source patch boundary

For this iBuilder revision, the first *buildable* Metal 3 slice must be treated as one coordinated patch set, not a queue-only patch:

1. `nvn_mtl.m`: select the Metal 3 backend before any MTL4 object is created; keep a classic `MTLCommandQueue`, residency policy, `MTLFence` and shared-event completion state; branch upload and main submission creation.
2. `nvn_rec.h`: add a classic command-buffer lifecycle and completion adapter; branch replay of render, compute, blit, draw-indirect, copy and event operations; keep the existing M4 recorder path unchanged.
3. `nvn_mtl.m` encoder/binding helpers: provide classic encoder wrappers, per-stage binding tables and a complete GPU-address-to-buffer-range resolver. Validate buffer subranges, texture/sampler slots, object/mesh stages, indirect/index addresses and aliasing.
4. Presentation: first use a single classic queue and classic drawable presentation; do not bring over the independent M4 present queue or MetalFX path in this first slice.
5. Build products: produce an iOS 18-compatible host dylib and MSL 3.2 helper libraries, with a distinct shader-chain/cache identity.

The current host recipe has a specific hook for these changes: `scripts/build-host.sh` applies host-level patches in `engine-patches-next/host/00[1-9][0-9]-*.patch` to the compiled copy of `nvn_mtl.m` after the earlier host patches; it verifies these patches were applied through `engine-patches-next/load/0210`. Thus a future source patch must be wired into that compile-copy path and the host manifest, not merely committed in the app project. The recipe currently reports device targets beginning at iOS 26.0, so the host build target and final dylib load command must also be deliberately changed and checked for iOS 18.7.

No part of this recorder/queue/encoder source port has been committed yet. This section records the verified patch boundary; it is not a claim that the M3 backend already builds.

## Correctness-first M3 path: keep deferred encoding off initially

A useful simplification is verified in S2Arm's exact M3 recorder implementation. Its `rec_on()` keeps Metal 4's deferred encoder thread enabled by default, but on Metal 3 it enables that thread **only** when `DM_NVN_ENC_THREAD=1` is explicitly requested. The source comment says the older encoder and argument-table bindings need additional adaptation, so the conservative M3 default is direct encoding on the submit thread.

That suggests a smaller first iBuilder source port:

1. On Metal 3, make `rec_on()` default to false (with explicit opt-in deferred until the M3 recorder path is complete).
2. Make `rec_cb_new()` return a classic `MTLCommandBuffer` from the M3 queue when the recorder is off; Metal 4 continues to return the current M4 buffer or `DmRecCB` exactly as before.
3. Add the M3 commit adapter: wait for queued CPU uniform copies before committing, translate commit feedback into classic command-buffer completion handlers, encode the optional shared-event signal in the command buffer, and submit to the M3 queue. Keep upload-batch and present ordering explicit.
4. Have `rec_table()` pass the M3 table object straight through; do not wrap it in the Metal 4 deferred `DmRecTable`.
5. Implement direct classic render / compute / blit encoder wrappers in `nvn_mtl.m`, including `MTLFence` ordering, GPU-address-to-buffer-range resolution, per-stage buffer/texture/sampler bindings and resource lifetime declarations.

With this direct-submit M3 mode, the existing `nvn_rec.h` M4 opcode replay switch is not invoked for M3: the M3 path does not create `DmRecCB` / `DmRecEnc` stand-ins. This avoids making the first correctness build depend on translating every recorder opcode to a classic Metal equivalent. It does **not** avoid porting the underlying rendering operations; those still need the direct M3 encoder and resource-binding branches.

### Deferred-encoder opcode delta (must be addressed before M3 threading is enabled)

The pinned iBuilder c0 recorder and the inspected S2Arm M3 recorder are not drop-in equivalents. The source comparison finds 15 opcode names present only in iBuilder's current recorder and 18 present only in S2Arm's M3-aware recorder.

| iBuilder-only recorder operations | Meaning / M3 work still needed |
|---|---|
| `RO_CB_BLOCK`, `RO_Q_BLOCK`, `RO_NOTE` | Callback ordering and encode-thread progress notes. Preserve their ordering semantics when/if deferred M3 encoding is re-enabled. |
| `RO_C_AS_BUILD`, `RO_C_AS_REFIT`, `RO_C_AS_COPY`, `RO_C_AS_SIZE` | MTL4 acceleration-structure encode operations. They need an older-API route or an explicit, tested unsupported result on M1; do not silently drop them. |
| `RO_C_TGMEM` | Threadgroup-memory sizing. Check classic compute-encoder selector parity and include it in recorder tests. |
| `RO_C_COPY_BT_OPT`, `RO_C_COPY_TB_OPT` | Optimized buffer/texture copy variants. Map to the right classic blit operation and preserve options, offsets, slices and regions. |
| `RO_R_AMP`, `RO_R_CMAP`, `RO_R_DBND` | Vertex amplification, logical-to-physical attachment mapping and depth-test bounds. Establish classic API equivalents or a documented emulation / unsupported path. |
| `RO_T_ADDR_STRIDE`, `RO_T_RESOURCE` | Metal 4 argument-table address/stride and resource-ID operations. Map them to M3's real per-stage buffer / texture / sampler bindings and validate every slot. |

Conversely, S2Arm's additional `RO_M3_WAIT`, `RO_M3_UPD`, `RO_M3_MB`, `RO_M3_BUF`, `RO_M3_TEX`, `RO_M3_SMP`, `RO_CB_BLIT`, `RO_CE_BEGIN_D`, `RO_COMMIT_M3` and buffer-backed indirect-draw / dispatch operations exist to replay classic Metal calls on the optional encoder thread. They are useful reference code, but need not all be imported for the initial direct-submit M3 path.

This keeps the first M3 milestone focused on correctness and gives an explicit performance trade-off: **M3 direct encoding first; M3 deferred encoding only after its extra opcode set and tests are complete.** The Metal 4 path keeps its current deferred-encoding behavior.

Source evidence:
- [iBuilder c0 recorder, `rec_on()`, M4 opcode enum and replay](https://github.com/seedds/nxnative/blob/c0c465fae981cc9b35f61e4042525d8ab8767568/dm/gfx/nvn/nvn_rec.h#L80-L110) and [replay / callback / note operations](https://github.com/seedds/nxnative/blob/c0c465fae981cc9b35f61e4042525d8ab8767568/dm/gfx/nvn/nvn_rec.h#L240-L345).
- [S2Arm M3-specific recorder default](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_rec.h#L105-L132).
- [S2Arm classic command-buffer creation / commit routing](https://github.com/jhaizhou-ops/S2Arm/blob/8860002a02aa7c21d3e80a9193be3037e14e125d/graphics/nvn/gfx/nvn/nvn_rec.h#L459-L489).

## First source artifact committed: backend selector and CPU test

The branch now contains its first executable engine-source patch artifact: `engine-patches-next/base/0302-nvn-metal-backend-selector.patch`. Because `scripts/make-next-base.sh` applies every patch in `engine-patches-next/base/*.patch` after 0301, this patch adds:

- `dm/gfx/nvn/nvn_be.h`: a pure-C selector that chooses Metal 3 on systems below iOS/macOS 26, chooses Metal 4 only when the OS is 26+ and the device reports the Metal 4 GPU family, and accepts the explicit `NXGAL_BE=mtl3` override.
- `dm/gfx/tests/t_nvn_be.c`: ten CPU-only cases for OS / GPU-family / override combinations.
- `dm/gfx/tests/Makefile`: a no-game-data build target for the selector test.
- `scripts/build-host.sh`: includes `nvn_be` in the optional `HOST_TESTS=1` self-test list.

**Verification performed:** both changed Makefile hunks were checked against the exact pinned nxnative `c0c465fa` file and matched without fuzz. The selector test was compiled with Clang using `-std=c11 -O2 -Wall -Wextra -Werror` and ran successfully: 10 cases, 0 failures.

**Scope limit:** this patch does not yet include the selector from `nvn_mtl.m` or create any Metal objects. It does not switch the runtime backend, add a classic queue, bind resources, compile MSL 3.2, or build a host dylib. It is a tested pure-C foundation for the subsequent runtime patch, not a Metal 3 compatibility milestone by itself.

## Second source artifact committed: GPU-address interval index

The branch now also contains `engine-patches-next/base/0303-nvn-metal3-gpu-address-spans.patch`. It adds `dm/gfx/nvn/nvn_mtl3_spans.h`, a portable C interval index intended for the M3 resolver that translates a GPU virtual address into a resident buffer token and byte offset. Ranges are half-open, kept sorted, reject overlap and overflow, permit adjacency, and remove only an exact base/token pair so a stale resource release cannot remove a replacement allocation at a reused address.

The patch adds `t_nvn_mtl3_spans.c` and a no-game-data Makefile target. The test was compiled with Clang using `-std=c11 -O2 -Wall -Wextra -Werror` and passed **674 checks, 0 failures**, covering empty tables, exact boundaries, gaps, out-of-order insertion, adjacency, overlap rejection, invalid ranges, removal/reuse, dynamic growth and lookup over 257 intervals. The new target is also included in `scripts/build-host.sh`'s `HOST_TESTS=1` self-test loop.

Before using this as the production resolver, the M3 integration must audit whether iBuilder can create overlapping GPU-address ranges or multiple buffer wrappers over aliased storage. This helper deliberately rejects overlap instead of guessing which buffer should win; any real aliasing case must be modelled and tested explicitly.

**Scope limit:** this is the data structure for a future `m3_buf_add / m3_buf_del / m3_buf_at` adapter; it is not yet connected to iBuilder's `res_add_at / res_remove`, and no current `nvn_mtl.m` call site uses it. It does not create a Metal queue, encode a draw, or enable Metal 3 gameplay. Its purpose is to make the address-resolution primitive independently testable before it is placed under the residency lock.

## Third runtime-adjacent artifact: optional residency address audit

A host-only patch is now present at `engine-patches-next/host/0015-nvn-mtl3-gpu-address-audit.patch`. It includes the portable span helper from base patch 0303 and hooks it into the existing `res_add_at` / `res_remove` lifecycle under `g_res_mu`.

It is deliberately opt-in: set `DM_NVN_M3_ADDR_AUDIT=1` to record each resident `MTLBuffer.gpuAddress .. gpuAddress + length` interval, verify lookup at the first and last byte, and remove the exact buffer token when residency is retired. If an overlap, invalid interval or inconsistent removal is observed, the audit table is discarded and a diagnostic is logged; the existing Metal 4 renderer continues unchanged. With the variable absent, this patch adds no interval-table operations to the normal resource path.

This distinction matters for iBuilder: its large guest pools can overlap in CPU memory and its pool / sparse paths can alias backing storage, but the M3 resolver must map **Metal GPU virtual addresses**, not guest CPU addresses. Two distinct `MTLBuffer` wrappers over shared CPU pages can therefore remain two independent entries when their Metal GPU ranges differ. Base patch 0304 adds a corresponding semantic test; the span suite now passes **680 checks, 0 failures** under local Clang (`-std=c11 -O2 -Wall -Wextra -Werror`).

**What this audit does not prove:** it only sees buffers that enter the existing residency registration path; it does not prove every address-bearing NVN binding has been registered, and it is not the M3 resolver used by draw/dispatch. The host patch has not yet been compiled in the complete Apple host worktree or run on an iPad. It is a runtime observation hook to de-risk the later resolver, not an enabled Metal 3 backend.

## Direct-submit function mapping against the pinned engine

The M3 reference's useful code is not a standalone set of functions. It changes a group of existing seams together:

| Seam | iBuilder c0 source | S2Arm M3 behavior | Porting constraint |
|---|---|---|---|
| Backend initialization | `mtl_init_once()` creates the old `g_q` for auxiliary work, then requires Metal4 and creates the MTL4 queues / residency state. | Selects `g_m3` before creating MTL4-only objects; creates `g_q3`, `g_fence3` and M3 tables when on the older backend. | Add a classic game queue, but do not create or dereference allocators, MTL4 queues, MTL4 argument tables or MTL4 compilers on the M3 branch. Reconcile the existing auxiliary `g_q` and all queue users first. |
| Command-buffer end | `m4_end()` emits MTL4 stage/queue barriers and then ends the encoder. | On M3, updates `g_fence3` on render or blit encoders and ends them; M4 retains its full-barrier / producer-coverage logic. | Preserve iBuilder's game-barrier and alias-flush rules. A single fence update is not automatically equivalent to MTL4 visibility or resource-alias barriers. |
| Resource tables | `g_vt/g_ft/g_ct/g_up_ct/g_ot` are `MTL4ArgumentTable` objects, with GPU addresses, resource IDs and argument-table binding. | `tab_new` returns `DmTable3` on M3. It stores buffer + offset, texture and sampler slots; `m3_table_apply` sends changed slots to the appropriate classic encoder stages. | Rebuild all stage tables, including task/object/mesh, upload and present tables. Validate slot limits and stale-slot clearing; do not simply cast the table object. |
| GPU address lookup | MTL4 shader / draw calls consume GPU virtual addresses directly; the host maintains NVN pool / span maps. | `m3_buf_at` finds a resident `MTLBuffer` whose GPU-address interval contains the requested address and returns its offset; direct and indirect draw/dispatch wrappers then call classic buffer-based selectors. | Reuse iBuilder's actual pool ownership and residency lifetime. Test addresses at pool boundaries, subranges, chunked pools, retired pools, converted vertex buffers and indirect records. |
| Render / compute / copy | `enc_r_begin_pass`, `enc_c_begin`, `enc_b_begin` create MTL4 encoders; draw and dispatch wrappers pass GPU addresses or MTL4 tables. | Branches to classic render / compute / blit encoders, waits on `g_fence3`, applies per-stage tables before each draw/dispatch, and resolves indirect/index addresses to buffer + offset. | iBuilder has more draw-barrier, copy-hazard, feedback, attachment and profiling logic than the reference. Port the wrapper behavior with iBuilder's semantics intact. |
| Resource residency | iBuilder's residency manager includes shared pools, aliased resources, placement sparse textures, recycled heaps and deferred release. | S2Arm reuses a queue residency set for ordinary M3 resources, but keeps classic sparse heaps out of it after an observed AGX residency-commit crash; render/compute encoders explicitly `useHeaps` for live sparse heaps. | Keep iBuilder's resource ownership / retire rules; branch how resources are made visible to each backend. Sparse heap treatment is a separate M3 implementation, not a general rule for all heaps. |

The iBuilder source has some matching function names (for example `mtl_init_once`, `m4_end`, `enc_r_begin_pass`, `enc_r_end_pass`, `enc_c_begin`, `enc_b_begin`, `res_add`, `res_remove`), but the surrounding implementation has evolved. The source audit therefore uses these as mapping anchors only; function-name overlap is not proof of identical lock order, lifetime, barrier or queue semantics.

### Initial direct-submit implementation boundary

The first M3 code batch should cover only the direct-submit mode:

- Backend choice and M3 queue/fence creation in `mtl_init_once`.
- M3 classic command-buffer creation, feedback/completion and event signaling in the `nvn_rec.h` adapter, with deferred encoding disabled by default on M3.
- `DmTable3` storage and per-stage binding, GPU-address-to-buffer-range resolution, and classic render / compute / blit wrappers.
- Completion-based resource retirement, upload ordering and one-queue drawable presentation.
- A minimal M3 device smoke test for submit completion, fence progress, resource binding, direct/indexed/indirect drawing, compute dispatch, copies, texture readback and present.

Do not yet port MTL4's producer-coverage optimizations, independent present queue, MetalFX, counter heaps or pipeline-archive specialization. Keep these optional / disabled until the core path passes. Sparse textures, object/mesh and shader MSL 3.2 remain explicit follow-up gates; they are not implied by a successful first triangle test.

## Patch routing and host-build integration

The source port must be split across the repository's three patch layers. This is not interchangeable:

- `engine-patches-next/base/*.patch` is applied by `scripts/make-next-base.sh` to the synchronized engine tree, after the four current base patches (0202, 0203, 0206 and 0301). The recorder header `dm/gfx/nvn/nvn_rec.h` belongs here: it is part of the engine tree consumed by the host compile and is not eligible for the later single-file host patch hook.
- `engine-patches-next/host/00[1-9][0-9]-*.patch` is copied into the host build's patch directory. The existing `engine-patches-next/load/0210-host-patches-after-0013-on-nvn-mtl-copy.patch` changes the external `load/prebuild_loadable.sh` recipe so host patches numbered 0014 and later are applied to the isolated `nvn_mtl.m` source copy, after patches 0007–0009. That hook explicitly rejects a patch that changes any file other than `dm/gfx/nvn/nvn_mtl.m`. It is suitable for changes that must be made to the exact NVN Objective-C source copy that is compiled; it cannot carry the `nvn_rec.h` changes.
- A coordinated implementation will therefore need a base patch for the recorder/replay contract (and any shared engine changes), plus one or more host patches for the final `nvn_mtl.m` compile-copy where ordering after 0009 matters. The resulting build manifest must list both sets and their hashes.

### Host build is not self-contained in this fork

`scripts/build-host.sh` requires `IBUILDER_HOST_WORKTREE` (or its documented aliases) and stops when it is unset. The worktree must contain `out-stage/`, `tools/`, `load/`, `paches/`, `out-stage/out-video/` and the prebuilt `out-load-ui/` used by its export checks. The script copies these inputs to a temporary mirror and runs that worktree's `load/prebuild_loadable.sh` and `tools/build_host_ios.sh`; it also requires an Apple toolchain (`xcrun`, Xcode and the iPhoneOS SDK). This is separate from `scripts/make-next-base.sh`, which synchronizes the engine with NX2Apple's `tools/engine.py` and `patches/series`, then applies the base patches. The pinned public NX2Apple tree inspected for this port supplies those engine-sync inputs, but not the required `load/`, `paches/` or generated host worktree outputs.

The repository's current `.github/workflows/build-ipa.yml` does not fill this gap: it fetches the prebuilt host archive pinned in `sidestore/engine-inputs.env` and builds the app half. It does not run `scripts/build-host.sh` or compile the NVN engine. Pinning that workflow to an Xcode 27 runner therefore does not by itself produce a Metal 3 host.

There is also a concrete deployment-target blocker in the current host recipe: the build manifest records `arm64-apple-ios26.0` for the device host and `arm64-apple-ios27.2-simulator` for the simulator host. The M3 work needs a separate iOS 18 device target and an actual dylib load-command check. Changing the Swift app's deployment target or `DeviceCompat.swift` alone does not change this host target.

**Build prerequisite before an IPA attempt:** provide or reconstruct a complete, reproducible host worktree and its non-source build inputs for the Xcode runner; then change the device target and prove the generated host's `minos` is at or below iOS 18.7. Until this exists, an app-only CI run can at best package the old prebuilt host and cannot validate the Metal 3 source port.

## Recommended implementation order

1. Port `nvn_mtl.m` and the `nvn_rec.h` direct-submit adapter together: add M3 queue / command-buffer / event-fence lifecycle and keep deferred encoding disabled on M3 initially; retain the Metal 4 recorder path unchanged.
2. Port direct render / compute / blit encoder wrappers and GPU-address-to-buffer binding, with tests for every binding slot, indexed / indirect draws, threadgroup memory and all copy forms. Only then consider enabling M3 deferred encoding.
3. Establish correct resource residency and synchronization on the target queue arrangement; test pool reuse, uploads, render-target aliases and present ordering.
4. Port classic pipeline compilation and compatible shader language selection. Keep M4 pipeline archives and MetalFX off in the first M3 build.
5. Resolve sparse NVN semantics and native mesh/task use before claiming support for games that exercise them.
6. Add the same dual-backend graphics tests and screenshot-golden gate used by the reference projects; then build an iOS 18 host and test on the actual M1 iPad.

## Acceptance rule

A Metal 3 build is not accepted because it compiles or installs. It must pass the M3 graphics tests, the screenshot-golden test, host/app regression tests, and a real iPadOS 18.7 run that boots representative Switch titles and exercises render, compute, uploads, resource aliasing and presentation. Sparse or mesh workloads must be covered or explicitly identified as unsupported; no blanket compatibility claim is allowed before that evidence exists.
