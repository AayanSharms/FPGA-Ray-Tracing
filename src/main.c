#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define WIDTH  400
#define HEIGHT 300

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
} sphere;

// The values worked out along the way in the ray-sphere test.
typedef struct {
    float a, h, c, disc;
} sphere_terms;

static const sphere scene_sphere = {{0.0f, 0.0f, 3.0f}, 1.0f};

static vec3 subtract(vec3 u, vec3 v) {
    return (vec3){u.x - v.x, u.y - v.y, u.z - v.z};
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

// Background: fades evenly from 80 at the top row to 230 at the bottom row.
static uint8_t sky(ray r) {
    const float top = 149.5f / 256.0f;  // direction.y at the top row
    float t = (top - r.direction.y) / (2.0f * top);  // 0 at top, 1 at bottom
    return round_brightness(80.0f + 150.0f * t);
}

// Points on the ray are origin + t * direction. Setting the distance from the
// sphere's center equal to the radius gives a*t*t - 2*h*t + c = 0.
static sphere_terms get_sphere_terms(ray r, sphere s) {
    vec3 oc = subtract(s.center, r.origin);
    sphere_terms k;
    k.a = dot(r.direction, r.direction);
    k.h = dot(r.direction, oc);
    k.c = dot(oc, oc) - s.radius * s.radius;
    k.disc = k.h * k.h - k.a * k.c;
    return k;
}

// Returns whether the ray hits the sphere. On a hit, sets *t to the nearer
// crossing. On a miss, *t is left alone.
static bool hit_sphere(ray r, sphere s, float *t) {
    sphere_terms k = get_sphere_terms(r, s);
    if (k.disc < 0.0f) {
        return false;
    }

    float near_t = (k.h - sqrtf(k.disc)) / k.a;
    if (near_t <= 0.0f) {
        return false;  // not in front of the ray's origin
    }
    *t = near_t;
    return true;
}

// Brightness seen along a ray: flat white on the sphere, sky everywhere else.
static uint8_t trace(ray r) {
    float t;
    if (hit_sphere(r, scene_sphere, &t)) {
        return 255;
    }
    return sky(r);
}

static void render(void) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            image[y][x] = trace(camera_ray(x, y));
        }
    }
}

static void print_sphere_test(int x, int y) {
    ray r = camera_ray(x, y);
    sphere_terms k = get_sphere_terms(r, scene_sphere);
    printf("pixel (%d, %d): a = %.6f, h = %.6f, c = %.6f, disc = %.6f, ",
           x, y, k.a, k.h, k.c, k.disc);

    float t;
    if (hit_sphere(r, scene_sphere, &t)) {
        printf("t = %.6f (hit)\n", t);
    } else {
        printf("no t (miss)\n");
    }
}

// Print how many pixels hit the sphere and the columns and rows they span.
static void print_hit_bounds(void) {
    int count = 0;
    int first_x = WIDTH, last_x = -1;
    int first_y = HEIGHT, last_y = -1;

    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            float t;
            if (!hit_sphere(camera_ray(x, y), scene_sphere, &t)) {
                continue;
            }
            count++;
            if (x < first_x) first_x = x;
            if (x > last_x) last_x = x;
            if (y < first_y) first_y = y;
            if (y > last_y) last_y = y;
        }
    }

    printf("hit pixels: %d\n", count);
    if (count > 0) {
        printf("columns %d to %d, rows %d to %d\n",
               first_x, last_x, first_y, last_y);
    }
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
    print_sphere_test(200, 150);
    print_sphere_test(0, 0);
    print_hit_bounds();

    render();
    if (write_pgm("images/image.pgm") != 0) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
