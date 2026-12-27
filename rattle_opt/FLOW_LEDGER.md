# Flow Ledger — `knightcrawler25/GLSL-PathTracer`

- **Branch:** `rattle-opt` (based on `upstream/master`)
- **Target:** `GLSLPT::EnvironmentMap::BuildCDF` (`src/core/EnvironmentMap.cpp:33-61`)
- **License:** MIT (root `LICENSE` + target file headers)
- **Contract:** Regime B (exact IEEE-754 binary32 operation order, 0 ULP at `-ffp-contract=off` and baseline x86-64 `-O3`)
- **Toolchain:** GCC 16.2.1 (`g++ -O3 -DNDEBUG -std=gnu++14`), Clang 23.1.5, CPU: AMD Ryzen 9 7900X3D 12-Core Processor (24 logical CPUs)

## Proof Reuse Audit (`@rattle_dsp_proofs//dsp_core`)

- `dsp_core::mul32` and `dsp_core::add32` — exact IEEE-754 binary32 multiply and add (non-FMA).
- `Rattle.dsp_core.specs.Lanes` (`lane_f32`, `clane_f32`, `zero32`).
- `Rattle.dsp_core.specs.Lemmas.Canon` (`canon`, `canon-idem`, `add-canon-l`, `add-canon-r`).
- `Rattle.dsp_core.specs.Lemmas.GridIndex` (`idx2d_lt`).
- `dup_scan.py --min 2 --extra rattle_opt`: **0 duplicates**.
- Note on brief's Jev hint: `scan_sort_rng_ring` suggested RNG/ring primitives (`xorshift64_*`, `WaitFreeSlot`) that do not apply to Rec.709 luminance + prefix sum; reused `dsp_core::{mul32, add32}`, `Lanes`, `Canon`, and `GridIndex` directly.

## Stage `rattle-base` + `rattle-opt`

- All crates `#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, **0 axioms**, **0 `unsafe`**.
- `//base:glsl_pathtracer_base_test`: PASSED (0.0s).
- `//opt:glsl_pathtracer_opt_test`: PASSED (0.0s).
- `//:glsl_pathtracer_bridge` and `//:libglsl_pathtracer_rattle.so` (179 KiB): built cleanly (`rattle_join(o3 = True, whole_program = True)`).
- Exported symbols: `glsl_pathtracer_rattle_build_cdf_base`, `glsl_pathtracer_rattle_build_cdf_opt`.
- Rattle planted-bug check: replaced `sum = add32(sum, w);` with `sum = sum;` in `opt/src/lib.rt` -> `bazel build //opt:glsl_pathtracer_opt` FAILED (`PLANTED_BUG_CAUGHT=YES`); restored -> PASSED.

## Direct FFI Parity & Preliminary Benchmark (`verify_upstream_ffi`, `-ffp-contract=off`, `taskset -c 0`)

- All 15 cases passed (`SUMMARY: fails=0`), including `null_img`, `zero_0x0`, `zero_0x5`, `zero_5x0`, `neg_m1x4`, `neg_4xm1`, `1x1`, `1x7`, `7x1`, `13x17`, `special_finite_8x1`, `special_nonfinite`, `synth_1024x512`, `sunset_hdr` (`4096x2048`, `totalSum=468939.375000`, `hash=0xd41e16eef7b529cd`), `synth_8192x4096`.
- `synth_1024x512` (25 rounds): `env_med=0.481 ms`, `rattle_base_med=0.579 ms`, `rattle_opt_med=0.335 ms` (`1.73x` Rattle opt vs base, prealloc cdf).
- `sunset_hdr` `4096x2048` (25 rounds): `env_med=52.799 ms`, `rattle_base_med=13.554 ms`, `rattle_opt_med=8.442 ms` (`1.61x` Rattle opt vs base, prealloc cdf).
- `synth_8192x4096` (15 rounds): `env_med=212.438 ms`, `rattle_base_med=152.368 ms`, `rattle_opt_med=34.564 ms` (`4.41x` Rattle opt vs base, prealloc cdf).

## Cleanroom `dsp_core` Proof Candidates

- `elem_f32_to_get_or`: polymorphic (or `Float`-specialized) companion to `IntSimdLanes.get_elem_to_get_or` (`get_elem? xs i ≡ some v → get_or xs i d ≡ v`).
- `clane_set_same` / `clane_set_other`: `clane_f32 (set xs i v)` rewrite helpers.
