// The renderer in fixed point. Every value is an integer with a chosen width,
// the way it would be in hardware. See fixed.c.
#ifndef FIXED_H
#define FIXED_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

// A signed number with int_bits left of the binary point, including the sign
// bit, and frac_bits to the right. The stored integer is value * 2^frac_bits.
typedef struct {
    int int_bits, frac_bits;
} format;

// The width of every stored value. Change these to try other precisions.
typedef struct {
    const char *name;
    format dir;         // ray direction
    format pos;         // hit points, sphere centers, and oc
    format a, h, c;     // the sphere test's dot products. c also sets r*r
    format t;           // distance along the ray
    format normal;      // surface normal and dot(n, light)
    format inv_radius;  // 1 / radius
    format gray;        // gray level
    format bright;      // brightness before the gray level
} formats;

// The final widths, in the same order as the struct. Every multiply fits in one
// 25x18 DSP. The reasons are in CLAUDE.md.
#define CHOSEN_FORMATS                                                 \
    {"18", {2, 16}, {4, 14}, {2, 16}, {4, 14}, {8, 17}, {4, 14}, {2, 16}, \
     {3, 15}, {2, 16}, {9, 16}}

typedef struct {
    int32_t x, y, z;
} fixed_vec3;

// One ray-sphere test. t is only set on a hit.
typedef struct {
    bool hit;
    int32_t t;
} sphere_result;

typedef struct {
    int surface;   // 0 to 2 for spheres, 3 for the floor, -1 for background
    bool blocked;  // faces the light, but a sphere is in the way
    uint8_t brightness;
} pixel_result;

// Pick the widths and work out the constants. Also clears the overflow counts.
void fixed_init(const formats *f);

// The per-pixel math. Integers only.
pixel_result fixed_trace(int x, int y);
sphere_result fixed_sphere_test(fixed_vec3 origin, fixed_vec3 dir,
                                fixed_vec3 center, int32_t radius_squared);

// If set, this is called with every sphere test fixed_trace runs. The test data
// generator uses it to capture the renderer's real inputs and outputs.
typedef void (*sphere_test_listener)(bool is_shadow_ray, fixed_vec3 origin,
                                     fixed_vec3 dir, fixed_vec3 center,
                                     int32_t radius_squared, sphere_result r);
extern sphere_test_listener fixed_listener;

// How many values haven't fit in their width since the last init or clear.
long fixed_overflows(void);
void fixed_clear_overflows(void);
void fixed_print_overflows(FILE *out);

// Estimated 25x18 signed DSP multipliers, if every multiply gets its own.
int dsps_for_multiply(format u, format v);
int fixed_sphere_test_dsps(const formats *f);
void fixed_print_dsps(const formats *f);

#endif
