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

#define NUM_SPHERES 4

static const sphere scene[NUM_SPHERES] = {
    {{ 0.0f,    0.0f, 3.0f},   1.0f, 1.0f},
    {{-1.6f,   -0.3f, 4.0f},   0.7f, 0.6f},
    {{ 1.0f,   -0.5f, 2.2f},   0.5f, 0.8f},
    {{ 0.0f, -101.0f, 3.0f}, 100.0f, 0.5f},
};

// Names for printing, in the same order as the scene.
static const char *const sphere_names[NUM_SPHERES] = {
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

// Tests the ray against every sphere and keeps the smallest t. Returns that
// sphere's index in the scene and sets *t, or returns -1 on a miss.
static int closest_hit(ray r, float *t) {
    int closest = -1;
    for (int i = 0; i < NUM_SPHERES; i++) {
        float sphere_t;
        if (hit_sphere(r, scene[i], &sphere_t) &&
            (closest < 0 || sphere_t < *t)) {
            closest = i;
            *t = sphere_t;
        }
    }
    return closest;
}

// Outward direction, with length 1, at the point the ray hits at t.
static vec3 surface_normal(ray r, sphere s, float t) {
    vec3 hit_point = add(r.origin, scale(r.direction, t));
    return scale(subtract(hit_point, s.center), 1.0f / s.radius);
}

// Brightness of a surface with normal n. Before the gray level scales it, this
// is 30 facing away from the light, up to 255 facing straight at it.
static uint8_t shade(vec3 n, float gray) {
    float facing = dot(n, light);
    if (facing < 0.0f) {
        facing = 0.0f;
    }
    return round_brightness((30.0f + 225.0f * facing) * gray);
}

// Brightness seen along a ray: the closest sphere, or the background on a miss.
static uint8_t trace(ray r) {
    float t;
    int i = closest_hit(r, &t);
    if (i < 0) {
        return BACKGROUND;
    }
    return shade(surface_normal(r, scene[i], t), scene[i].gray);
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
    printf("pixel (%d, %d): %s, t = %.6f, brightness = %d\n",
           x, y, sphere_names[i], t, trace(r));
}

// Print how many pixels show each sphere and the background.
static void print_pixel_counts(void) {
    int counts[NUM_SPHERES] = {0};
    int background = 0;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            float t;
            int i = closest_hit(camera_ray(x, y), &t);
            if (i < 0) {
                background++;
            } else {
                counts[i]++;
            }
        }
    }

    for (int i = 0; i < NUM_SPHERES; i++) {
        printf("%s: %d pixels\n", sphere_names[i], counts[i]);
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
    print_pixel(280, 180);
    print_pixel(200, 280);
    print_pixel_counts();

    render();
    if (write_pgm("images/image.pgm") != 0) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
