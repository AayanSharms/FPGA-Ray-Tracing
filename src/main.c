#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define WIDTH  400
#define HEIGHT 300

// Brightness of a pixel whose ray hits nothing.
#define BACKGROUND 128

// One brightness byte per pixel, row by row from the top-left corner.
// On the FPGA, this array becomes the block RAM frame buffer.
static uint8_t image[HEIGHT][WIDTH];

typedef struct {
    float x, y, z;
} vec3;

typedef struct {
    vec3 origin;
    vec3 direction;
} ray;

typedef struct {
    vec3 center;
    float radius;
    float gray;  // 0 is black, 1 is full brightness
} sphere;

#define NUM_SPHERES 3

static const sphere scene[NUM_SPHERES] = {
    {{ 0.0f,  0.0f, 3.0f}, 1.0f, 1.0f},
    {{-1.6f, -0.3f, 4.0f}, 0.7f, 0.6f},
    {{ 1.0f, -0.5f, 2.2f}, 0.5f, 0.8f},
};

// The floor is a flat plane facing straight up.
static const float floor_y = -1.0f;
static const float floor_gray = 0.5f;
static const vec3 floor_normal = {0.0f, 1.0f, 0.0f};

// A surface is a sphere's index in the scene, or FLOOR.
#define FLOOR        NUM_SPHERES
#define NUM_SURFACES (NUM_SPHERES + 1)

// Names for printing, in surface order.
static const char *const surface_names[NUM_SURFACES] = {
    "middle", "left", "right", "floor",
};

// Direction toward the light, with length 1. The light is so far away that
// this is the same everywhere in the scene.
static const vec3 light = {1.0f / 3.0f, 2.0f / 3.0f, -2.0f / 3.0f};

static vec3 add(vec3 u, vec3 v) {
    return (vec3){u.x + v.x, u.y + v.y, u.z + v.z};
}

static vec3 subtract(vec3 u, vec3 v) {
    return (vec3){u.x - v.x, u.y - v.y, u.z - v.z};
}

static vec3 scale(vec3 v, float k) {
    return (vec3){v.x * k, v.y * k, v.z * k};
}

static float dot(vec3 u, vec3 v) {
    return u.x * v.x + u.y * v.y + u.z * v.z;
}

// Ray from the camera at (0, 0, 0) through the center of pixel (x, y).
// The image window is at z = 1 and each pixel is 1/256 wide and tall.
// The direction is not normalized.
static ray camera_ray(int x, int y) {
    ray r;
    r.origin = (vec3){0.0f, 0.0f, 0.0f};
    r.direction.x = ((float)x - 199.5f) / 256.0f;
    r.direction.y = (149.5f - (float)y) / 256.0f;  // flipped: y = 0 is the top
    r.direction.z = 1.0f;
    return r;
}

// Round to the nearest whole number. Only valid for values from 0 to 255.
static uint8_t round_brightness(float value) {
    return (uint8_t)(value + 0.5f);
}

// Points on the ray are origin + t * direction. Setting the distance from the
// sphere's center equal to the radius gives a*t*t - 2*h*t + c = 0.
// Returns whether the ray hits the sphere. On a hit, sets *t to the nearer
// crossing. On a miss, *t is left alone.
static bool hit_sphere(ray r, sphere s, float *t) {
    vec3 oc = subtract(s.center, r.origin);
    float a = dot(r.direction, r.direction);
    float h = dot(r.direction, oc);
    float c = dot(oc, oc) - s.radius * s.radius;
    float disc = h * h - a * c;
    if (disc < 0.0f) {
        return false;
    }

    float near_t = (h - sqrtf(disc)) / a;
    if (near_t <= 0.0f) {
        return false;  // not in front of the ray's origin
    }
    *t = near_t;
    return true;
}

// Returns whether a camera ray hits the floor, and sets *t if it does. The
// camera is at y = 0, so the ray reaches the floor where t * direction.y is
// floor_y. Rays that are level or pointing up never get there.
static bool hit_floor(ray r, float *t) {
    if (r.direction.y >= 0.0f) {
        return false;
    }
    *t = floor_y / r.direction.y;
    return true;
}

// Tests a camera ray against every surface and keeps the smallest t. Returns
// that surface and sets *t, or returns -1 on a miss.
static int closest_hit(ray r, float *t) {
    int closest = -1;
    for (int i = 0; i < NUM_SURFACES; i++) {
        float new_t;
        bool hit = (i == FLOOR) ? hit_floor(r, &new_t)
                                : hit_sphere(r, scene[i], &new_t);
        if (hit && (closest < 0 || new_t < *t)) {
            closest = i;
            *t = new_t;
        }
    }
    return closest;
}

