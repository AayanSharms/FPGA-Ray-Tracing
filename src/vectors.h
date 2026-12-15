// The layout of one line of testdata/sphere_test.hex, shared by the program
// that writes it and the one that checks it. See testdata/README.md.
#ifndef VECTORS_H
#define VECTORS_H

#include "fixed.h"

#define VECTOR_PATH   "testdata/sphere_test.hex"
#define VECTOR_BITS   208
#define VECTOR_DIGITS (VECTOR_BITS / 4)
#define NUM_FIELDS    12

// Field widths, from the top bit down. Two zero bits come first.
static const int field_bits[NUM_FIELDS] = {
    18, 18, 18,  // origin x, y, z
    18, 18, 18,  // direction x, y, z
    18, 18, 18,  // center x, y, z
    25,          // radius squared
    1,           // expected hit
    18,          // expected t
};

#endif
