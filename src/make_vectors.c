// Writes testdata/sphere_test.hex: inputs and expected outputs for one sphere
// test. Every expected value comes from fixed_sphere_test. Only integers and a
// fixed seed are used, so the file is the same every time.
//
// Build: gcc -Wall -Wextra src/make_vectors.c src/fixed.c -o build/make_vectors -lm

#include <stdlib.h>

#include "vectors.h"

#define WIDTH  400
#define HEIGHT 300

#define POS_ONE (1 << 14)  // 1.0 for origins and centers
#define DIR_ONE (1 << 16)  // 1.0 for directions
#define C_ONE   (1 << 17)  // 1.0 for radius squared

typedef struct {
    fixed_vec3 origin, dir, center;
    int32_t radius_squared;
} test_case;

static FILE *file;
static int line_count;
static int hit_count;

// ---------------------------------------------------------------------------
// Random numbers (xorshift64)

static uint64_t random_state = 18240;

// A random whole number from low to high, both included.
static int32_t random_int(int32_t low, int32_t high) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 7;
    random_state ^= random_state << 17;
    uint32_t span = (uint32_t)(high - low) + 1;
    return low + (int32_t)((random_state >> 16) % span);
}

static fixed_vec3 random_vec3(int32_t limit) {
    fixed_vec3 v;
    v.x = random_int(-limit, limit);
    v.y = random_int(-limit, limit);
    v.z = random_int(-limit, limit);
    return v;
}

// ---------------------------------------------------------------------------
// Running and writing cases

// Run the fixed-point sphere test. Returns false if any value inside it didn't
// fit in its width, which means the inputs are outside the allowed ranges.
static bool run(test_case c, sphere_result *r) {
    fixed_clear_overflows();
    *r = fixed_sphere_test(c.origin, c.dir, c.center, c.radius_squared);
    return fixed_overflows() == 0;
}

static void write_case(test_case c, sphere_result r) {
    const int32_t fields[NUM_FIELDS] = {
        c.origin.x, c.origin.y, c.origin.z, c.dir.x, c.dir.y, c.dir.z,
        c.center.x, c.center.y, c.center.z, c.radius_squared, r.hit, r.t,
    };
    char bits[VECTOR_BITS];
    int n = 0;
    bits[n++] = 0;
    bits[n++] = 0;
    for (int i = 0; i < NUM_FIELDS; i++) {
        for (int b = field_bits[i] - 1; b >= 0; b--) {
            bits[n++] = (char)(((uint32_t)fields[i] >> b) & 1);
        }
    }
    if (n != VECTOR_BITS) {
        fprintf(stderr, "the fields add up to %d bits\n", n);
        exit(EXIT_FAILURE);
    }
    for (int i = 0; i < VECTOR_BITS; i += 4) {
        int digit = bits[i] * 8 + bits[i + 1] * 4 + bits[i + 2] * 2 + bits[i + 3];
        fputc("0123456789abcdef"[digit], file);
    }
    fputc('\n', file);
    line_count++;
    hit_count += r.hit;
}

static void end_group(const char *name) {
    static int first_line = 1, hits_before = 0;
    int count = line_count - first_line + 1;
    int hits = hit_count - hits_before;
    printf("%-18s lines %5d to %5d: %5d cases, %5d hits, %5d misses\n", name,
           first_line, line_count, count, hits, count - hits);
    first_line = line_count + 1;
    hits_before = hit_count;
}

// ---------------------------------------------------------------------------
// Cases captured from the renderer

static bool want_shadow_rays;
static int num_captured;
static test_case captured[8];
static sphere_result captured_result[8];

static void capture(bool is_shadow_ray, fixed_vec3 origin, fixed_vec3 dir,
                    fixed_vec3 center, int32_t radius_squared, sphere_result r) {
    if (is_shadow_ray == want_shadow_rays && num_captured < 8) {
        captured[num_captured] = (test_case){origin, dir, center, radius_squared};
        captured_result[num_captured] = r;
        num_captured++;
    }
}

// Render random pixels, and keep one of the sphere tests each one runs.
static void renderer_cases(bool shadow_rays, int count) {
    want_shadow_rays = shadow_rays;
    fixed_listener = capture;
    while (count > 0) {
        num_captured = 0;
        int x = random_int(0, WIDTH - 1);
        int y = random_int(0, HEIGHT - 1);
        fixed_trace(x, y);
        if (num_captured > 0) {
            int i = random_int(0, num_captured - 1);
            write_case(captured[i], captured_result[i]);
            count--;
        }
    }
    fixed_listener = NULL;
}

// ---------------------------------------------------------------------------
// Made-up cases

// Direction from one point toward another, scaled so its largest part is
// between 0.25 and 1.
static fixed_vec3 aim(fixed_vec3 from, fixed_vec3 to) {
    int64_t x = (int64_t)to.x - from.x;
    int64_t y = (int64_t)to.y - from.y;
    int64_t z = (int64_t)to.z - from.z;
    int64_t largest = 1;
    if (llabs(x) > largest) largest = llabs(x);
    if (llabs(y) > largest) largest = llabs(y);
    if (llabs(z) > largest) largest = llabs(z);
    int64_t size = random_int(DIR_ONE / 4, DIR_ONE);
    return (fixed_vec3){(int32_t)(x * size / largest),
                        (int32_t)(y * size / largest),
                        (int32_t)(z * size / largest)};
}

static fixed_vec3 negate(fixed_vec3 v) {
    return (fixed_vec3){-v.x, -v.y, -v.z};
}

