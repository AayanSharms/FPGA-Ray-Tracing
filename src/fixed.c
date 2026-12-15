// The renderer in fixed point, written the way the hardware would work.
//
// - All per-pixel math is on integers, including the square root and divide.
//   Floats are only used in fixed_init, to turn constants into integers.
// - Every result goes through fit(), which checks it against its width. If it
//   doesn't fit, that's counted, and the value wraps like a register would.
// - int64_t holds full-size products, because C has no 43-bit type. Each one
//   has a declared width too, and fit() checks it.
// - Dot products are added at full precision and rounded once.

#include "fixed.h"

#include <math.h>
#include <stdlib.h>

#define BACKGROUND  128
#define NUM_SPHERES 3
#define FLOOR       NUM_SPHERES

typedef enum {
    S_CONSTANT, S_DIR, S_OC, S_A, S_H, S_C, S_H_SQUARED, S_A_TIMES_C, S_DISC,
    S_RADICAND, S_ROOT, S_NUMERATOR, S_T, S_HIT_POINT, S_FROM_CENTER, S_NORMAL,
    S_FACING, S_BRIGHT, S_PIXEL, NUM_SIGNALS
} signal_id;

static const char *const signal_names[NUM_SIGNALS] = {
    "constant", "direction", "oc", "a", "h", "c", "h*h", "a*c", "disc",
    "sqrt input", "sqrt output", "h - sqrt(disc)", "t", "hit point",
    "hit point - center", "normal", "dot(n, light)", "bright", "pixel",
};

typedef struct {
    fixed_vec3 center;
    int32_t radius_squared, inv_radius, gray;
} fixed_sphere;

static formats fmt;
static fixed_sphere scene[NUM_SPHERES];
static fixed_vec3 light;
static int32_t floor_y, floor_gray;
static long overflows[NUM_SIGNALS];
sphere_test_listener fixed_listener;

// ---------------------------------------------------------------------------
// Fixed-point building blocks

static int width(format f) {
    return f.int_bits + f.frac_bits;
}

// Check that a value fits in its format. If not, count it and keep only the low
// bits, which is what a register of that width would hold.
static int64_t fit(signal_id id, int64_t value, format f) {
    int bits = width(f);
    int64_t limit = (int64_t)1 << (bits - 1);
    if (value >= -limit && value < limit) {
        return value;
    }
    overflows[id]++;
    uint64_t low = (uint64_t)value & (((uint64_t)1 << bits) - 1);
    return (low & (uint64_t)limit) ? (int64_t)low - 2 * limit : (int64_t)low;
}

// Change the number of fraction bits. Dropping bits rounds to nearest, by
// adding half of the new last bit and then shifting. Halfway goes up.
static int64_t set_frac(int64_t value, int from, int to) {
    if (to >= from) {
        return value * ((int64_t)1 << (to - from));
    }
    int drop = from - to;
    return (value + ((int64_t)1 << (drop - 1))) >> drop;
}

// Full-size product. Its fraction bits are the two inputs' added together.
static int64_t multiply(int32_t u, int32_t v) {
    return (int64_t)u * v;
}

static int64_t dot(fixed_vec3 u, fixed_vec3 v) {
    return multiply(u.x, v.x) + multiply(u.y, v.y) + multiply(u.z, v.z);
}

static fixed_vec3 subtract(signal_id id, fixed_vec3 u, fixed_vec3 v, format f) {
    return (fixed_vec3){(int32_t)fit(id, (int64_t)u.x - v.x, f),
                        (int32_t)fit(id, (int64_t)u.y - v.y, f),
                        (int32_t)fit(id, (int64_t)u.z - v.z, f)};
}

// Square root, one result bit per step, using only shifts, compares, and
// subtracts. The input has 2 * result_bits bits. Rounds down.
static int32_t square_root(int64_t value, int result_bits) {
    int64_t remainder = 0;
    int64_t root = 0;
    for (int i = result_bits - 1; i >= 0; i--) {
        remainder = (remainder << 2) | ((value >> (2 * i)) & 3);
        int64_t trial = (root << 2) | 1;
        root <<= 1;
        if (remainder >= trial) {
            remainder -= trial;
            root |= 1;
        }
    }
    return (int32_t)root;
}

