// Renders the scene in fixed point at several widths and compares each image
// with the float reference in main.c. Saves images/fixed_<name>.pgm and
// images/diff_<name>.pgm, where the difference is 32 times brighter than real.
// Fails if the chosen widths miss the goal: no overflow, nothing inside a
// surface off by more than 1, and at least 99% of pixels within 1.
//
// Build: gcc -Wall -Wextra src/widths.c src/fixed.c -o build/widths -lm

// Pull in the float renderer itself, so this compares with the real reference.
#define main float_main
#include "main.c"
#undef main

#include "fixed.h"

// name, dir, pos, a, h, c, t, normal, inv_radius, gray, bright
static const formats options[] = {
    {"12", {2, 10}, {4,  8}, {2, 10}, {4,  8}, {8, 11}, {4,  8}, {2, 10}, {3,  9}, {2, 10}, {9, 10}},
    {"14", {2, 12}, {4, 10}, {2, 12}, {4, 10}, {8, 13}, {4, 10}, {2, 12}, {3, 11}, {2, 12}, {9, 12}},
    {"16", {2, 14}, {4, 12}, {2, 14}, {4, 12}, {8, 15}, {4, 12}, {2, 14}, {3, 13}, {2, 14}, {9, 14}},
    CHOSEN_FORMATS,
    // Same inputs, but with more bits inside the sphere test.
    {"18_wide_h", {2, 16}, {4, 14}, {2, 18}, {4, 21}, {8, 17}, {4, 14}, {2, 16}, {3, 15}, {2, 16}, {9, 16}},
    {"25", {2, 16}, {4, 21}, {2, 18}, {4, 21}, {8, 21}, {4, 21}, {2, 16}, {3, 15}, {2, 16}, {9, 16}},
    {"25_all", {2, 23}, {4, 21}, {2, 23}, {4, 21}, {8, 24}, {4, 21}, {2, 23}, {3, 22}, {2, 16}, {9, 16}},
};
#define NUM_OPTIONS ((int)(sizeof(options) / sizeof(options[0])))

typedef struct {
    int surface;
    bool blocked;
} pixel_kind;

static uint8_t float_image[HEIGHT][WIDTH];
static pixel_kind float_kind[HEIGHT][WIDTH];
static bool edge[HEIGHT][WIDTH];

static bool same_kind(pixel_kind u, pixel_kind v) {
    return u.surface == v.surface && u.blocked == v.blocked;
}

// Render the float image, and mark each pixel that touches a pixel showing a
// different surface or a different side of a shadow border.
static void make_reference(void) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            ray r = camera_ray(x, y);
            float t;
            pixel_kind k = {closest_hit(r, &t), false};
            if (k.surface >= 0) {
                vec3 p = point_at(r, t);
                k.blocked = dot(surface_normal(p, k.surface), light) > 0.0f &&
                            in_shadow(p, k.surface);
            }
            float_kind[y][x] = k;
            float_image[y][x] = trace(r);
        }
    }
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            for (int j = y - 1; j <= y + 1; j++) {
                for (int i = x - 1; i <= x + 1; i++) {
                    if (i >= 0 && i < WIDTH && j >= 0 && j < HEIGHT &&
                        !same_kind(float_kind[y][x], float_kind[j][i])) {
                        edge[y][x] = true;
                    }
                }
            }
        }
    }
}

static void save(const char *kind, const char *name) {
    char path[128];
    snprintf(path, sizeof(path), "images/%s_%s.pgm", kind, name);
    if (write_pgm(path) != 0) {
        exit(EXIT_FAILURE);
    }
}

// Returns whether the option meets the goal.
static bool try_option(const formats *f) {
    static uint8_t difference[HEIGHT][WIDTH];
    int any = 0, over_1 = 0, edge_over_1 = 0, inside_over_1 = 0;
    int largest = 0, inside_largest = 0, inside_wrong_kind = 0;

    fixed_init(f);
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            pixel_result r = fixed_trace(x, y);
            image[y][x] = r.brightness;
            int d = abs(r.brightness - float_image[y][x]);
            difference[y][x] = (uint8_t)(d * 32 > 255 ? 255 : d * 32);
            any += d > 0;
            over_1 += d > 1;
            if (d > largest) largest = d;
            if (edge[y][x]) {
                edge_over_1 += d > 1;
            } else {
                inside_over_1 += d > 1;
                if (d > inside_largest) inside_largest = d;
                inside_wrong_kind += !same_kind(
                    (pixel_kind){r.surface, r.blocked}, float_kind[y][x]);
            }
        }
    }
    save("fixed", f->name);
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            image[y][x] = difference[y][x];
        }
    }
    save("diff", f->name);

    printf("%-10s %5d %7d %8.3f%% %8d %6d %7d %8d %6d %9ld %5d\n", f->name, any,
           over_1, 100.0 * (WIDTH * HEIGHT - over_1) / (WIDTH * HEIGHT),
           largest, edge_over_1, inside_over_1, inside_largest,
           inside_wrong_kind, fixed_overflows(), fixed_sphere_test_dsps(f));
    fixed_print_overflows(stdout);
    return fixed_overflows() == 0 && inside_over_1 == 0 &&
           inside_wrong_kind == 0 && over_1 * 100 <= WIDTH * HEIGHT;
}

int main(void) {
    make_reference();
    printf("Edge pixels touch a different surface or a shadow border. Inside is"
           " the rest.\nWrong = inside pixels with the wrong surface or shadow."
           "\n\n%-10s %5s %7s %9s %8s %6s %7s %8s %6s %9s %5s\n%-10s %5s %7s"
           " %9s %8s %6s %7s %8s %6s %9s %5s\n",
           "", "off", "off", "within", "largest", "edge", "inside", "inside",
           "inside", "", "DSPs/",
           "option", "by 1+", "by 2+", "1", "diff", "by 2+", "by 2+",
           "largest", "wrong", "overflows", "test");
    for (int i = 0; i < NUM_OPTIONS; i++) {
        try_option(&options[i]);
    }
    for (int i = 0; i < NUM_OPTIONS; i++) {
        printf("\n%s\n", options[i].name);
        fixed_print_dsps(&options[i]);
    }

    const formats chosen = CHOSEN_FORMATS;
    printf("\nChosen widths:\n");
    bool pass = try_option(&chosen);
    printf("%s\n", pass ? "PASS: meets the goal" : "FAIL: misses the goal");
    return pass ? EXIT_SUCCESS : EXIT_FAILURE;
}