// Random origin and sphere, with the ray aimed near the sphere. The target is
// up to `spread` away from the center in x, y, and z.
static test_case aimed_case(int32_t spread) {
    test_case c;
    c.origin = random_vec3(4 * POS_ONE);
    c.center = random_vec3(4 * POS_ONE - 1);
    c.radius_squared = random_int(C_ONE / 16, C_ONE);
    fixed_vec3 offset = random_vec3(spread);
    c.dir = aim(c.origin, (fixed_vec3){c.center.x + offset.x,
                                       c.center.y + offset.y,
                                       c.center.z + offset.z});
    return c;
}

// The ray misses by a wide margin: it still misses, forward and backward, when
// the sphere's radius squared is doubled.
static void clear_miss_cases(int count) {
    while (count > 0) {
        test_case c = aimed_case(4 * POS_ONE);
        test_case bigger = c;
        bigger.radius_squared *= 2;
        test_case backward = bigger;
        backward.dir = negate(c.dir);
        sphere_result r, r_bigger, r_backward;
        if (run(c, &r) && run(bigger, &r_bigger) && run(backward, &r_backward) &&
            !r.hit && !r_bigger.hit && !r_backward.hit) {
            write_case(c, r);
            count--;
        }
    }
}

// Start with one ray that hits and one that misses the same sphere, then keep
// halving the gap between them. This ends with two directions about one step
// apart, one on each side of the sphere's outline. Both are written.
static void near_tangent_cases(int pairs) {
    while (pairs > 0) {
        test_case hit = aimed_case(0);
        test_case miss = hit;
        fixed_vec3 offset = random_vec3(3 * POS_ONE);
        miss.dir = aim(hit.origin, (fixed_vec3){hit.center.x + offset.x,
                                                hit.center.y + offset.y,
                                                hit.center.z + offset.z});
        sphere_result r_hit, r_miss, r;
        if (!run(hit, &r_hit) || !run(miss, &r_miss) || !r_hit.hit ||
            r_miss.hit) {
            continue;
        }
        bool in_range = true;
        for (int i = 0; i < 20 && in_range; i++) {
            test_case middle = hit;
            middle.dir.x = (hit.dir.x + miss.dir.x) / 2;
            middle.dir.y = (hit.dir.y + miss.dir.y) / 2;
            middle.dir.z = (hit.dir.z + miss.dir.z) / 2;
            in_range = run(middle, &r);
            if (r.hit) {
                hit = middle;
                r_hit = r;
            } else {
                miss = middle;
                r_miss = r;
            }
        }
        if (in_range && abs(hit.dir.x - miss.dir.x) <= 1 &&
            abs(hit.dir.y - miss.dir.y) <= 1 &&
            abs(hit.dir.z - miss.dir.z) <= 1) {
            write_case(hit, r_hit);
            write_case(miss, r_miss);
            pairs--;
        }
    }
}

// The sphere is directly behind the origin: the ray would hit if it were
// turned around.
static void behind_cases(int count) {
    while (count > 0) {
        test_case forward = aimed_case(POS_ONE / 2);
        test_case c = forward;
        c.dir = negate(forward.dir);
        sphere_result r_forward, r;
        if (run(forward, &r_forward) && run(c, &r) && r_forward.hit && !r.hit) {
            write_case(c, r);
            count--;
        }
    }
}

// The origin is inside the sphere. The nearer crossing is behind it, so these
// are misses.
static void inside_cases(int count) {
    while (count > 0) {
        test_case c = aimed_case(POS_ONE);
        c.radius_squared = random_int(C_ONE / 2, C_ONE);
        // 0.4 in x, y, and z is at most 0.69 away, and the radius is over 0.7.
        fixed_vec3 offset = random_vec3(POS_ONE * 2 / 5);
        c.origin = (fixed_vec3){c.center.x + offset.x, c.center.y + offset.y,
                                c.center.z + offset.z};
        sphere_result r;
        if (run(c, &r)) {
            write_case(c, r);
            count--;
        }
    }
}

// Half have every input picked at random across its full range. The other half
// are aimed near the sphere, so plenty of them hit.
static void random_cases(int count) {
    while (count > 0) {
        test_case c = aimed_case(POS_ONE);
        if (count % 2 == 0) {
            c.origin = random_vec3(8 * POS_ONE - 1);
            c.center = random_vec3(8 * POS_ONE - 1);
            c.dir = random_vec3(DIR_ONE);
            c.radius_squared = random_int(0, C_ONE);
        }
        sphere_result r;
        if (run(c, &r)) {
            write_case(c, r);
            count--;
        }
    }
}

int main(void) {
    const formats chosen = CHOSEN_FORMATS;
    fixed_init(&chosen);
    file = fopen(VECTOR_PATH, "w");
    if (file == NULL) {
        perror(VECTOR_PATH);
        return EXIT_FAILURE;
    }

    renderer_cases(false, 3000);
    end_group("camera rays");
    renderer_cases(true, 3000);
    end_group("shadow rays");
    clear_miss_cases(2000);
    end_group("clear misses");
    near_tangent_cases(1000);
    end_group("near-tangent rays");
    behind_cases(1000);
    end_group("sphere behind");
    inside_cases(500);
    end_group("origin inside");
    random_cases(3500);
    end_group("random rays");

    bool write_failed = ferror(file) != 0;
    if (fclose(file) != 0 || write_failed) {
        perror(VECTOR_PATH);
        return EXIT_FAILURE;
    }
    printf("wrote %d cases to %s\n", line_count, VECTOR_PATH);
    return EXIT_SUCCESS;
}