// num / den for a positive num and den, one result bit per step, using only
// shifts, compares, and subtracts. Rounds down. The result is in format t.
static int32_t divide(int32_t num, int num_frac, int32_t den, int den_frac) {
    int result_bits = width(fmt.t) - 1;  // every bit but the sign
    int shift = fmt.t.frac_bits + den_frac - num_frac;
    int64_t dividend = (int64_t)num << shift;

    int64_t remainder = dividend >> result_bits;
    if (remainder >= den) {
        overflows[S_T]++;  // too big for format t
        return 0;
    }
    int64_t quotient = 0;
    for (int i = result_bits - 1; i >= 0; i--) {
        remainder = (remainder << 1) | ((dividend >> i) & 1);
        quotient <<= 1;
        if (remainder >= den) {
            remainder -= den;
            quotient |= 1;
        }
    }
    return (int32_t)quotient;
}

// ---------------------------------------------------------------------------
// Setup. The only place with floats.

static int32_t constant(double value, format f) {
    return (int32_t)fit(S_CONSTANT, llround(ldexp(value, f.frac_bits)), f);
}

static fixed_vec3 constant_vec3(double x, double y, double z, format f) {
    return (fixed_vec3){constant(x, f), constant(y, f), constant(z, f)};
}

static fixed_sphere make_sphere(double x, double y, double z, double radius,
                                double gray) {
    fixed_sphere s;
    s.center = constant_vec3(x, y, z, fmt.pos);
    s.radius_squared = constant(radius * radius, fmt.c);
    s.inv_radius = constant(1.0 / radius, fmt.inv_radius);
    s.gray = constant(gray, fmt.gray);
    return s;
}

static void require(bool ok, const char *rule) {
    if (!ok) {
        fprintf(stderr, "formats \"%s\" break a rule: %s\n", fmt.name, rule);
        exit(EXIT_FAILURE);
    }
}

void fixed_init(const formats *f) {
    fmt = *f;
    fixed_clear_overflows();

    require(fmt.dir.frac_bits >= 9, "pixel directions need 9 fraction bits");
    require(fmt.t.frac_bits + fmt.a.frac_bits >= fmt.h.frac_bits &&
            fmt.t.frac_bits + fmt.dir.frac_bits >= fmt.h.frac_bits,
            "the divide can't shift its input right");
    require(width(fmt.dir) <= 32 && width(fmt.pos) <= 32 &&
            width(fmt.a) <= 32 && width(fmt.h) <= 28 && width(fmt.c) <= 32 &&
            width(fmt.t) <= 32 && width(fmt.normal) <= 32 &&
            width(fmt.a) + width(fmt.c) <= 60 &&
            width(fmt.h) + fmt.t.frac_bits + fmt.a.frac_bits -
                fmt.h.frac_bits <= 62,
            "a value doesn't fit in its C type");

    scene[0] = make_sphere(0.0, 0.0, 3.0, 1.0, 1.0);
    scene[1] = make_sphere(-1.6, -0.3, 4.0, 0.7, 0.6);
    scene[2] = make_sphere(1.0, -0.5, 2.2, 0.5, 0.8);
    light = constant_vec3(1.0 / 3.0, 2.0 / 3.0, -2.0 / 3.0, fmt.dir);
    floor_y = constant(-1.0, fmt.pos);
    floor_gray = constant(0.5, fmt.gray);
}

// ---------------------------------------------------------------------------
// Per-pixel math. Integers only.

// Pixel (x, y)'s direction is ((2x - 399) / 512, (299 - 2y) / 512, 1), which
// is exact with 9 fraction bits.
static fixed_vec3 camera_direction(int x, int y) {
    int up = fmt.dir.frac_bits - 9;
    fixed_vec3 d;
    d.x = (int32_t)fit(S_DIR, (int64_t)(2 * x - 399) * (1 << up), fmt.dir);
    d.y = (int32_t)fit(S_DIR, (int64_t)(299 - 2 * y) * (1 << up), fmt.dir);
    d.z = (int32_t)fit(S_DIR, (int64_t)1 << fmt.dir.frac_bits, fmt.dir);
    return d;
}

