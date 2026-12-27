# Target Sheet — `knightcrawler25/GLSL-PathTracer`

- **Upstream repo:** `https://github.com/knightcrawler25/GLSL-PathTracer`
- **Default / PR base branch:** `master`
- **Fork scratchpad checkout:** `/home/offlineartisan/code/rattle-scratchpad/GLSL-PathTracer`
- **Root license:** `MIT` ([LICENSE](../LICENSE))
- **Target file licenses:** `MIT` ([src/core/EnvironmentMap.h](../src/core/EnvironmentMap.h), [src/core/EnvironmentMap.cpp](../src/core/EnvironmentMap.cpp))
- **AI policy:** None found (no `CONTRIBUTING*`, `AGENTS.md`, `CLAUDE.md`, or `.github/` in repository).
- **DCO / CLA:** None required.
- **Open overlapping PRs:** 0 open pull requests (`gh pr list --repo knightcrawler25/GLSL-PathTracer --state open`).
- **PR template:** None present.
- **Formatter:** None configured; match existing Allman-brace, 4-space indentation C++14 style in `src/core/EnvironmentMap.cpp`.

## Target & Shipped Callers

- **Target file:** `src/core/EnvironmentMap.cpp:33-61`
- **Target symbols:** `GLSLPT::Luminance` (helper), `GLSLPT::EnvironmentMap::BuildCDF`
- **Shipped callers:** `GLSLPT::EnvironmentMap::LoadMap` (`src/core/EnvironmentMap.cpp:70`) called from `GLSLPT::Scene::AddEnvMap` (`src/core/Scene.cpp:122`).
- **Consumers of outputs:** `Renderer::Init` (`src/core/Renderer.cpp:222`) and `Renderer::Update` (`src/core/Renderer.cpp:677`) upload `scene->envMap->cdf` as a `GL_R32F` texture and pass `scene->envMap->totalSum` as the `envMapTotalSum` shader uniform.

## Execution Targets & Build Configuration

- **Shipped build command:** `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5`
- **Shipped compiler flags (Linux):** `/usr/bin/c++ -O3 -DNDEBUG -std=gnu++14` (GCC 16.2.1 on x86-64 Linux, baseline x86-64 without `-march=native`).
- **Full link note:** `CMakeLists.txt` links `-lOpenImageDenoise` from `thirdparty/oidn/lib`, which is not bundled in the repository. `EnvironmentMap.cpp.o` compiles cleanly in Ninja (24/25 objects compile cleanly). Verification and benchmarking therefore compile `EnvironmentMap.cpp` directly with the exact CMake flags (plus ASan/UBSan and `-ffp-contract=off` variants) and link a standalone C++14 test/benchmark harness including `stb_image.h` (`stbi_loadf`) to load the real shipped `assets/HDR/sunset.hdr` (4096x2048).
- **Default FP contraction:** Baseline x86-64 GCC does not emit FMA instructions without `-mfma`/`-march=native`. The fused loop preserves the exact source expression `0.212671f * r + 0.715160f * g + 0.072169f * b` and exact sequential left-to-right `sum += lum` order.

## Numerical Contract

- **Regime B** (exact IEEE-754 binary32 operation order, 0 ULP at `-ffp-contract=off` and baseline x86-64 `-O3`).
- `lum(r, g, b) = ((0.212671f * r) + (0.715160f * g)) + 0.072169f * b`
- `cdf[0] = lum(img[0], img[1], img[2])`
- `cdf[i] = cdf[i - 1] + lum(img[3*i], img[3*i + 1], img[3*i + 2])` for `1 <= i < width * height`
- `totalSum = cdf[width * height - 1]` (or `0.0f` when `img == nullptr || width <= 0 || height <= 0`).
- **Safety / overflow hardening:** Guard `img == nullptr || width <= 0 || height <= 0` (freeing any prior `cdf`, setting `cdf = nullptr`, `totalSum = 0.0f`) and compute `numPixels = static_cast<size_t>(width) * static_cast<size_t>(height)` to avoid 32-bit `int` overflow on large HDR maps.

## Real Workloads & Edge Cases

- Shipped real HDR asset: `assets/HDR/sunset.hdr` (`4096 x 2048`, 8,388,608 pixels, 96 MiB RGB float input, 32 MiB float CDF output).
- Edge sizes: `0 x 0`, `0 x 5`, `5 x 0`, `-1 x 4`, `4 x -1`, `nullptr` image, `1 x 1`, `1 x 7`, `7 x 1`, `1024 x 512`, `4096 x 2048`, `8192 x 4096`.
- Edge values: zeros, `-0.0f`, very small subnormals, large HDR values, `NaN`, `+Inf`, `-Inf`, negative floats.

## Verification Coverage

- **Native (AMD Ryzen 9 7900X3D, x86-64 Linux):**
  - Rattle proofs (`//base`, `//opt`, `//:glsl_pathtracer_bridge`) with `#![targets("x86_64-linux")]`, `#![total]`, `proved = True`, 0 axioms, 0 `unsafe`, 0 `dsp_core` duplicates.
  - Direct C++ FFI parity against `libglsl_pathtracer_rattle.so` (`base` and `opt`) at `-ffp-contract=off`.
  - Standalone C++14 harness testing unmodified upstream vs backport (0-diff bit-exact parity, ASan+UBSan, `-Wall -Wextra -Wpedantic`, `-fstack-usage`, planted-bug checks).
  - Pinned interleaved CPU benchmark (`>= 25` rounds after warmup).
- **Not tested:** macOS/Windows/ARM64 builds, OpenGL texture upload / full GUI binary (requires `-lOpenImageDenoise` not present on this host).
