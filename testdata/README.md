# Sphere test vectors

`sphere_test.hex` has 15,000 test cases for one ray-sphere test: a ray and a sphere in, hit and `t` out. The expected values come from `fixed_sphere_test` in `src/fixed.c`, so hardware should match them bit for bit.

Each line is one case, written as 52 hex digits (208 bits). It loads with `$readmemh` into 15,000 words of 208 bits. The file has no comments or header, so line 1 is word 0.

## Bit layout

| Bits | Width | Field | Format |
|---|---|---|---|
| 207:206 | 2 | always 0 | |
| 205:188 | 18 | origin x | 4.14 |
| 187:170 | 18 | origin y | 4.14 |
| 169:152 | 18 | origin z | 4.14 |
| 151:134 | 18 | direction x | 2.16 |
| 133:116 | 18 | direction y | 2.16 |
| 115:98 | 18 | direction z | 2.16 |
| 97:80 | 18 | center x | 4.14 |
| 79:62 | 18 | center y | 4.14 |
| 61:44 | 18 | center z | 4.14 |
| 43:19 | 25 | radius squared | 8.17 |
| 18 | 1 | expected hit | 1 = hit |
| 17:0 | 18 | expected `t` | 4.14 |

Every field except hit is signed two's complement. A format of 4.14 means 4 integer bits, including the sign, and 14 fraction bits, so the real value is the integer divided by 2^14.

On a miss, `t` is 0. `t` only means something when hit is 1.

## What's in the file

| Lines | Cases | Hits | Kind |
|---|---|---|---|
| 1 to 3000 | 3000 | 379 | camera rays the renderer really traced |
| 3001 to 6000 | 3000 | 159 | shadow rays the renderer really traced |
| 6001 to 8000 | 2000 | 0 | clear misses: still a miss with the radius squared doubled |
| 8001 to 10000 | 2000 | 1000 | near-tangent pairs: a hit, then a miss whose direction differs by at most 1 in the last bit |
| 10001 to 11000 | 1000 | 0 | sphere behind the origin |
| 11001 to 11500 | 500 | 0 | origin inside the sphere |
| 11501 to 15000 | 3500 | 648 | random rays, about half of them aimed near the sphere |

Inputs that would overflow a value inside the sphere test are left out. Nothing in this file says what the hardware should do on overflow.

## Matching the rounding

- `a`, `h`, and `dot(oc, oc)` are each added up at full precision, then rounded once to 2.16, 4.14, and 8.17. Rounding adds half of the last kept bit, then shifts right (arithmetic shift). `c` is the rounded `dot(oc, oc)` minus radius squared.
- `h*h` is exact, with 28 fraction bits. `a*c` has 33, and is rounded to 28 the same way before the subtract.
- Square root rounds down to 14 fraction bits. Divide rounds down to 14 fraction bits.
- It's a miss if `disc < 0` or `h - sqrt(disc) <= 0`.

Near-tangent cases depend on these rules. Many of them have a different hit or miss from exact math, because the ray is within rounding error of the sphere's outline. They check that hardware rounds the same way, not which answer is mathematically right.

## Making and checking the file

From the project root:

```
gcc -Wall -Wextra src/make_vectors.c src/fixed.c -o build/make_vectors -lm
./build/make_vectors

gcc -Wall -Wextra src/check_vectors.c src/fixed.c -o build/check_vectors -lm
./build/check_vectors
```

The random seed is fixed, so the file is the same every time. The checker reads it back, reruns every case, and prints PASS if they all match. Make the file again whenever the math or widths in `src/fixed.c` change.
