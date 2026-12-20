# Metal 3 / iPadOS 18 compatibility port

Status: initial source audit; no compatibility claim yet.
Target device: iPad Pro 12.9-inch (2021), Apple M1, 16 GB RAM, iPadOS 18.7.
Working branch: `metal3/ipados18`.
Audit date: 2026-12-20.

## Goal

Keep `main` aligned with upstream iBuilderNX and develop an isolated build that can install and run on the M1 iPad Pro under iPadOS 18.7. The target is a genuine Metal 3 execution path, not an app that merely lowers its deployment target or bypasses a device check.

The first scope is M1 + iPadOS 18.x. Broader devices and older OS versions are out of scope until this target is proven.

## Repository baseline

- Fork: `ZeroTrajectory/iBuilder`.
- Fork `main` and upstream `Absenti/iBuilder` were both at `aaf8104223eb96726d8009ca4c389209de4fdfad` (2026-12-18, v0.2.6 release metadata commit) at the start of this work.
- The working branch was created from that `main` commit. Do not develop directly on `main`.
- The app project's deployment target in `ios-app/project.yml` is currently iOS 17.0. This does not mean the game engine supports iOS 17/18.
- `ios-app/HyperCore/App/DeviceCompat.swift` sets `requiredOS = 26` and checks `MTLGPUFamilyMetal4`.
- That file documents the bundled engine host as having an iOS 26 minimum OS load command. Lowering the Swift app's deployment target alone therefore cannot make the host load on iPadOS 18.
- Current build documentation asks for macOS + Xcode 27, Rust, .NET 9, CMake, XcodeGen, ldid and Python 3. GitHub's Xcode 27 Apple-silicon runner is now generally available; this branch pins `.github/workflows/build-ipa.yml` to `runs-on: xcode-27` and updates `docs/BUILDING.md` accordingly. This removes the old Xcode 26.6 CI limitation for the app build, but the workflow still fetches the prebuilt host from `sidestore/engine-inputs.env` and does not rebuild the NVN engine.

## Source patch artifacts

The branch now has a small, CPU-testable engine patch at `engine-patches-next/base/0302-nvn-metal-backend-selector.patch`. It adds a pure-C Metal 3 / Metal 4 selector, a ten-case `t_nvn_be.c` test and a no-game-data Makefile target; `scripts/build-host.sh` includes that test in its optional `HOST_TESTS=1` gate.

The selector test has been compiled in this work session with Clang (`-std=c11 -O2 -Wall -Wextra -Werror`) and passed all 10 cases. The Makefile patch contexts were checked against the exact pinned nxnative `c0c465fa` source.

This is the first source-code patch artifact, but it is intentionally only a selector foundation. `nvn_mtl.m` does not yet call it, no M3 queue / command-buffer / encoder path has been added, and no host or IPA has been built. Do not treat this commit as a runtime Metal 3 port.

### Second source patch: GPU-address span index

The branch now contains `engine-patches-next/base/0303-nvn-metal3-gpu-address-spans.patch`. It adds a portable C interval index for the Metal 3 GPU-address resolver, plus a no-game-data test target. The index resolves half-open GPU-address ranges to a resource token and byte offset; it rejects overlapping ranges, zero-length buffers, overflow and duplicate tokens, and removes resources by exact base/token identity.

The new `t_nvn_mtl3_spans` test was compiled with Clang (`-std=c11 -O2 -Wall -Wextra -Werror`) and passed **674 checks, 0 failures**. The test was added to the optional `HOST_TESTS=1` self-test sequence.

This is still only a portable helper. It is not yet wired into `res_add_at` / `res_remove`, the Metal renderer has no `m3_buf_at` call site, and no classic queue, command buffer or encoder has been connected. Neither source patch currently produces a runnable Metal 3 host or IPA.


### Third source patch: optional GPU-address audit

The host patch `engine-patches-next/host/0015-nvn-mtl3-gpu-address-audit.patch` now hooks the span index into the engine's existing `res_add_at` / `res_remove` paths. It is opt-in via `DM_NVN_M3_ADDR_AUDIT=1`; for each resident `MTLBuffer`, it checks the first and last byte of the buffer's Metal GPU-address interval and removes the exact pointer token at retirement. A conflict disables only this diagnostic and writes a log line; it does not change Metal 4 rendering.

This is specifically intended to distinguish overlapping guest CPU backing pages from overlapping Metal GPU virtual-address ranges. Base patch 0304 adds a test for distinct GPU ranges backed by shared CPU memory. The full portable span suite now passes **680 checks, 0 failures** with local Clang.

The audit has not been built in the complete host worktree or run on a real iPad. It sees only buffers registered through the current residency manager and is not yet used by draw/dispatch; it does not constitute the Metal 3 backend.


### Fourth source patch: complete-range lookup

Base patch `0305-nvn-metal3-gpu-address-range-lookup.patch` adds `nvn_mtl3_spans_find_range`: it resolves a requested byte range only when the entire range fits inside one registered Metal buffer. It rejects zero-length and overflowing queries, addresses at the exclusive end, ranges that extend beyond a buffer, and ranges that cross into an adjacent buffer even when the address intervals touch.

The new test adds eleven checks for full-buffer lookup, subranges and boundary / overflow rejection. The helper remains a portable primitive; it is not yet wired into live draw, compute, indirect-draw, or blit bindings. No complete host build or real-device test has been performed.


## Confirmed engine blockers

The upstream engine source at `seedds/nxnative` revision `a3663659`, file `dm/gfx/nvn/nvn_mtl.m`, is about 19,500 lines and contains hundreds of Metal 4 API references. The current engine line is newer still.

The NVN rendering path uses Metal 4 types and operations including:

- `MTL4CommandQueue`, `MTL4CommandBuffer`, command allocators and commit feedback;
- `MTL4RenderCommandEncoder` and `MTL4ComputeCommandEncoder`;
- `MTL4ArgumentTable` resource binding;
- Metal 4 residency sets, visibility options and explicit barriers;
- Metal 4 timestamp/counter heaps and newer sparse-texture mapping paths.

The source does contain a classic Metal fallback, but it is deliberately limited. The `mtl_device_classic()` entry point is used for GL/Vulkan shader-capture setup; when Metal 4 is unavailable, the current code sets `g_classic`, drops presents, and the NVN path still refuses to run. This is not a usable Metal 3 NVN backend.

Likewise, `DM_PSO_MTL4=0` or selecting the classic `MTLDevice` pipeline compiler is not sufficient: it changes pipeline creation, not the main NVN command queue/encoder/resource synchronization architecture.


- A history check of `seedds/nxnative:dm/gfx/nvn/nvn_mtl.m` found that the earliest revision currently present in that file's public Git history is `d1b17080ede20b89fffdfb570f80d46369433b21` (2026-10-12); that first tracked revision already contains 121 `MTL4` references. The repository file history therefore does not provide a complete pre-Metal-4 NVN backend to restore. This does not rule out reusable classic-Metal code in other projects or branches, but that code must be located and audited separately.


## External reference audit

A related public project, `ly05010419/MacNativeGames`, contains an experimental `m3_compat.m` under `games/tomodachi/third_party/d2r_gfx/gfx/nvn/`. It sketches useful adapters: GPU-address-to-`MTLBuffer` lookup, classic encoder resource binding, command-buffer completion callbacks, timestamp sampling and indexed draws.

