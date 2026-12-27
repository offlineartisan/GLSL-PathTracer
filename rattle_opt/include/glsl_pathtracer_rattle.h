/* SPDX-License-Identifier: MIT */
#ifndef GLSL_PATHTRACER_RATTLE_H
#define GLSL_PATHTRACER_RATTLE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Two-pass reference CDF builder (allocates temporary weights vector).
 *
 * Preconditions:
 *   - `img_ptr != NULL` if `width * height > 0`, with `img_len >= width * height * 3`.
 *   - `cdf_ptr != NULL` if `width * height > 0`, with `cdf_len >= width * height`.
 *   - `img_ptr` and `cdf_ptr` must not alias.
 *   - `width * height * 3` must not overflow `size_t`.
 *
 * Returns `cdf[width * height - 1]` (or `+0.0f` when `width == 0 || height == 0`).
 */
float glsl_pathtracer_rattle_build_cdf_base(
    size_t width,
    size_t height,
    const float *img_ptr,
    size_t img_len,
    float *cdf_ptr,
    size_t cdf_len);

/*
 * Single-pass fused CDF builder (zero temporary allocation).
 * Same preconditions and return value as `glsl_pathtracer_rattle_build_cdf_base`.
 */
float glsl_pathtracer_rattle_build_cdf_opt(
    size_t width,
    size_t height,
    const float *img_ptr,
    size_t img_len,
    float *cdf_ptr,
    size_t cdf_len);

#ifdef __cplusplus
}
#endif

#endif /* GLSL_PATHTRACER_RATTLE_H */