sphere_result fixed_sphere_test(fixed_vec3 origin, fixed_vec3 dir,
                                fixed_vec3 center, int32_t radius_squared) {
    sphere_result miss = {false, 0};
    int disc_frac = 2 * fmt.h.frac_bits;

    fixed_vec3 oc = subtract(S_OC, center, origin, fmt.pos);
    int32_t a = (int32_t)fit(S_A, set_frac(dot(dir, dir),
                             2 * fmt.dir.frac_bits, fmt.a.frac_bits), fmt.a);
    int32_t h = (int32_t)fit(S_H, set_frac(dot(dir, oc),
                             fmt.dir.frac_bits + fmt.pos.frac_bits,
                             fmt.h.frac_bits), fmt.h);
    int32_t c = (int32_t)fit(S_C, set_frac(dot(oc, oc),
                             2 * fmt.pos.frac_bits, fmt.c.frac_bits) -
                             radius_squared, fmt.c);

    // h*h is exact. a*c is lined up with it before the subtract.
    format disc_format = {8, disc_frac};
    int64_t h_squared = fit(S_H_SQUARED, multiply(h, h), disc_format);
    int64_t a_times_c = fit(S_A_TIMES_C, set_frac(multiply(a, c),
                            fmt.a.frac_bits + fmt.c.frac_bits, disc_frac),
                            disc_format);
    int64_t disc = fit(S_DISC, h_squared - a_times_c, disc_format);
    if (disc < 0) {
        return miss;
    }

    // On a hit, disc is never more than a * radius^2, so it's below 2 here.
    disc = fit(S_RADICAND, disc, (format){2, disc_frac});
    if (disc < 0) {
        return miss;  // only after an overflow
    }
    int32_t root = (int32_t)fit(S_ROOT, square_root(disc, fmt.h.frac_bits + 1),
                                (format){2, fmt.h.frac_bits});

    // The sign of the numerator is the sign of t, so a sphere behind the
    // origin is thrown out before the divide.
    int32_t numerator = (int32_t)fit(S_NUMERATOR, (int64_t)h - root, fmt.h);
    if (numerator <= 0) {
        return miss;
    }
    return (sphere_result){true, divide(numerator, fmt.h.frac_bits,
                                        a, fmt.a.frac_bits)};
}

// Test a ray against one sphere in the scene.
static sphere_result test_scene_sphere(bool is_shadow_ray, fixed_vec3 origin,
                                       fixed_vec3 dir, int i) {
    sphere_result r = fixed_sphere_test(origin, dir, scene[i].center,
                                        scene[i].radius_squared);
    if (fixed_listener != NULL) {
        fixed_listener(is_shadow_ray, origin, dir, scene[i].center,
                       scene[i].radius_squared, r);
    }
    return r;
}

static bool in_shadow(fixed_vec3 p, int surface) {
    for (int i = 0; i < NUM_SPHERES; i++) {
        if (i != surface && test_scene_sphere(true, p, light, i).hit) {
            return true;
        }
    }
    return false;
}

static uint8_t shade(int32_t facing, int32_t gray) {
    int frac = fmt.bright.frac_bits;
    int64_t bright = ((int64_t)30 << frac) +
                     set_frac((int64_t)225 * facing, fmt.normal.frac_bits, frac);
    bright = fit(S_BRIGHT, bright, fmt.bright);
    int64_t pixel = set_frac(multiply((int32_t)bright, gray),
                             frac + fmt.gray.frac_bits, 0);
    // 9 signed bits hold 0 to 255, so going over 255 is caught.
    return (uint8_t)fit(S_PIXEL, pixel, (format){9, 0});
}