It is **not a working Metal 3 backend** in that repository:
- `m3_compat.h` deliberately emits `#error "Only Metal 4 is supported (macOS 26 or newer)."` when `DM_NVN_M3` is enabled;
- `games/tomodachi/Makefile` hard-requires `BACKEND=metal4`, sets `DM_NVN_M3=0`, and sets macOS minimum version 26.0;
- the searched helper symbols (`m3_buf_add`, `m3_commit`, `m3_attach`) have no additional indexed call sites.

Treat this code as a design sketch only. It may help shape adapter APIs, but it does not solve the main queue, resource-lifetime, aliasing, synchronization, sparse-texture or presentation requirements. Do not copy it into the shipping path without completing and validating those areas.

## Verified Metal 3 reference implementation

A substantially more complete reference has now been found: the public MIT-licensed project [iceorange-dev/manosaba-mobile](https://github.com/iceorange-dev/manosaba-mobile). It has a compile-time dual backend, rather than the incomplete compatibility sketch described above:

- `gfx/nvn/mtl/mtl.h` defines `DM_NVN_M3=1` as the classic Metal backend and keeps the Metal 4 path behind the opposite branch.
- `gfx/nvn/mtl/enc.h` and `encoders.inc` provide the Metal 3 render / compute / blit encoder adapters, ordinary per-slot buffer binding and GPU-address-to-buffer lookup.
- `gfx/nvn/mtl/commit.inc` maps submissions to classic command buffers, completion handlers and shared-event signalling.
- `gfx/nvn/mtl/pools.inc` uses encoder `useResource` declarations for the older API instead of relying on Metal 4 residency sets.
- `gfx/nvn/mtl/copies.inc`, `present.inc`, `present.m` and `passgpu.m` contain the corresponding copy, presentation and counter/timestamp branches.
- `ios/tools/project_m3.py` derives an iOS 18 project configuration and defines `DM_NVN_M3=1`; it also enables `-Werror=unguarded-availability-new` for the iOS 18 build.

The reference project documents both `make -C gfx/tests run` and `make -C gfx/tests run-m3`. Its 2026-11-24 batch 198 record reports 200/200 graphics tests on both Metal 4 and Metal 3, a full host/test pass and both IPA variants built. Its iOS guide records an iPad Pro on iOS 18.5 signing and running the IPA with LCSign (2026-10-16); its development status also lists an iPad mini 7 on iOS 18.6.2. These are meaningful validation signals, not proof that every Switch game works on every iPad.

**Important coverage limit:** the reference project's own README lists compute-shader dispatch as not yet verified in its game's smoke tests (the game path used for that report does not exercise compute dispatch). The backend contains a Metal 3 compute-encoder path, but this is not the same as proving arbitrary games' compute workloads. Its MIT license must be retained and the source attribution preserved if any code is reused.

## Second reference: D2R Mobile's older-API path

A second MIT-licensed project, [jhaizhou-ops/d2r-mobile](https://github.com/jhaizhou-ops/d2r-mobile), has an independently maintained `DM_NVN_M3=1` path and is useful for validation design:

- Its current main revision inspected here is `13fe1eddf8377c59b90ee943922cf340d875abcb` (2026-12-07). `dm/gfx/nvn/nvn_mtl.m` is 6,603 lines and contains 66 `DM_NVN_M3` occurrences / 66 `MTL4` identifiers.
- `docs/OLDER_SYSTEMS.md` describes an iOS 18.0 / macOS 15.0 older-API build using the same source and game, with `DM_IOS_M3=1` or `DM_MAC_M3=1`.
- `dm/gfx/tests/Makefile` has `run-m3`, which copies and compiles the same graphics test sources with `-DDM_NVN_M3=1 -mmacosx-version-min=15.0`.
- `dm/verify/accept.sh` runs a separate older-API screenshot gate after the Metal 4 gate: it builds `dmhost_m3` and checks the same page set against ground-truth screenshots. Any failure fails the acceptance run.
- The documentation is careful about the real-device status: its iOS 18 package had only just been sent to its test group; the stated iOS 18 play-through was by a community developer on that person's own branch. Do not represent this as a completed iOS 18 validation of the repository's release package.

This is a useful additional source for the classic queue / encoder / per-slot resource-binding pattern and, especially, for a dual-backend acceptance gate. It is still an older, compact NVN implementation and is not a direct patch against iBuilder's pinned engine.

## Source-size and API-gap measurement

The source trees are now measured at their actual revisions rather than inferred from README labels:

| Source | NVN Metal source | Metal 4 identifiers | M3 switch |
|---|---:|---:|---:|
| D2R Mobile, main `13fe1ed` | 6,603 lines | 66 | 66 occurrences |
| manosaba-mobile, before its backend split (parent of `722386f6`) | 10,114 lines | 92 | 93 occurrences |
| iBuilder's pinned nxnative `c0c465fa` | 35,761 lines | 632 | none |

The references are not merely older builds of the same file: iBuilder's current engine contains substantially more NVN code and additional MTL4 subsystems, including sparse texture mapping, argument-table binding, residency/aliasing management, command allocation/feedback, pipeline archives and more specialized presentation paths. The reference M3 branches demonstrate the shape of the compatibility layer, but they do not cover all those newer call sites.

In a rough function-name comparison, D2R Mobile's M3-era source shares 234 function names with iBuilder's current `c0c465fa` source. This is an index for manual mapping, not evidence of API or semantic compatibility. The 234 common names must each be checked for changed signatures, state assumptions, resource lifetime and synchronization semantics before any code is ported.

## Integration gap against this fork

This implementation is a strong functional reference, but it cannot safely be dropped into this repository as-is:

- iBuilder's current default engine base is pinned by `scripts/make-next-base.sh` to nxnative `c0c465fae981cc9b35f61e4042525d8ab8767568` plus NX2Apple `65e0076938f5d1f239f344e92358006cf0cad0b7` and the `engine-patches-next` series. This is the source tree the host build actually uses.
- The reference project's `docs/sources.md` records nxnative `1794a35` as the last upstream revision its author had read during the November 8 source review. **That is not a verified base revision for the Metal 3 implementation.** The project's own NVN file already had `DM_NVN_M3` in its October 17 initial host commit; the project's source history does not identify an exact upstream base SHA for those lines. Treat it as an independently evolved implementation, not a patch series against `1794a35`.


- iBuilder does not store the complete host-build worktree in this repository. `scripts/build-host.sh` requires `IBUILDER_HOST_WORKTREE` and expects it to contain `out-stage/`, `tools/`, `load/`, `paches/`, `out-stage/out-video/` and prebuilt `out-load-ui/` inputs. It copies those inputs into a mirror and runs that worktree's `load/prebuild_loadable.sh` and `tools/build_host_ios.sh`; it also requires Xcode, `xcrun` and the iPhoneOS SDK. The script stops immediately when `IBUILDER_HOST_WORKTREE` is unset.
- `scripts/make-next-base.sh` is a different step: it syncs nxnative using NX2Apple's `tools/engine.py` and `patches/series`, then applies `engine-patches-next/base/*.patch`. The pinned public NX2Apple tree inspected for this port supplies those engine-sync inputs, but it does not contain the host worktree's `load/` and `paches/` directories or its generated `out-stage/` outputs. Rebuilding the engine base is therefore not the same as rebuilding the host dylib.
- The current `scripts/build-host.sh` manifest records `arm64-apple-ios26.0` as the device target and `arm64-apple-ios27.2-simulator` as the simulator target. The M3 port needs an iOS 18 device target and a checked final Mach-O `minos`; a lower Swift app deployment target does not change this.
- Patch routing is also split: `nvn_rec.h` is in the synchronized engine tree and must be changed through `engine-patches-next/base`; the existing `engine-patches-next/load/0210` hook applies host patches 0014 and later only to the isolated `nvn_mtl.m` compile copy after patches 0007–0009, and rejects patches that modify other files. The recorder and Metal source changes therefore need coordinated base and host patch layers.
- The current `.github/workflows/build-ipa.yml` still fetches the prebuilt host archive pinned in `sidestore/engine-inputs.env` and builds only the app half. Its Xcode 27 runner does not automatically create the missing host worktree or compile the native engine.
- Therefore this port needs a **rebased Metal 3 engine patch set plus a reproducible host worktree, an iOS 18 host build/manifest/package path, and a final device test**. The iOS UI compatibility check must only be relaxed after that host exists and its linked APIs have been audited.

The next implementation step is to line up the reference backend with the exact iBuilder base, identify the corresponding NVN functions and their changed signatures, and rebase the backend in small tested batches. Copying the reference's whole `gfx/nvn/mtl` directory or simply lowering `minos` would be unsafe.

A structural comparison confirms why this is a rebase, not a file copy:

- At the exact iBuilder next-base revision `c0c465fae981cc9b35f61e4042525d8ab8767568`, upstream `dm/gfx/nvn/nvn_mtl.m` is a 35,761-line, approximately 2.9 MB translation unit with 510 textual `MTL4` references. The corresponding NVN directory has no `core/` backend split.
- The reference project has a small `gfx/nvn/nvn_mtl.m` aggregator, a separate `gfx/nvn/nvn_backend.h`, and 24 files under `gfx/nvn/core/`. Its own history records the replay/backend interface extraction as a separate refactor (commit `722c33f687fe599396ddfe06fbccc31d7e1702f0`, 2026-10-23), before later Metal 3 backend work.
- The reference's Metal 3 work is therefore entangled with both backend-specific adapters and a wider execution-core reorganization. A safe port must distinguish those two changes. The first implementation batch should map the reference's backend callbacks and M3-specific branches to the still-monolithic iBuilder base; the core split should be imported only if an independent test proves it is needed.

This source comparison is based on the public nxnative and manosaba-mobile trees; it has not yet been compiled against iBuilder's engine inputs.

## Third reference: S2Arm's Metal 3 backend, including sparse textures

A more recent and broader reference has been inspected: [jhaizhou-ops/S2Arm](https://github.com/jhaizhou-ops/S2Arm), commit `8860002a02aa7c21d3e80a9193be3037e14e125d`. It declares iOS/iPadOS 18+ and macOS 15+ support and keeps Metal 4 and Metal 3 paths in the same NVN renderer. Its M3 design includes a classic command queue and fence, classic render / compute / blit encoders, a GPU-address buffer range table, and `DmTable3` per-stage resource bindings.

Most importantly, S2Arm has a **partial Metal 3 sparse-texture route**: classic `MTLHeapTypeSparse` heaps, `MTLResourceStateCommandEncoder` page mapping, and explicit `useHeaps` declarations on each M3 render / compute encoder. Its source comments explain that sparse heaps are deliberately not added to the residency set because the author observed an AGX driver crash during residency enumeration. The route currently targets eligible 2D / 2D-array textures; it does not demonstrate full coverage of iBuilder's 3D sparse mapping and physical-page aliasing.

The evidence must be interpreted carefully: S2Arm has a dual-backend GPU smoke test and a separate NVN sparse page-table unit test. The page-table test uses a simulated page table and checks memory semantics; it is not itself an iOS GPU test. The source has an optional real-GPU sparse upload readback check, and its comments report local M3 testing, but the public real-device compatibility list at the inspected commit contains no iPad entry. Its iPadOS 18+ platform statement is therefore a useful implementation reference, **not proof of an M1 iPad Pro on iPadOS 18.7 running Switch games**.

The S2Arm reference also demonstrates older-API NVN2 task / mesh draws, a classic `MTLBinaryArchive` pipeline cache, and separate Metal 3.2 helper metallibs; it is more complete than the D2R and Manosaba references in those areas. Its `t_nvn_mesh.m` is designed to run under both M4 and forced M3. Its archive notes gate writes on iOS 18.0–18.3 after reported Metal writer crashes, while its author records successful writes on 18.4 / 18.7.x.

The API matrix now records what can be reused from S2Arm and what remains unmatched in the pinned iBuilder source. The largest remaining semantic gap is iBuilder's more advanced 3D sparse mapping / physical-page aliasing / GPU-writeback behavior. No S2Arm code has been copied into the user's branch: its code is a large, independently evolved fork, and its outer project is Apache-2.0 while the imported NVN graphics code carries separate MIT / upstream attribution obligations.

## Detailed API mapping

The line-by-line migration matrix is maintained separately in [METAL3-API-MAP.md](METAL3-API-MAP.md). It compares the pinned nxnative `c0c465fa` source against the D2R Mobile M3 path and marks the unresolved sparse-texture and mesh/task paths explicitly. Use that matrix as the implementation checklist; it is a source audit, not a claim that those changes have been coded or built.

## Porting strategy

Implement a real backend boundary in the engine and keep the existing Metal 4 implementation intact:

1. **Baseline and API inventory**
   - Pin and document the exact nxnative/NX2Apple inputs used by this fork.
   - Group every Metal 4 call site by queue/submit, render/compute encoding, resource binding, residency/aliasing, barriers, sparse textures, counters and presentation.
   - Identify semantics that need a Metal 3 equivalent versus optional diagnostics/optimizations that can be disabled.
   - Find the last pre-Metal-4 NVN renderer in nxnative history, if available, and use it as a behavioral reference rather than blindly reverting today's engine.

2. **Metal 3 command submission**
   - Add a classic `MTLCommandQueue` backend for NVN game execution.
   - Map command buffer lifetime, completion feedback, upload ordering and frame submission to Metal 3.
   - Implement explicit ordering using supported Metal 3 fences/events or encoder boundaries as appropriate; do not assume Metal 4 barrier semantics carry over unchanged.

3. **Resource binding and residency**
   - Replace argument-table writes with supported buffer/texture/sampler binding paths.
   - Rebuild resource lifetime and residency assumptions without `MTLResidencySet` / Metal 4 visibility options.
   - Audit aliased virtual-memory pools, sparse textures, staging uploads and cross-queue dependencies for correctness and M1 memory pressure.

4. **Shaders and pipeline preparation**
   - Audit Metal Shading Language emitted by the translator and host.
   - Retain MSL 4.0 only behind availability checks; emit or select a language version supported by iPadOS 18 for this build.
   - Keep the app's shader-preparation cache key/compiler options identical to the runtime host's options.
   - Revisit the shader-chain identifier whenever translator output or shader ABI changes; never stamp a library with a chain identifier it does not implement.

5. **iOS app, host and packaging**
   - Build a separate iOS 18-compatible host dylib and engine-inputs archive.
   - Check every Mach-O `minos` load command, linked framework/API availability and Swift `@available` path.
   - Make the compatibility report distinguish Metal 3 and Metal 4 rather than treating every pre-iOS-26 device as unsupported.
   - Keep the increased-memory-limit entitlement and verify the final IPA after signing.

6. **Device validation**
   - First prove a minimal NVN scene with render + compute + texture upload + presentation.
   - Then test a small game and only then heavy games.
   - Check correctness, crashes, memory pressure, thermal behavior and frame pacing on the actual M1 iPad Pro / iPadOS 18.7.

## Acceptance criteria

A build is not considered Metal 3-compatible merely because it installs or opens. It must:

- launch on iPadOS 18.7 without loading an iOS-26-only host;
- report and use the Metal 3 backend on M1;
- build and prepare a game using the on-device pipeline;
- boot an NVN game, submit render and compute work, upload/sample textures and present frames;
- preserve save data and the app's existing import/export behavior;
- contain no reachable Metal 4-only code path on the Metal 3 runtime;
- pass engine/app regression checks and be tested on the target iPad.

## Guardrails

- Do not change `main`; all work belongs on `metal3/ipados18`.
- Do not remove Metal 4 code from the upstream path.
- Do not fake compatibility by changing only `requiredOS`, `minos`, or a GPU-family check.
- Do not package or label an IPA as compatible until the acceptance criteria above are met.
- Games, keys and firmware are not part of this repository change; use only dumps and keys the device owner is authorized to use.


## Fifth source audit: guest-pool lookup is not the Metal-VA resolver

A source-level comparison against the pinned iBuilder NVN file (c0c465fa) and the MIT-licensed iceorange-dev/manosaba-mobile M3 path clarifies where the reverse lookup belongs.

- iBuilder's existing mtl_addr(addr, len, ...) and mtl_gpu_addr(addr, len, ...) start from a **guest / CPU virtual address**. They locate an NVN memory pool and return its MTLBuffer, byte offset and (for the latter) the corresponding Metal GPU address. They are not a reverse lookup from a Metal GPU address to a buffer.
- Metal 4 argument tables accept raw GPU addresses directly. The M3 reference path replaces those calls at the encoder boundary: vertex / fragment and compute bindings resolve a Metal GPU address to MTLBuffer + offset, then call classic setVertexBuffer, setFragmentBuffer or setBuffer. Indexed draw similarly resolves the index-buffer address before calling the classic indexed-draw API.
- Therefore the new span index is the right *shape* for a Metal-VA reverse resolver, but the current res_add_at / res_remove audit is not a sufficient authoritative registry. It follows residency registration; the resolver must follow the lifetime of every addressable MTLBuffer, including NVN pool buffers and internal buffers, and must preserve the engine's deferred-retirement rules.
- The current find_range helper can validate a complete byte range, but it does not yet retain an Objective-C object, protect it from concurrent retirement, or declare it resident with classic encoder useResource calls. Those are separate responsibilities and must not be hidden inside the interval lookup.

### Binding migration inventory

| M4 operation family | M3 conversion requirement |
|---|---|
| Vertex / fragment argument-table address | Resolve GPU VA to buffer + offset; bind to the correct classic stage slot |
| Vertex stream address | Same resolver; preserve stream offset / stride semantics |
| Compute argument-table address | Resolve and call classic compute setBuffer:offset:atIndex: |
| Indexed draw index address | Resolve the index range and pass buffer + offset to classic indexed draw |
| Indirect draw argument address | Resolve and bind the indirect argument buffer using the matching classic overload |
| Copy / upload / readback | Use classic blit encoders and retain source / destination buffers until completion |

The reference implementation is a migration guide, not a drop-in patch: iBuilder's pinned NVN file is much larger and contains additional sparse-pool, aliasing, upload, write-back and resource-retirement behavior. No reference code has been copied into the shipping path in this step. The next source patch should first establish a registry whose add/remove hooks cover the actual buffer-creation and retirement paths, then wire the resolver into the encoder wrappers. Do not enable an M3 backend selector before that coverage is complete.


## Sixth source audit: the authoritative registry must follow pool-buffer publication

The pinned NVN source audit narrows the correct lifecycle hooks further. Registering only in `res_add_at` is insufficient: the addressable pool buffer is published by the pool table, and residency is a later operation.

- `pool_new_put` publishes ordinary pool buffers in `g_pools`; large pools may instead publish a `big_pool` entry and create one or more chunk buffers lazily.
- `pool_materialize` creates a buffer lazily for sparse / physical-backed paths and assigns its Metal `gpuAddress` and `length`.
- `big_new` creates or extends chunk buffers on demand; replacing a chunk retires the previous buffer while submissions may still reference it.
- `pool_take_out`, `mtl_pool_del`, and `mtl_pool_replace` remove or atomically replace addressable pool entries. Sparse run replacement is deliberately done under `g_mu` so lookups see the old or new mapping, never a gap.
- `pool_gone_release` defers release against the open or last committed submission fence. A Metal-VA registry must preserve that exact retirement boundary; removing an interval from lookup and releasing its Objective-C buffer are distinct events.

This means a safe first runtime integration should be owned by the pool table and updated at buffer publication / replacement / removal while `g_mu` is held. It must also cover lazy chunk materialization and chunk growth. The registry should hold a non-owning identity or a stable token only; the existing pool / deferred-release machinery remains responsible for strong ownership and GPU lifetime. Lookup must take a strong local retain before dropping the lock, or otherwise use an equivalent lifetime-safe handoff. A simple pointer token returned after unlocking is not safe.

The audit also confirms why `res_add_at` remains useful only as a diagnostic cross-check: pool buffers enter the address table before first residency, and some internal buffers are not NVN pool entries at all. A complete resolver therefore needs two explicitly distinguished populations (NVN pool-backed GPU VAs and separately registered internal GPU buffers), with collision checks across both. No runtime hooks were changed in this step.


## Seventh source audit: exact pool lifecycle hooks for the authoritative M3 resolver

A comparison against the independently maintained Metal 3 pool implementation in `iceorange-dev/manosaba-mobile` clarified the ownership model, and the pinned iBuilder source was then traced at the corresponding functions. The resolver must not be driven by residency callbacks: it must mirror the live `g_pools` entries while the pool mutex `g_mu` is held.

The required registration points in the pinned iBuilder source are:

- `pool_new_put`: register a pre-created ordinary pool buffer when its `pool_ent` is published. This covers the non-chunked ordinary-pool path.
- `pool_materialize`: register a lazy buffer immediately after it is created and assigned to a sparse / physical-backed `pool_ent`.
- `big_new`: register every newly created large-pool chunk, including a whole-pool promotion. Chunk growth creates a replacement entry before the old entry is retired.
- `pool_take_out`: unregister each removed pool entry, including cross-segment sparse spans, before it is removed from `g_pools`.
- `big_take_chunks_locked`: unregister each chunk it removes during promotion / retirement.
- `big_lookup`: when a chunk is lengthened and its old entry is replaced in-place, unregister the old buffer and keep the new buffer's registration. This path is distinct from whole-pool deletion.

All of these functions are called with `g_mu` held (or explicitly document that requirement). The existing `g_keep` array owns live pool-buffer references; retired buffers are transferred to `gone` and passed to `pool_gone_release`, which schedules their release against the relevant submission fence. The span table must remain non-owning. A lookup used by an encoder must acquire a strong local Objective-C reference while still protected by `g_mu`, or use an equivalent lifetime-safe handoff; returning a raw token after unlocking is not safe.

This also identifies a necessary correction to the earlier diagnostic patch 0015: registering in `res_add_at` / removing in `res_remove` is not a complete or authoritative pool lifecycle. It sees buffers only when they become resident, misses not-yet-resident pool buffers and lazy/chunk publication timing, and cannot represent the complete set of GPU-addressable pool entries. It must be replaced or demoted to a cross-check once the pool-owned resolver is integrated; the two registration schemes must not both insert the same buffer into one table.

The reference implementation's own `pool_ent` uses a non-owning buffer pointer alongside a separate strong-reference collection, and defers removed-buffer release until submissions complete. That validates the ownership separation, but its code is not a drop-in patch: iBuilder's pinned source has different structures, sparse semantics, and a much larger MTL4-only command path.

**Implementation status:** this is a source-level integration map, not a runtime change. No new host patch is claimed in this audit. The next code change must implement the registration/removal calls at all six lifecycle points, provide a safe retained lookup API, and add tests for ordinary pools, lazy materialization, chunk replacement, sparse replacement, and address reuse before any draw/compute binding is switched to it.


## Eighth implementation step: transactional span replacement primitive

Added base patch `0306-nvn-metal3-gpu-address-transactional-replace.patch`. It extends the pure-C interval table with `nvn_mtl3_spans_replace`, which performs an exact old (base, token) removal and new interval insertion against a temporary copy, then swaps the completed table into place only on success. If the old identity is stale, the new range overlaps another live interval, or allocation fails, the original table remains unchanged.

The accompanying tests cover successful replacement with a longer new chunk, preservation of unrelated spans, rejection of overlap with rollback, and rejection of stale old identities. This primitive is intended for the chunk-lengthening case in `big_lookup`, where the new chunk is created before the old entry is retired. It does not by itself solve the multi-entry sparse-run replacement transaction; that requires a batch operation or a caller-held lock across all removals and additions.

**Validation status:** the patch artifact has been committed, but this session has not compiled or run the repository's host test target for patch 0306. It is a pure-C helper change, not a runtime integration. The authoritative pool lifecycle hooks and safe retained Objective-C lookup remain outstanding.


## Ninth implementation step: atomic batch span updates for sparse replacement

Added base patch `0307-nvn-metal3-gpu-address-batch-transaction.patch`. The new `nvn_mtl3_spans_apply` API accepts exact old identities (base + token, with zero length) and a list of new (base, length, token) intervals. It clones the current sorted table, applies every removal and insertion to the clone, and swaps the clone into the live table only after the entire batch succeeds. A stale removal, invalid range, duplicate token, overlap, or allocation failure leaves the original table untouched.

The test additions model a sparse replacement involving two old physical spans and two new spans, verify unrelated mappings survive, and verify that a conflict in a later addition rolls back earlier successful operations in the same batch. A stale removal is also required to reject the entire transaction.

A follow-up correction tightened removal validation: removal entries must have a non-zero token and zero length. The patch artifact now contains that corrected check.

**Validation status:** patch 0307 is committed as a source patch artifact; it has not yet been applied to the pinned host worktree or compiled by the repository's test target. This is still resolver infrastructure, not pool lifecycle integration or a working renderer. The next integration must stage the batch while holding `g_mu`, and must separately preserve the old buffers' strong references until their GPU submission fences permit release.


### Patch-format verification follow-up

During review, the first 0307 artifact had incorrect unified-diff hunk counts. These have now been corrected, and a structural pass confirmed that all three hunk headers' declared old/new line counts match the actual context/addition/removal lines. The test's final diagnostic format string was also normalized to a single C newline escape. This checks patch-file structure only; it does not replace applying the patch to the pinned engine tree or compiling/running the C test.


## Upstream sparse-memory architecture review (December 2026)

A fresh review of the current `seedds/nxnative` memory reference and `dm/gfx/nvn/nvn_mtl.m` shows that the earlier address-span-table plan is not sufficient as the primary pool resolver. The upstream implementation has evolved beyond the pinned baseline used by this port.

Important upstream mechanisms that must be accounted for before writing a lifecycle patch:

1. **Sparse virtual-pool segmentation:** virtual runs are segmented at absolute 4 MiB boundaries (`VRUN_SEG` / `VSEG_SIZE`). A mapping update must touch only affected segments and preserve neighboring mappings. A single flat interval insertion/removal API does not implement this behavior.
2. **Cross-segment reach:** `REACH_SPAN` buffers provide a contiguous Metal view for a lookup crossing segment boundaries. These entries are invalidated when overlapping sparse mappings are removed or replaced. They are separate from ordinary one-span lookup.
3. **Live NVNbuffer bounds:** `nvnBufferInitialize` / `nvnBufferFinalize` maintain guest buffer extents so an otherwise unknown-length GPU address lookup can be bounded to a live buffer rather than promoting or wiring an entire large pool. The newer upstream code uses a separate range index/generation for this.
4. **Lazy materialization:** ordinary and physical pool buffers are created only when residency or a direct lookup needs them, not unconditionally at pool publication.
5. **Fence-correct retirement:** removing a buffer from the live pool table and dropping the strong `g_keep` reference is not sufficient. The buffer is transferred to a deferred-release path whose fence accounts for an open submission and commits even when the game stops submitting. This path has subtle ordering requirements.
6. **Texture-aware sparse residency:** virtual-pool segments used only by block-linear textures can be excluded from zero-copy `gmem_map` materialization, while linear/target-buffer textures and live NVNbuffers re-admit the relevant segments.

The current upstream source also shows that `pool_new_put` publishes ordinary pool entries with `buf == nil`, while `pool_materialize` creates and stores the Metal buffer under `g_mu`; `pool_take_out` removes entries and moves buffers into a `gone` collection; and `big_lookup` may replace a short chunk with a longer chunk and retire the old one. These details reinforce that registration must be coupled to the authoritative pool table, not to the residency audit in host patch 0015.

**Porting decision:** do not wire `nvn_mtl3_spans` directly into the six lifecycle functions as if it were the complete resolver. Keep it as a tested primitive / optional consistency index. The next real runtime patch must first identify the exact pinned-baseline equivalents for: 4 MiB sparse segmentation, cross-segment reach objects, NVNbuffer range tracking, lazy pool materialization, and fence-safe retirement. The current upstream implementation is a design reference, not a drop-in patch: it is newer than the pinned `c0c465f` source and includes changes that must be reconciled with iBuilder's Metal 3 backend.

No runtime code was changed in this review. This avoids introducing a superficially plausible but incorrect pool hook that could return stale GPU addresses or release a buffer while a command is still using it.


## Tenth implementation step: sparse virtual contiguous-run primitive

Added base patch `0308-nvn-mtl3-sparse-contiguous-segment-helper.patch`, introducing a small portable helper that locates the contiguous run of virtual base segments containing an address. It joins exactly adjacent virtual segments, ignores overlay entries marked `REACH_SPAN`, and stops at gaps or non-virtual segments. It returns the run bounds and the base segment index.

This isolates one piece of the upstream `vseg_contig_locked` behavior without pretending to implement the whole pool manager. The helper assumes the caller supplies entries sorted by guest address and that base segments are already authoritative; it does not allocate Metal buffers, update residency, manage 4 MiB range-index cells, or retire old spans. The upstream 4 MiB value belongs to the auxiliary virtual-range index, not a universal sparse-pool segment size.

Tests cover joining adjacent base segments with an overlay present, stopping at a gap, stopping at a non-virtual entry, exclusive-end misses, and clearing output values on misses.

**Validation status:** the source patch and test artifact are committed, but the repository test target and Apple host build have not yet been run. The next step is to compile the portable test independently, then adapt the helper to the exact pinned pool-index representation before any Objective-C runtime hook is attempted.


### Portable sparse-run helper test result

The 0308 helper's test logic was compiled with Clang in a local standalone C11 harness using `-O2 -Wall -Wextra -Werror`; all 10 checks passed. This is an independent helper-level check only: it is not the repository's Makefile target, not a build of `nvn_mtl.m`, and not an Apple SDK or device test. The patch artifacts' unified-diff hunk counts were also checked against their actual added/removed/context lines; 0307 and 0308 now match.


## Eleventh implementation step: reconcile sparse-span design with the current upstream implementation

Reviewed current upstream commit `seedds/nxnative@6a17448743fbdac36297cd3f3c8eb43f6e0027d2`, specifically `dm/gfx/nvn/nvn_mtl.m`, `dm/gfx/tests/t_sparse_seg.m`, and the sparse-memory incident notes. This is a newer reference than the pinned port baseline `c0c465fae981cc9b35f61e4042525d8ab8767568`.

The source-level behavior is now clear:

- The authoritative sparse run is not a standalone sorted interval array. `g_pools` owns pool entries; `g_pidx` is a sorted index over their indices, and `pidx_sort()` maintains it. `vseg_contig_locked` binary-searches the last base candidate at or before the address, walks backward to find the containing non-overlay base entry, verifies the virtual-pool flag, then expands over adjacent virtual base entries while skipping `REACH_SPAN` overlays.
- `REACH_SPAN` is a real on-demand zero-copy `MTLBuffer` over the contiguous guest virtual range. `vspan_get_locked` first reuses a covering span, page-aligns the backing range, creates the buffer, retires smaller spans subsumed by the new one, and publishes the new entry while the caller holds `g_mu`.
- Cross-segment resolution is length-sensitive. `pool_find_ex_pc` returns an existing base entry when the requested range fits; otherwise it may return/create a `REACH_SPAN`. For `MTL_LEN_UNKNOWN`, it first consults the live `NVNbuffer` range table (`g_vbuf`) and constrains the requested reach to that live buffer when available. A short chunk cannot satisfy unknown-length lookup.
- Span invalidation is part of pool removal: `pool_take_out` removes overlapping `REACH_SPAN` entries when a sparse virtual range is unmapped or replaced. A resident span may also reclaim covered base buffers only when those base buffers are residency-only and have no other or texture reads.
- The upstream test is an integration test, not merely an interval helper test: `t_sparse_seg.m` checks 4 MiB-aligned mappings, direct GPU table lookup, invalidation when a middle segment is unmapped, preservation of unaffected segments, and bounded/unknown-length lookup behavior. It also covers texture-only sparse segments and lazy physical buffers.

**Important scope correction for patch 0308:** `nvn_mtl3_vseg_contiguous` is only a portable algorithm sketch for joining adjacent virtual base ranges. It does not implement the upstream `g_pidx` binary-search/index invariants, absolute 4 MiB segmentation, `pool_ent` semantics, real `REACH_SPAN` buffer creation/reuse, `NVNbuffer` bounds, or span invalidation. It must not be wired into runtime as a replacement for `vseg_contig_locked`. Its value is limited to isolated helper tests until it is either adapted to the real pool index or retired.

**Next safe porting target:** first transplant the data-model pieces into the pinned baseline (pool-entry reach kind, sorted pool index, live-buffer range table and generation), without creating Metal buffers yet. Then add a host integration test that exercises the exact pinned baseline pool table. Only after that should `vseg_contig_locked` and `vspan_get_locked` be ported, with GPU fill + middle-segment unmap tests and fence-safe retirement. No runtime code was changed in this review.


## Baseline re-audit correction: pinned source already contains the first-generation REACH_SPAN path

A direct fetch of the exact pinned source `seedds/nxnative@c0c465fae981cc9b35f61e4042525d8ab8767568` shows that it already contains `pool_ent.reach`, `vseg_contig_locked`, `vspan_get_locked`, `vspan_find_res_locked`, cross-segment handling in `pool_find_ex_pc`, and overlapping-span invalidation in `pool_take_out`. The prior roadmap incorrectly treated these core first-generation mechanisms as entirely absent from the pinned baseline.

The actual gap is narrower and more useful to target:

- The pinned baseline has the basic cross-segment `REACH_SPAN` resolver already; porting a second copy of `vseg_contig_locked` or `vspan_get_locked` would duplicate existing behavior.
- The newer upstream revision adds/changes additional sparse-pool behavior around absolute 4 MiB segmentation of `vrun_set`, texture-only segment exclusion from `gmem_map`, residency-only base-buffer reclaim under resident spans, and more refined range/generation indexing and cache invalidation.
- The pinned `pool_take_out` already drops overlapping spans when a virtual range is removed, so the next audit must focus on whether replacement paths and residency transitions invalidate/reclaim exactly the same ranges, not merely add another invalidation hook.
- The correct next engineering task is a function-level diff of the pinned and newer `nvn_mtl.m` around `vrun_set`, `gmem_map`, `pool_find_ex_pc`, `vspan_reclaim_covered_locked`, `g_vbuf/g_vtex`, and the generation counters. Only missing deltas should become patches.

This correction supersedes the earlier statement that the pinned baseline needs the basic `REACH_SPAN` mechanism implemented from scratch. Patch 0308 remains a standalone algorithm exercise and is not required to replace the existing runtime resolver. No runtime code was changed by this audit.


## Twelfth implementation step: pinned-vs-current sparse range-index delta

Compared the full `dm/gfx/nvn/nvn_mtl.m` at pinned `c0c465fae981cc9b35f61e4042525d8ab8767568` and current reference `6a17448743fbdac36297cd3f3c8eb43f6e0027d2`. This pass narrows the actual delta further:

### Already present in the pinned baseline

- `gmem_map()` already skips a virtual sparse segment when it has no non-texture lookups, no live `NVNbuffer`, no non-buffer touch, and an overlapping live block-linear texture.
- `vspan_reclaim_covered_locked()` already exists and reclaims covered resident base segments only when they have no other or texture reads.
- `g_vbuf`, `g_vtex`, `g_vtouch`, the range-table identity map, and generation invalidation already exist.
- `vrange_overlaps()` and `vrange_find_max()` already use a sorted interval index with a prefix maximum-high-water mark, rebuilt when dirty.
- The pinned source already has the sparse segment resolver and overlap invalidation recorded above.

### Concrete newer changes found

1. **4 MiB cell-indexed virtual range tables.** The newer source replaces the pinned range-table sorted-index rebuild with a cell hash index. `VRANGE_SHIFT = 22` means 4 MiB cells; ranges spanning more than `VRANGE_LARGE_CELLS = 64` cells (256 MiB) are stored in a separate `large` list. Ordinary ranges are inserted into each intersected cell. Point lookup scans one cell plus the large list; overlap/drop operations scan only relevant cells (or the large list). This is an auxiliary index optimization, not a change to the guest sparse pool's segment size.
2. **Range-table deletion bookkeeping.** The cell index removes a key from each affected cell and deletes empty cells; replacement removes the old indexed range before inserting the new one. This must be ported as a unit with the map and large-range list, not as a stand-alone lookup shortcut.
3. **Texture exclusion generalized safely.** The pinned `gmem_map` exclusion is specifically virtual sparse segments with overlapping block-linear textures. Newer `pool_vtex_skippable_locked` also allows a whole ordinary non-big pool to be skipped when live block-linear texture ranges cover the entire pool, while rejecting `REACH_SPAN`, partial coverage, big-pool chunks, live NVNbuffer overlap, non-texture GPU touches, or other reads.
4. **Skip-wakeup lookup narrowed.** Newer `vseg_clear_skip_locked` uses the sorted pool index to visit only base entries intersecting the newly registered range and optionally preserves entries still covered by a live block-linear texture. The pinned version scans all pool entries and clears every overlapping skip.

### Porting decision

The next implementation unit should be the **4 MiB cell-indexed `vrange_tab`**, including insert/replace/delete/drop-pool/drop-range/overlap/point-lookup/coverage and >256 MiB fallback behavior. It is a self-contained C data-structure candidate, but its production integration must preserve the Objective-C file's `g_mu` / buffer-pool locking rules and generation updates. Before adopting it, add differential tests that run the old sorted-index implementation and the new cell-index implementation against the same randomized operation sequence, then compare every query result. Also test exact cell boundaries, a range crossing 4 MiB, the 64/65-cell threshold, overflow/end-exclusive cases, and deletion of the last entry in a cell.

No runtime code was changed in this audit. In particular, no new sparse segment size, GPU mapping behavior, or Metal Buffer lifetime rule is inferred from the 4 MiB index cell.


## Thirteenth implementation step: verify the range-index change against upstream regression tests

A second upstream cross-check was made against `seedds/nxnative@b9fda1c6076fda79e890c1b772eaad8b9c5554e3`, which contains a later `t_sparse_seg.m` and a detailed memory-incident record. This confirms that the cell-index change is not merely a theoretical optimization:

- The upstream incident note attributes repeated `gmem_map()` rebuilds and full-table `qsort` work to range-table dirtiness, and explicitly describes the replacement as 4 MiB cell indexing (`VRANGE_SHIFT = 22)) with a separate large-range list for spans exceeding 64 cells.
- The documented regression gate reports `t_sparse_seg` **128/128**, `t_gmem_words` **29/29**, and `t_geometry_hazards` **110/110** on that upstream revision. These are upstream-reported results, not tests run in this iBuilder branch.
- The sparse integration test directly exercises a `vrange_tab` instance initialized with separate identity and cell hash maps. Its cases include single-cell and multi-cell insertion, a range routed to the large list, replacement/re-indexing after shrinking, overlap and maximum-end queries, dropping a range that intersects both cell-indexed and large entries, and dropping a pool while verifying that empty cell buckets and large entries are released.
- The same upstream test file also contains broader GPU-backed sparse-pool tests. Those validate real Metal behavior on the upstream project's supported host; they cannot be treated as evidence that the iBuilder iPadOS 18.7 target has been built or tested.

This new evidence changes the immediate implementation strategy: do not invent a new standalone API and then assume it matches upstream semantics. First extract the exact `vrange_tab` structure and helper contracts from the upstream implementation and map them to the pinned baseline's `vrange_tab` callers. Then port the cell map and large-list bookkeeping together, retaining the existing table's identity map and lock ownership. The differential test should use the upstream test cases as named semantic fixtures, then add deterministic randomized operation sequences comparing the old sorted-index implementation with the candidate cell index.

**Validation boundary:** this step is source/test review only. No new C module, runtime patch, Apple build, IPA, or iPad test is claimed. The source reference is [upstream t_sparse_seg.m](https://github.com/seedds/nxnative/blob/b9fda1c6076fda79e890c1b772eaad8b9c5554e3/dm/gfx/tests/t_sparse_seg.m) and the regression explanation is in [upstream memory.md](https://github.com/seedds/nxnative/blob/b9fda1c6076fda79e890c1b772eaad8b9c5554e3/docs/reference/memory.md).

## Fourteenth implementation step: exact `vrange_tab` data-model and operation audit

Fetched and compared the complete range-table block from the pinned source and the newer upstream source, rather than relying on search excerpts.

- Pinned source blob: `seedds/nxnative/dm/gfx/nvn/nvn_mtl.m` blob `16901b1616b81fcafcb5515dfeaea55cdc8e0bed`.
- Newer source blob: `seedds/nxnative/dm/gfx/nvn/nvn_mtl.m` blob `1b5231396f55a1b9be2f0e066b1115dfef78915d`.

The pinned table is `{ent, map, idx, dirty}`: `map` resolves an identity key to an entry index, while `idx` is rebuilt by sorting all ranges and computing a prefix maximum `max_hi`. The newer table is `{ent, map, cells, large}`: the identity map and canonical entry array remain, while the sorted index is replaced by a cell hash map and a large-range vector.

The exact newer operation contracts are now mapped:

1. **Insert / replace (`vrange_put`):** reject empty or reversed half-open ranges; return 0 for an identical existing mapping; for a changed key, remove the old cell/large-list membership before changing the canonical entry and indexing the replacement; new identities append to `ent` and store index+1 in `map`.
2. **Index add / delete:** compute inclusive cell endpoints from the half-open range using `(hi - 1) >> 22`; use the large list only when the range spans more than 64 cells; otherwise add one keyed item to every covered cell. Deletion removes the key from each corresponding cell and destroys the cell bucket when its final item is removed.
3. **Delete / drop pool:** deletion first removes all secondary-index memberships, then removes the identity-map key and swap-removes the canonical entry, repairing the moved entry's index+1 mapping. Pool deletion repeatedly uses that same path.
4. **Drop range:** for a query spanning more than 64 cells, scan canonical entries; for a smaller query, visit the intersected cells and the large list. On a match, delete by identity and reacquire the cell pointer because deleting its last item may free that bucket.
5. **Overlap / point lookup:** small overlap queries inspect their cells plus the large list; very large queries fall back to canonical entries. Point lookup inspects one cell plus the large list and selects the containing range with the greatest exclusive high address. Coverage repeatedly advances to the high address returned by point lookup.

The upstream unit fixture provides six named checks covering insertion, maximum-range point lookup, large-range lookup, overlap boundaries, shrink-and-reindex replacement, range deletion across normal and large entries, and pool deletion with empty-cell cleanup. The fixture is useful but is not a randomized old-vs-new differential suite; that stronger check remains necessary before integration.

### Porting hazards identified

- The `map` index is stored as pointer-sized `index + 1`; the canonical `ent` array's swap-delete must update the moved key every time.
- Cell entries are deliberately duplicated across every covered cell. A range must be removed from every old cell before its canonical `lo/hi` is changed.
- `vrange_drop_range` must reacquire a cell pointer after deletion; retaining the old pointer can become a use-after-free when the cell becomes empty.
- The `large` threshold is based on the number of intersected cells, not byte length alone. Exactly 64 cells remains cell-indexed; 65 cells uses the fallback list.
- All range semantics are half-open. Adjacent ranges do not overlap, and an address equal to `hi` is not contained.
- The upstream implementation relies on its existing `nvn_hmap`, `realloc_or_die`, and `MDIE` allocation policy. A portable extraction cannot silently replace those contracts with fallible allocation or different failure semantics.

**Decision:** the new index can be ported as a focused replacement of the pinned `vrange_tab` secondary index while preserving its canonical entries, identity map, global locks, atomic count mirrors, and all existing callers. It must not be combined with the earlier standalone GPU-address span helper; they index different address domains and lifecycles. Before modifying `nvn_mtl.m`, add a deterministic differential test against the pinned sorted implementation, including the upstream fixtures plus randomized put/update/delete/drop/query sequences and assertions on canonical entries, identity-map indices, cell membership, large-list membership, and query results.

**Validation boundary:** exact source comparison only. No runtime patch, host compilation, IPA, or iPad test was performed in this step.

## Fifteenth implementation step: randomized old-vs-cell-index semantic differential

Built and ran a standalone C11 differential harness based on the two extracted range-table designs. The reference side uses canonical-entry scans for overlap, point lookup, and coverage; the candidate side maintains a 4 MiB cell index plus a greater-than-64-cell list, including index updates on insert, replacement, delete, cell-bucket removal, cell-based range deletion with pointer reacquisition, and large-query fallback. Both sides receive the same deterministic operation stream.

**Result:** Clang with `-std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined` completed **50,000 deterministic mutations** and **5,000,000 randomized query comparisons** with no assertion, AddressSanitizer, or UndefinedBehaviorSanitizer failures. Each mutation was followed by checks that canonical live entries agree, then 100 randomized comparisons of overlap, maximum-high point lookup, and continuous coverage. The operation stream includes insert/update, key deletion, range deletion, and pool deletion; generated lengths include 1 byte, 64-cell and 65-cell-sized spans, and smaller spans.

**What this establishes:** the modeled cell-index semantics agree with the simple full-table reference over this deterministic randomized workload, including repeated mutation and deletion of empty cell buckets. It is a useful algorithm-level differential signal before touching the Objective-C runtime.

**What it does not establish:** this harness is a standalone model, not the exact upstream `nvn_mtl.m` functions or the pinned iBuilder implementation. Its identity lookup is a simple test map, not `nvn_hmap`; it does not validate allocation-failure behavior, lock ordering, atomic count mirrors, generation invalidation, or caller integration. The random workload is not a substitute for dedicated exact-boundary fixtures (cell edges, exactly 64 versus 65 intersected cells, exclusive-end behavior, and address overflow), nor for the upstream `t_sparse_seg.m` test. No engine patch was applied, no Apple host build or IPA was produced, and no iPad/Metal test was run.

**Next gate:** add deterministic boundary fixtures and stronger internal invariants (every canonical entry appears in exactly its expected cells or the large list; no stale secondary entries; every identity resolves to the correct canonical entry). Only after those pass should a patch be prepared against the pinned `vrange_tab` block.

## Sixteenth implementation step: deterministic cell-boundary and membership fixtures

Added `engine-patches-next/tests/vrange-cell-boundary-model.c`, a standalone C11 model fixture for the cell-index boundary rules. It covers:

- half-open cell arithmetic at zero, exact 4 MiB boundaries, and one byte across a boundary;
- exactly 64 intersected cells versus 65 (cell buckets versus the large list);
- replacement from cell-indexed to a different cell and from large-list to cell-indexed storage;
- deletion of the final range associated with a cell and verification that no live membership remains;
- half-open adjacency versus a true one-byte overlap;
- invariant checks that every live canonical range has its expected secondary membership, every live cell membership points back to a live canonical range in the matching cell, and every large-list entry points to a live range above the threshold.

**Local validation:** a corresponding standalone C11 fixture was compiled with Clang using `-std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined` and passed **455 checks, 0 failures**. This is still a model test, not a build of the committed file through the repository Makefile, not the upstream `nvn_hmap` implementation, and not the exact Objective-C engine source. The test is intentionally labelled as a model so it cannot be mistaken for runtime coverage.

The earlier randomized differential result and this boundary fixture together provide better confidence in the index algorithm, but the candidate still has not been applied to the pinned `nvn_mtl.m`. Next, the implementation must be tested against the actual pinned hash-map and canonical-entry code before any runtime integration.


## Seventeenth implementation step: hash-map, lock, and lifecycle contract audit

Fetched the exact pinned and newer nvn_hmap.h implementations and traced the pinned range-table entry points in nvn_mtl.m.

### Contracts confirmed in the pinned implementation

- nvn_hmap is an open-addressing map with fixed-length byte keys and non-null pointer values. Its get, put, and del operations do not lock; the header explicitly assigns synchronization to callers.
- The range identity key is a 64-bit value. The map value is a pointer-encoded canonical entry index + 1; zero/NULL means absent. A swap-delete must repair the moved entry's map value.
- nvn_hm_put returns the previous value for an existing key; nvn_hm_del returns the deleted value. The range table uses these calls as index bookkeeping and does not own a separately allocated value for each identity-map slot.
- Hash-map growth allocates new key/value arrays, re-inserts live entries, and frees the old arrays. Allocation failure calls abort(); the range table's dynamic arrays instead use realloc_or_die / MDIE-style fatal allocation handling. A candidate port must preserve the project's failure policy.
- In the pinned revision, g_vbuf and g_vtex mutations, their identity maps, secondary sorted indexes, and relaxed atomic count mirrors are protected by g_mu. Public add/delete/drop functions acquire that mutex; internal helpers are called while it is held. g_vbuf_n / g_vtex_n are fast-path mirrors, not independent ownership counts.
- Range replacement is a locked transaction at the data-structure level: remove old secondary membership, update the canonical entry, then publish new membership. Range deletion removes secondary membership before deleting the identity key and swap-moving the canonical tail entry.

### Newer-source change that must not be folded into the same patch blindly

The later upstream revision introduces g_bbuf for buffers in ordinary BIG_MIN pools, guarded by a separate os_unfair_lock, with its own atomic count and generation updates. It is deliberately separate from g_vbuf / g_mu to avoid making ordinary buffer init/finalize contend on the main sparse-pool lock. The pinned baseline does not have this exact split. Before considering it, producer/finalizer call sites, pool teardown paths, and lock-order constraints must be mapped in the pinned tree. Replacing only the range-table struct would not implement this feature safely.

### Integration decision

The 4 MiB cell-index candidate can preserve the pinned g_vbuf / g_vtex lock contract, but the current standalone model still does not execute the actual nvn_hmap functions or production fatal-allocation paths. The next test should compile the exact nvn_hmap.h against a small adapter and exercise the real canonical identity map plus the cell secondary index, including hash-map growth, collision-heavy keys, swap-delete repair, replacement, pool/range drops, and final-cell cleanup. Only after that should a source patch be considered.

**Validation boundary:** this step is a source and synchronization audit. No runtime code was changed, no Apple SDK build or IPA was produced, and no iPad/Metal execution was tested.


## Eighteenth implementation step: exercise the real upstream hash-map implementation

Added `engine-patches-next/tests/nvn-hmap-contract.c`, a focused contract test for the exact `nvn_hmap` API from pinned nxnative revision `c0c465fae981cc9b35f61e4042525d8ab8767568` (`dm/gfx/nvn/nvn_hmap.h`). The test deliberately creates 48 distinct 64-bit keys with the same initial bucket in the 64-slot table, then checks backward-shift deletion at the head and middle of the collision cluster, lookup reachability after deletion, missing-key deletion, replacement return value and stable live count, growth through multiple capacities, preservation of all values across rehash, and exactly-once release callbacks from clear.

**Local validation:** compiled the test against a local copy of the pinned upstream header implementation using Clang C11 with `-O2 -Wall -Wextra -Werror -fsanitize=address,undefined`. Result: **496 checks passed, 0 failures**. The header implementation used for this run was fetched from the exact pinned revision; the test source is committed in this branch. The test is not yet wired into the repository's host-test Makefile, and the run does not compile the full Objective-C NVN translation unit.

### What this closes and what remains

This closes the standalone hash-map API uncertainty: collision handling, backward-shift deletion, replacement semantics, rehash preservation, and clear ownership callback behavior now have a direct test against the pinned implementation rather than a reimplemented map model. It does not yet exercise the canonical `vrange_tab` entry array and its index+1 identity values together with the proposed 4 MiB cell buckets. The next test should compose the actual `nvn_hmap` implementation with that canonical-entry model and assert map-index repair after swap-delete, exact cell multiplicity, and large-list membership under insert/update/drop operations. Only after that combined test is stable should a focused runtime patch be prepared.

**Validation boundary:** no production NVN code was changed; no host build, IPA, or M1 iPadOS 18.7 Metal execution was performed.