// Whether a sphere blocks the light from reaching point p on the given surface.
// Any hit will do, so this stops at the first one. A sphere can't block its own
// lit side, so it's skipped. That saves a test and means rounding error in p
// can never make a surface shadow itself. The floor is never tested, because
// the light is above it and everything else is too.
static bool in_shadow(vec3 p, int surface) {
    ray to_light = {p, light};
    for (int i = 0; i < NUM_SPHERES; i++) {
        float t;  // how far away the blocker is doesn't matter
        if (i != surface && hit_sphere(to_light, scene[i], &t)) {
            return true;
        }
    }
    return false;
}

static vec3 point_at(ray r, float t) {
    return add(r.origin, scale(r.direction, t));
}

// Outward direction, with length 1, at point p on the given surface.
static vec3 surface_normal(vec3 p, int surface) {
    if (surface == FLOOR) {
        return floor_normal;
    }
    sphere s = scene[surface];
    return scale(subtract(p, s.center), 1.0f / s.radius);
}

static float surface_gray(int surface) {
    return (surface == FLOOR) ? floor_gray : scene[surface].gray;
}

// Brightness seen along a ray: the closest surface, or the background on a miss.
// Before the gray level scales it, a surface is 30 with no direct light, up to
// 255 facing straight at the light.
static uint8_t trace(ray r) {
    float t;
    int i = closest_hit(r, &t);
    if (i < 0) {
        return BACKGROUND;
    }

    vec3 p = point_at(r, t);
    float facing = dot(surface_normal(p, i), light);
    // The shadow ray is only traced when the surface faces the light.
    if (facing <= 0.0f || in_shadow(p, i)) {
        facing = 0.0f;
    }
    return round_brightness((30.0f + 225.0f * facing) * surface_gray(i));
}

static void render(void) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            image[y][x] = trace(camera_ray(x, y));
        }
    }
}

static void print_pixel(int x, int y) {
    ray r = camera_ray(x, y);
    float t;
    int i = closest_hit(r, &t);
    if (i < 0) {
        printf("pixel (%d, %d): background, brightness = %d\n", x, y, trace(r));
        return;
    }

    vec3 p = point_at(r, t);
    const char *state = "lit";
    if (dot(surface_normal(p, i), light) <= 0.0f) {
        state = "faces away from the light";
    } else if (in_shadow(p, i)) {
        state = "in shadow";
    }
    printf("pixel (%d, %d): %s, t = %.6f, %s, brightness = %d\n",
           x, y, surface_names[i], t, state, trace(r));
}

// Print how many pixels show each surface and the background, and how many on
// each surface face the light but are blocked.
static void print_counts(void) {
    int shown[NUM_SURFACES] = {0};
    int blocked[NUM_SURFACES] = {0};
    int background = 0;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            ray r = camera_ray(x, y);
            float t;
            int i = closest_hit(r, &t);
            if (i < 0) {
                background++;
                continue;
            }
            shown[i]++;
            vec3 p = point_at(r, t);
            if (dot(surface_normal(p, i), light) > 0.0f && in_shadow(p, i)) {
                blocked[i]++;
            }
        }
    }

    for (int i = 0; i < NUM_SURFACES; i++) {
        printf("%s: %d pixels, %d face the light but are blocked\n",
               surface_names[i], shown[i], blocked[i]);
    }
    printf("background: %d pixels\n", background);
}

// Save the image as a binary PGM (P5) file. Returns 0 on success, -1 on error.
static int write_pgm(const char *path) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        perror(path);
        return -1;
    }

    if (fprintf(file, "P5\n%d %d\n255\n", WIDTH, HEIGHT) < 0 ||
        fwrite(image, 1, sizeof(image), file) != sizeof(image)) {
        perror(path);
        fclose(file);
        return -1;
    }

    // Buffered data may only reach the disk here, so this can fail too.
    if (fclose(file) != 0) {
        perror(path);
        return -1;
    }
    return 0;
}

int main(void) {
    print_pixel(200, 150);
    print_pixel(110, 165);
    print_pixel(150, 230);
    print_pixel(200, 280);
    print_pixel(20, 160);
    print_counts();

    render();
    if (write_pgm("images/image.pgm") != 0) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
