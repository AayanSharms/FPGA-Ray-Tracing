#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define WIDTH  400
#define HEIGHT 300

// One brightness byte per pixel, row by row from the top-left corner.
// On the FPGA, this array becomes the block RAM frame buffer.
static uint8_t image[HEIGHT][WIDTH];

// Pick the brightness of every pixel. For now this is a left-to-right
// gradient. Ray tracing will replace it later.
static void render(void) {
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            // Divide by WIDTH - 1 so the last column is exactly 255.
            image[y][x] = (uint8_t)(x * 255 / (WIDTH - 1));
        }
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
    render();

    if (write_pgm("images/image.pgm") != 0) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
