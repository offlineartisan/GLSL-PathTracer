// SPDX-License-Identifier: MIT
// Standalone verification and benchmark harness for GLSLPT::EnvironmentMap::BuildCDF.
// Compares unmodified upstream BuildCDF against optional Rattle FFI kernels
// (when built with -DWITH_RATTLE_FFI) and/or native backport.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include "EnvironmentMap.h"

#ifdef WITH_RATTLE_FFI
#include "glsl_pathtracer_rattle.h"
#endif

static inline uint32_t f32_bits(float x) {
    uint32_t u = 0;
    std::memcpy(&u, &x, sizeof(u));
    return u;
}

static inline bool same_f32_canon(float a, float b) {
    if (std::isnan(a) && std::isnan(b)) {
        return true;
    }
    return f32_bits(a) == f32_bits(b);
}

static inline bool same_f32_bits(float a, float b) {
    return f32_bits(a) == f32_bits(b);
}

static uint64_t fnv1a_f32(const float* p, size_t n) {
    uint64_t h = 14695981039346656037ULL;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n * sizeof(float); ++i) {
        h ^= static_cast<uint64_t>(bytes[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

static float ref_luminance(float r, float g, float b) {
    return (0.212671f * r + 0.715160f * g) + 0.072169f * b;
}

static void ref_build_cdf(int width, int height, const float* img, std::vector<float>& cdf, float& totalSum) {
    if (img == nullptr || width <= 0 || height <= 0) {
        cdf.clear();
        totalSum = 0.0f;
        return;
    }
    const size_t n = static_cast<size_t>(width) * static_cast<size_t>(height);
    cdf.resize(n);
    float sum = ref_luminance(img[0], img[1], img[2]);
    cdf[0] = sum;
    for (size_t i = 1; i < n; ++i) {
        const size_t idx = i * 3;
        sum = sum + ref_luminance(img[idx + 0], img[idx + 1], img[idx + 2]);
        cdf[i] = sum;
    }
    totalSum = sum;
}

static std::vector<float> make_hdr_image(int w, int h, uint32_t seed) {
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h) * 3;
    std::vector<float> img(n);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(0.0f, 10.0f);
    std::uniform_int_distribution<int> spike(0, 1023);
    for (size_t i = 0; i < n; ++i) {
        float v = dist(rng);
        if (spike(rng) == 0) v *= 50.0f;
        img[i] = v;
    }
    return img;
}

static double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

static double min_val(const std::vector<double>& v) {
    return *std::min_element(v.begin(), v.end());
}

static int verify_case(const char* name, int w, int h, const float* img, bool exact_nan) {
    int fails = 0;
    const size_t n = (w > 0 && h > 0) ? static_cast<size_t>(w) * static_cast<size_t>(h) : 0;

    std::vector<float> ref_cdf;
    float ref_sum = 0.0f;
    ref_build_cdf(w, h, img, ref_cdf, ref_sum);

    // Run GLSLPT::EnvironmentMap::BuildCDF on a copyable buffer (when valid or empty-test mode).
    bool call_env = (img != nullptr && w > 0 && h > 0);
#ifdef TEST_EMPTY_GUARDS
    call_env = true;
#endif
    if (call_env) {
        GLSLPT::EnvironmentMap env;
        env.width = w;
        env.height = h;
        env.totalSum = -123.0f;
        if (img != nullptr && n > 0) {
            // Allocate via malloc so ~EnvironmentMap's stbi_image_free matches.
            env.img = static_cast<float*>(std::malloc(n * 3 * sizeof(float)));
            std::memcpy(env.img, img, n * 3 * sizeof(float));
        } else {
            env.img = nullptr;
        }
        env.BuildCDF();

        if (n == 0 || img == nullptr) {
            if (env.cdf != nullptr) {
                std::printf("FAIL [%s]: expected cdf == nullptr for empty/null input\n", name);
                fails++;
            }
            if (!same_f32_bits(env.totalSum, 0.0f)) {
                std::printf("FAIL [%s]: expected totalSum == +0.0f, got %.9g\n", name, env.totalSum);
                fails++;
            }
        } else {
            size_t diffs = 0;
            for (size_t i = 0; i < n; ++i) {
                bool ok = exact_nan ? same_f32_bits(env.cdf[i], ref_cdf[i])
                                    : same_f32_canon(env.cdf[i], ref_cdf[i]);
                if (!ok) {
                    if (diffs < 5) {
                        std::printf("FAIL [%s]: env cdf[%zu] ref=0x%08x got=0x%08x\n",
                                    name, i, f32_bits(ref_cdf[i]), f32_bits(env.cdf[i]));
                    }
                    diffs++;
                }
            }
            if (diffs > 0) fails++;
            bool sum_ok = exact_nan ? same_f32_bits(env.totalSum, ref_sum)
                                    : same_f32_canon(env.totalSum, ref_sum);
            if (!sum_ok) {
                std::printf("FAIL [%s]: env totalSum ref=0x%08x got=0x%08x\n",
                            name, f32_bits(ref_sum), f32_bits(env.totalSum));
                fails++;
            }
        }
    }

#ifdef WITH_RATTLE_FFI
    if (w >= 0 && h >= 0 && (img != nullptr || w == 0 || h == 0)) {
        size_t safe_n = static_cast<size_t>(w) * static_cast<size_t>(h);
        // Rattle requires valid non-null slices even when empty (use a 1-element dummy vector).
        std::vector<float> dummy_img(1, 0.0f);
        std::vector<float> cdf_base(safe_n > 0 ? safe_n : 1, -999.0f);
        std::vector<float> cdf_opt(safe_n > 0 ? safe_n : 1, -999.0f);
        const float* img_ptr = (img != nullptr && safe_n > 0) ? img : dummy_img.data();
        const size_t img_len = (img != nullptr && safe_n > 0) ? safe_n * 3 : 0;
        const size_t cdf_len = safe_n;

        float sum_base = glsl_pathtracer_rattle_build_cdf_base(
            static_cast<size_t>(w), static_cast<size_t>(h),
            img_ptr, img_len, cdf_base.data(), cdf_len);
        float sum_opt = glsl_pathtracer_rattle_build_cdf_opt(
            static_cast<size_t>(w), static_cast<size_t>(h),
            img_ptr, img_len, cdf_opt.data(), cdf_len);

        if (safe_n == 0) {
            if (!same_f32_bits(sum_base, 0.0f) || !same_f32_bits(sum_opt, 0.0f)) {
                std::printf("FAIL [%s]: rattle empty sum mismatch base=0x%08x opt=0x%08x\n",
                            name, f32_bits(sum_base), f32_bits(sum_opt));
                fails++;
            }
        } else {
            size_t d_base = 0, d_opt = 0, d_pair = 0;
            for (size_t i = 0; i < safe_n; ++i) {
                if (!same_f32_canon(cdf_base[i], ref_cdf[i])) d_base++;
                if (!same_f32_canon(cdf_opt[i], ref_cdf[i])) d_opt++;
                if (!same_f32_canon(cdf_base[i], cdf_opt[i])) d_pair++;
            }
            if (d_base || d_opt || d_pair ||
                !same_f32_canon(sum_base, ref_sum) ||
                !same_f32_canon(sum_opt, ref_sum)) {
                std::printf("FAIL [%s]: rattle diffs base=%zu opt=%zu pair=%zu sum_ref=0x%08x sum_base=0x%08x sum_opt=0x%08x\n",
                            name, d_base, d_opt, d_pair,
                            f32_bits(ref_sum), f32_bits(sum_base), f32_bits(sum_opt));
                fails++;
            }
        }
    }
#endif

    if (fails == 0) {
        std::printf("PASS [%-20s] %dx%d totalSum=%.6f hash=0x%016llx\n",
                    name, w, h, ref_sum,
                    static_cast<unsigned long long>(fnv1a_f32(ref_cdf.data(), ref_cdf.size())));
    }
    return fails;
}

static void bench_size(const char* label, int w, int h, const float* img, int rounds) {
    using clk = std::chrono::steady_clock;
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<double> t_env;
#ifdef WITH_RATTLE_FFI
    std::vector<double> t_rbase, t_ropt;
    std::vector<float> cdf_buf(n);
#endif
    GLSLPT::EnvironmentMap env;
    env.width = w;
    env.height = h;
    env.img = const_cast<float*>(img);

    volatile float sink = 0.0f;
    for (int r = -3; r < rounds; ++r) {
        {
            auto t0 = clk::now();
            env.BuildCDF();
            auto t1 = clk::now();
            sink = env.totalSum + env.cdf[n - 1];
            delete[] env.cdf;
            env.cdf = nullptr;
            if (r >= 0) t_env.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
#ifdef WITH_RATTLE_FFI
        {
            auto t0 = clk::now();
            float s = glsl_pathtracer_rattle_build_cdf_base(
                static_cast<size_t>(w), static_cast<size_t>(h),
                img, n * 3, cdf_buf.data(), n);
            auto t1 = clk::now();
            sink = s + cdf_buf[n - 1];
            if (r >= 0) t_rbase.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
        {
            auto t0 = clk::now();
            float s = glsl_pathtracer_rattle_build_cdf_opt(
                static_cast<size_t>(w), static_cast<size_t>(h),
                img, n * 3, cdf_buf.data(), n);
            auto t1 = clk::now();
            sink = s + cdf_buf[n - 1];
            if (r >= 0) t_ropt.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
#endif
    }
    env.img = nullptr; // Do not let ~EnvironmentMap free caller buffer.
    (void)sink;

    std::printf("BENCH %-20s %dx%d (%d rounds): env_med=%.3f ms (min=%.3f ms)",
                label, w, h, rounds, median(t_env), min_val(t_env));
#ifdef WITH_RATTLE_FFI
    std::printf(" | rattle_base_med=%.3f ms | rattle_opt_med=%.3f ms (prealloc cdf)",
                median(t_rbase), median(t_ropt));
#endif
    std::printf("\n");
}

int main(int argc, char** argv) {
    bool do_bench = false;
    int rounds = 25;
    const char* hdr_path = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--bench") == 0) do_bench = true;
        else if (std::strcmp(argv[i], "--rounds") == 0 && i + 1 < argc) rounds = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--hdr") == 0 && i + 1 < argc) hdr_path = argv[++i];
    }

    int fails = 0;

    // 1. Empty / invalid dimension guards (checked against BuildCDF only under -DTEST_EMPTY_GUARDS).
    fails += verify_case("null_img", 4, 4, nullptr, true);
    fails += verify_case("zero_0x0", 0, 0, nullptr, true);
    {
        auto dummy = make_hdr_image(2, 2, 1);
        fails += verify_case("zero_0x5", 0, 5, dummy.data(), true);
        fails += verify_case("zero_5x0", 5, 0, dummy.data(), true);
        fails += verify_case("neg_m1x4", -1, 4, dummy.data(), true);
        fails += verify_case("neg_4xm1", 4, -1, dummy.data(), true);
    }

    // 2. Small / odd shapes.
    {
        auto img = make_hdr_image(1, 1, 101);
        fails += verify_case("1x1", 1, 1, img.data(), true);
    }
    {
        auto img = make_hdr_image(1, 7, 102);
        fails += verify_case("1x7", 1, 7, img.data(), true);
    }
    {
        auto img = make_hdr_image(7, 1, 103);
        fails += verify_case("7x1", 7, 1, img.data(), true);
    }
    {
        auto img = make_hdr_image(13, 17, 104);
        fails += verify_case("13x17", 13, 17, img.data(), true);
    }

    // 3. Special IEEE-754 edge values (-0, +0, subnormal, negative, Inf, NaN).
    {
        const float inf = std::numeric_limits<float>::infinity();
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float den = std::numeric_limits<float>::denorm_min();
        std::vector<float> special = {
            -0.0f, -0.0f, -0.0f,
            0.0f, 0.0f, 0.0f,
            den, den * 2.0f, den * 3.0f,
            1.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 1.0f,
            -1.0f, -2.0f, -3.0f,
            1e20f, 1e10f, 1e5f,
        };
        fails += verify_case("special_finite_8x1", 8, 1, special.data(), true);

        std::vector<float> nonfinite = {
            1.0f, 2.0f, 3.0f,
            inf, 0.0f, 0.0f,
            -inf, 0.0f, 0.0f,
            nan, 1.0f, 2.0f,
        };
        fails += verify_case("special_nonfinite", 4, 1, nonfinite.data(), false);
    }

    // 4. Synthetic HDR sizes.
    auto img_1k = make_hdr_image(1024, 512, 2024);
    fails += verify_case("synth_1024x512", 1024, 512, img_1k.data(), true);

    // 5. Real shipped HDR asset (4096x2048 sunset.hdr).
    int hdr_w = 0, hdr_h = 0;
    float* hdr_img = nullptr;
    if (hdr_path != nullptr) {
        hdr_img = stbi_loadf(hdr_path, &hdr_w, &hdr_h, nullptr, 3);
        if (hdr_img == nullptr) {
            std::printf("FAIL: could not load HDR %s\n", hdr_path);
            return 2;
        }
        fails += verify_case("sunset_hdr", hdr_w, hdr_h, hdr_img, true);
    }

    if (do_bench) {
        bench_size("synth_1024x512", 1024, 512, img_1k.data(), rounds);
        if (hdr_img != nullptr) {
            bench_size("sunset_hdr", hdr_w, hdr_h, hdr_img, rounds);
        }
        auto img_8k = make_hdr_image(8192, 4096, 8192);
        fails += verify_case("synth_8192x4096", 8192, 4096, img_8k.data(), true);
        bench_size("synth_8192x4096", 8192, 4096, img_8k.data(), std::min(rounds, 15));
    }

    if (hdr_img != nullptr) stbi_image_free(hdr_img);
    std::printf("SUMMARY: fails=%d\n", fails);
    return fails == 0 ? 0 : 1;
}