pixel_result fixed_trace(int x, int y) {
    fixed_vec3 camera = {0, 0, 0};
    fixed_vec3 dir = camera_direction(x, y);
    int surface = -1;
    int32_t t = 0;
    for (int i = 0; i < NUM_SPHERES; i++) {
        sphere_result r = test_scene_sphere(false, camera, dir, i);
        if (r.hit && (surface < 0 || r.t < t)) {
            surface = i;
            t = r.t;
        }
    }

    // Past t = 8, where direction.y >= -1/8, the floor is never in shadow and
    // every sphere is closer. It needs no t, hit point, or shadow ray.
    bool far_floor = false;
    if (dir.y < 0) {
        bool is_far = dir.y >= -(1 << (fmt.dir.frac_bits - 3));
        if (is_far) {
            if (surface < 0) {
                surface = FLOOR;
                far_floor = true;
            }
        } else {
            int32_t floor_t = divide(1 << fmt.h.frac_bits, fmt.h.frac_bits,
                                     -dir.y, fmt.dir.frac_bits);
            if (surface < 0 || floor_t < t) {
                surface = FLOOR;
                t = floor_t;
            }
        }
    }
    if (surface < 0) {
        return (pixel_result){-1, false, BACKGROUND};
    }

    // The camera is at the origin and direction.z is 1, so z is just t.
    fixed_vec3 p = {0, floor_y, 0};
    if (!far_floor) {
        int from = fmt.t.frac_bits + fmt.dir.frac_bits;
        int to = fmt.pos.frac_bits;
        p.x = (int32_t)fit(S_HIT_POINT,
                           set_frac(multiply(t, dir.x), from, to), fmt.pos);
        if (surface != FLOOR) {
            p.y = (int32_t)fit(S_HIT_POINT,
                               set_frac(multiply(t, dir.y), from, to), fmt.pos);
        }
        p.z = (int32_t)fit(S_HIT_POINT, set_frac(t, fmt.t.frac_bits, to),
                           fmt.pos);
    }

    int32_t facing, gray;
    if (surface == FLOOR) {
        // The normal is (0, 1, 0), so dot(n, light) is just light.y.
        facing = (int32_t)fit(S_FACING, set_frac(light.y, fmt.dir.frac_bits,
                              fmt.normal.frac_bits), fmt.normal);
        gray = floor_gray;
    } else {
        fixed_sphere s = scene[surface];
        fixed_vec3 from_center = subtract(S_FROM_CENTER, p, s.center, fmt.pos);
        int from = fmt.pos.frac_bits + fmt.inv_radius.frac_bits;
        int to = fmt.normal.frac_bits;
        fixed_vec3 n;
        n.x = (int32_t)fit(S_NORMAL, set_frac(multiply(from_center.x,
                           s.inv_radius), from, to), fmt.normal);
        n.y = (int32_t)fit(S_NORMAL, set_frac(multiply(from_center.y,
                           s.inv_radius), from, to), fmt.normal);
        n.z = (int32_t)fit(S_NORMAL, set_frac(multiply(from_center.z,
                           s.inv_radius), from, to), fmt.normal);
        facing = (int32_t)fit(S_FACING, set_frac(dot(n, light),
                              fmt.normal.frac_bits + fmt.dir.frac_bits,
                              fmt.normal.frac_bits), fmt.normal);
        gray = s.gray;
    }

    bool blocked = facing > 0 && !far_floor && in_shadow(p, surface);
    if (facing <= 0 || blocked) {
        facing = 0;
    }
    return (pixel_result){surface, blocked, shade(facing, gray)};
}

// ---------------------------------------------------------------------------
// Reports

long fixed_overflows(void) {
    long total = 0;
    for (int i = 0; i < NUM_SIGNALS; i++) {
        total += overflows[i];
    }
    return total;
}

void fixed_clear_overflows(void) {
    for (int i = 0; i < NUM_SIGNALS; i++) {
        overflows[i] = 0;
    }
}

void fixed_print_overflows(FILE *out) {
    for (int i = 0; i < NUM_SIGNALS; i++) {
        if (overflows[i] > 0) {
            fprintf(out, "  OVERFLOW in %s: %ld times\n", signal_names[i],
                    overflows[i]);
        }
    }
}

// Pieces needed to cover a signed value on a DSP input of the given width.
// Only the top piece is signed, so every other piece loses one bit.
static int pieces(int bits, int port) {
    return (bits - 1 + port - 2) / (port - 1);
}

int dsps_for_multiply(format u, format v) {
    int one_way = pieces(width(u), 25) * pieces(width(v), 18);
    int other_way = pieces(width(v), 25) * pieces(width(u), 18);
    return one_way < other_way ? one_way : other_way;
}

int fixed_sphere_test_dsps(const formats *f) {
    return 3 * dsps_for_multiply(f->dir, f->dir) +
           3 * dsps_for_multiply(f->dir, f->pos) +
           3 * dsps_for_multiply(f->pos, f->pos) +
           dsps_for_multiply(f->h, f->h) + dsps_for_multiply(f->a, f->c);
}

static void print_multiply(const char *name, int count, format u, format v) {
    int each = dsps_for_multiply(u, v);
    printf("  %-28s %d multiplies, %2d x %2d bits, %d DSP each, %2d total\n",
           name, count, width(u), width(v), each, count * each);
}

void fixed_print_dsps(const formats *f) {
    printf(" sphere test: %d DSPs\n", fixed_sphere_test_dsps(f));
    print_multiply("a = dot(d, d)", 3, f->dir, f->dir);
    print_multiply("h = dot(d, oc)", 3, f->dir, f->pos);
    print_multiply("dot(oc, oc), used in c", 3, f->pos, f->pos);
    print_multiply("h*h", 1, f->h, f->h);
    print_multiply("a*c", 1, f->a, f->c);
    printf(" hit point and shading, once per pixel:\n");
    print_multiply("hit point x, y = t * d", 2, f->t, f->dir);
    print_multiply("normal = (P - center) / r", 3, f->pos, f->inv_radius);
    print_multiply("dot(n, light)", 3, f->normal, f->dir);
    print_multiply("225 * dot(n, light)", 1, f->normal, (format){9, 0});
    print_multiply("bright * gray", 1, f->bright, f->gray);
}
