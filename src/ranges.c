// Measures the smallest and largest value of every step of the math over the
// full image, with camera and shadow rays kept apart. This decides how many
// integer bits each value needs in fixed point.
//
// Build: gcc -Wall -Wextra src/ranges.c -o build/ranges -lm

// Pull in the float renderer itself, so this measures the real reference.
#define main float_main
#include "main.c"
#undef main

// Floor points farther than this skip their shadow ray.
#define FLOOR_T_CAP 8.0f

typedef enum {
    DIR_X, DIR_Y, DIR_Z, OC_X, OC_Y, OC_Z, A, H, OC_DOT_OC, C, H_SQUARED,
    A_TIMES_C, DISC, ROOT, NUMERATOR, SPHERE_T, FLOOR_T, HIT_X, HIT_Y, HIT_Z,
    NORMAL_X, NORMAL_Y, NORMAL_Z, FACING, NUM_VALUES
} value_id;

static const char *const value_names[NUM_VALUES] = {
    "direction.x", "direction.y", "direction.z", "oc.x", "oc.y", "oc.z", "a",
    "h", "dot(oc, oc)", "c", "h*h", "a*c", "disc", "sqrt(disc)",
    "h - sqrt(disc)", "t (sphere hit)", "t (floor hit)", "hit point.x",
    "hit point.y", "hit point.z", "normal.x", "normal.y", "normal.z",
    "dot(n, light)",
};

typedef struct {
    float min[NUM_VALUES], max[NUM_VALUES];
} ranges;

static void clear(ranges *g) {
    for (int i = 0; i < NUM_VALUES; i++) {
        g->min[i] = INFINITY;
        g->max[i] = -INFINITY;
    }
}

static void record(ranges *g, value_id id, float value) {
    if (value < g->min[id]) g->min[id] = value;
    if (value > g->max[id]) g->max[id] = value;
}

static void record_vec3(ranges *g, value_id x_id, vec3 v) {
    record(g, x_id, v.x);
    record(g, x_id + 1, v.y);
    record(g, x_id + 2, v.z);
}

// The same steps as hit_sphere, recording each one. Stops the program if the
// answer is ever different from hit_sphere's.
static void measure_sphere_test(ranges *g, ray r, sphere s) {
    vec3 oc = subtract(s.center, r.origin);
    float a = dot(r.direction, r.direction);
    float h = dot(r.direction, oc);
    float oc_dot_oc = dot(oc, oc);
    float c = oc_dot_oc - s.radius * s.radius;
    float disc = h * h - a * c;
    record_vec3(g, DIR_X, r.direction);
    record_vec3(g, OC_X, oc);
    record(g, A, a);
    record(g, H, h);
    record(g, OC_DOT_OC, oc_dot_oc);
    record(g, C, c);
    record(g, H_SQUARED, h * h);
    record(g, A_TIMES_C, a * c);
    record(g, DISC, disc);

    bool hit = false;
    float t = 0.0f;
    if (disc >= 0.0f) {
        float root = sqrtf(disc);
        t = (h - root) / a;
        hit = t > 0.0f;
        record(g, ROOT, root);
        record(g, NUMERATOR, h - root);
        if (hit) {
            record(g, SPHERE_T, t);
        }
    }

    float check_t = 0.0f;
    bool check_hit = hit_sphere(r, s, &check_t);
    if (hit != check_hit || (hit && fabsf(t - check_t) > 1e-5f)) {
        fprintf(stderr, "measure_sphere_test does not match hit_sphere\n");
        exit(EXIT_FAILURE);
    }
}

// Bits left of the binary point, including the sign bit.
static int integer_bits(float min, float max) {
    int bits = 1;
    while (min < -ldexpf(1.0f, bits - 1) || max >= ldexpf(1.0f, bits - 1)) {
        bits++;
    }
    return bits;
}

static void print_ranges(const char *title, const ranges *g) {
    printf("\n%s\n%-16s %12s %12s %5s\n", title, "value", "min", "max", "bits");
    for (int i = 0; i < NUM_VALUES; i++) {
        if (g->min[i] <= g->max[i]) {
            printf("%-16s %12.5f %12.5f %5d\n", value_names[i], g->min[i],
                   g->max[i], integer_bits(g->min[i], g->max[i]));
        }
    }
}

int main(void) {
    static ranges camera, shadow, shadow_capped;
    clear(&camera);
    clear(&shadow);
    clear(&shadow_capped);
    float farthest_shadowed_t = 0.0f;
    int skipped = 0;

    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            ray r = camera_ray(x, y);
            for (int i = 0; i < NUM_SPHERES; i++) {
                measure_sphere_test(&camera, r, scene[i]);
            }
            float t;
            if (hit_floor(r, &t)) {
                record(&camera, FLOOR_T, t);
            }

            int surface = closest_hit(r, &t);
            if (surface < 0) {
                continue;
            }
            vec3 p = point_at(r, t);
            vec3 n = surface_normal(p, surface);
            float facing = dot(n, light);
            record_vec3(&camera, HIT_X, p);
            record_vec3(&camera, NORMAL_X, n);
            record(&camera, FACING, facing);
            if (facing <= 0.0f) {
                continue;  // no shadow ray
            }

            bool far_floor = surface == FLOOR && t >= FLOOR_T_CAP;
            skipped += far_floor;
            if (surface == FLOOR && in_shadow(p, surface) &&
                t > farthest_shadowed_t) {
                farthest_shadowed_t = t;
            }
            for (int i = 0; i < NUM_SPHERES; i++) {
                if (i == surface) {
                    continue;
                }
                ray to_light = {p, light};
                measure_sphere_test(&shadow, to_light, scene[i]);
                record_vec3(&shadow, HIT_X, p);
                if (!far_floor) {
                    measure_sphere_test(&shadow_capped, to_light, scene[i]);
                    record_vec3(&shadow_capped, HIT_X, p);
                }
            }
        }
    }

    print_ranges("Camera rays", &camera);
    print_ranges("Shadow rays, every floor point (hit point = ray origin)",
                 &shadow);
    print_ranges("Shadow rays, only floor points with t < 8", &shadow_capped);

    printf("\nfarthest floor t in shadow, as seen by the camera: %.5f\n",
           farthest_shadowed_t);
    // The whole shadow, including parts hidden behind spheres. A sphere's
    // shadow is an ellipse around the point where its center lands.
    for (int i = 0; i < NUM_SPHERES; i++) {
        float slope = light.z / light.y;
        float middle = scene[i].center.z - slope * (scene[i].center.y - floor_y);
        float reach = scene[i].radius * sqrtf(1.0f + slope * slope);
        printf("%s shadow ends at z = t = %.5f\n", surface_names[i],
               middle + reach);
    }
    printf("floor pixels that skip the shadow ray at t >= 8: %d\n", skipped);
    return EXIT_SUCCESS;
}
