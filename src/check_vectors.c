// Reads testdata/sphere_test.hex back, reruns every case through the
// fixed-point sphere test, and checks that hit and t match the file.
//
// Build: gcc -Wall -Wextra src/check_vectors.c src/fixed.c -o build/check_vectors -lm

#include <stdlib.h>
#include <string.h>

#include "vectors.h"

#define MIN_CASES 10000

static int hex_value(char c) {
    const char *digits = "0123456789abcdef";
    const char *found = (c != '\0') ? strchr(digits, c) : NULL;
    return found != NULL ? (int)(found - digits) : -1;
}

// Split a line into its fields. Returns false if the line is malformed.
static bool parse(const char *line, int32_t fields[NUM_FIELDS]) {
    if (strlen(line) != VECTOR_DIGITS + 1 || line[VECTOR_DIGITS] != '\n') {
        return false;
    }
    for (int i = 0; i < VECTOR_DIGITS; i++) {
        if (hex_value(line[i]) < 0) {
            return false;
        }
    }
    if (hex_value(line[0]) >= 4) {
        return false;  // the top two bits are always 0
    }

    int position = 2;
    for (int i = 0; i < NUM_FIELDS; i++) {
        int32_t value = 0;
        for (int b = 0; b < field_bits[i]; b++, position++) {
            int bit = (hex_value(line[position / 4]) >> (3 - position % 4)) & 1;
            value = value * 2 + bit;
        }
        // Everything but the 1-bit hit flag is signed.
        int32_t sign = (int32_t)1 << (field_bits[i] - 1);
        if (field_bits[i] > 1 && value >= sign) {
            value -= 2 * sign;
        }
        fields[i] = value;
    }
    return true;
}

int main(void) {
    const formats chosen = CHOSEN_FORMATS;
    fixed_init(&chosen);
    FILE *file = fopen(VECTOR_PATH, "r");
    if (file == NULL) {
        perror(VECTOR_PATH);
        return EXIT_FAILURE;
    }

    char line[VECTOR_DIGITS + 16];
    int cases = 0, hits = 0, bad = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        cases++;
        int32_t v[NUM_FIELDS];
        if (!parse(line, v)) {
            printf("line %d: malformed\n", cases);
            bad++;
            continue;
        }
        fixed_clear_overflows();
        sphere_result r = fixed_sphere_test((fixed_vec3){v[0], v[1], v[2]},
                                            (fixed_vec3){v[3], v[4], v[5]},
                                            (fixed_vec3){v[6], v[7], v[8]}, v[9]);
        if (r.hit != v[10] || r.t != v[11] || fixed_overflows() > 0) {
            printf("line %d: file has hit %d, t %d; got hit %d, t %d, with %ld"
                   " overflows\n", cases, v[10], v[11], r.hit, r.t,
                   fixed_overflows());
            bad++;
        }
        hits += r.hit;
    }
    bool read_failed = ferror(file) != 0;
    fclose(file);

    printf("%d cases (%d hits, %d misses), %d bad\n", cases, hits, cases - hits,
           bad);
    bool pass = !read_failed && bad == 0 && cases >= MIN_CASES;
    printf("%s\n", pass ? "PASS" : "FAIL");
    return pass ? EXIT_SUCCESS : EXIT_FAILURE;
}
