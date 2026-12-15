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

// Check only, not part of the renderer: bright in the middle, 80 at the
// corners. 0.9483 is dx*dx + dy*dy at a corner.
static uint8_t center_test(ray r) {
    float dx = r.direction.x;
    float dy = r.direction.y;
    return round_brightness(230.0f - 150.0f * (dx * dx + dy * dy) / 0.9483f);
}

// Background: fades evenly from 80 at the top row to 230 at the bottom row.
static uint8_t sky(ray r) {
    const float top = 149.5f / 256.0f;  // direction.y at the top row
    float t = (top - r.direction.y) / (2.0f * top);  // 0 at top, 1 at bottom
    return round_brightness(80.0f + 150.0f * t);
}

// Fill the image, using the given function to turn each ray into a brightness.
static void render(uint8_t (*brightness)(ray)) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            image[y][x] = brightness(camera_ray(x, y));
        }
    }
}

static void print_ray(int x, int y) {
    ray r = camera_ray(x, y);
    printf("pixel (%3d, %3d): origin (%g, %g, %g), direction (%9.6f, %9.6f, %g)\n",
           x, y, r.origin.x, r.origin.y, r.origin.z,
           r.direction.x, r.direction.y, r.direction.z);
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
    print_ray(0, 0);
    print_ray(WIDTH - 1, 0);
    print_ray(0, HEIGHT - 1);
    print_ray(WIDTH - 1, HEIGHT - 1);
    print_ray(200, 150);

    render(center_test);
    if (write_pgm("images/center_test.pgm") != 0) {
        return EXIT_FAILURE;
    }

    render(sky);
    if (write_pgm("images/image.pgm") != 0) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
