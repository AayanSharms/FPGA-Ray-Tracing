# FPGA Ray Tracer

A ray tracer in SystemVerilog that runs on an FPGA and shows a 3D scene over HDMI. The end goal is to compare its speed and energy efficiency to the same renderer in C on a Mac.

## Hardware and tools

- Board: RealDigital Boolean Board (Spartan-7 XC7S50, 120 DSPs, 75 36Kb BRAMs, HDMI, no DDR3)
- Tools: Vivado, VCS, SystemVerilog, C, Python
- Repo: https://github.com/AayanSharms/FPGA-Ray-Tracing

## Folders

- `src/`: C code
  - `main.c`: float renderer, the reference
  - `ranges.c`: measures number ranges
  - `fixed.c`, `fixed.h`: fixed-point renderer
  - `widths.c`: compares fixed-point widths with the float image
  - `make_vectors.c`, `check_vectors.c`, `vectors.h`: write and check the test data
- `testdata/`: sphere test vectors for the Phase 3 testbench (format in `testdata/README.md`)
- `images/`: rendered output (`.pgm` files are not committed)
- `build/`: compiled programs (not committed)
- `scratch/`: throwaway experiments (not committed)

Run everything from the project root, since the renderer saves to `images/` relative to where it's run.

## First version

- 400x300 image stored in block RAM, doubled to fill an 800x600 HDMI output (40 MHz pixel clock)
- A few spheres, one light, hard shadows
- Grayscale first: one 8-bit brightness value per pixel (0 to 255). Color comes later.

## Plan

This is the suggested plan. Update it as decisions change.

1. **C renderer:** float version first, then fixed point. Done when both images look the same.
2. **Frame buffer:** show a stored image from block RAM. Done when a C-rendered image fills the screen.
3. **Sphere-test pipeline:** one ray and one sphere in, hit and distance out. Done when simulation matches C on thousands of rays.
4. **Full renderer:** pixel loop, nearest hit, shading, shadows. Done when the board's image matches C and timing passes.
5. **Benchmark:** same scene, resolution and math on both sides. Done when there is a repeatable table of speed and energy results.

### Phase 1 steps

Do these one at a time. Don't jump ahead.

- [x] **1.1 Image output:** save a 400x300 grayscale gradient as `images/image.pgm`. Done when it opens on the Mac, black on the left and white on the right.
- [x] **1.2 Camera rays:** work out a ray direction for each pixel, then turn the ray into a brightness. Done when the printed corner rays are right, the center test is bright in the middle, and the sky fades from dark at the top to light at the bottom.
- [x] **1.3 One sphere:** test each ray against a sphere. Done when a flat, round circle shows up.
- [x] **1.4 Shading:** find the hit point and surface normal, then set brightness from the light. Done when the circle looks like a ball.
- [x] **1.5a Closest hit:** several spheres, keeping the nearest one each ray hits. Done when spheres overlap correctly.
- [x] **1.5b Shadows:** a second ray from each hit point toward the light. Done when spheres cast hard shadows.
- [x] **1.6a Flat floor:** replace the floor sphere with a plane, still in float. Done when the floor is flat and still catches shadows.
- [x] **1.6b Number ranges:** measure the smallest and largest value of each step of the math. Done when I know how many integer bits each one needs.
- [x] **1.6c Fixed-point renderer:** redo the math with integers and compare bit widths. Done when it matches the float image and I can defend the widths.
- [x] **1.7 Test data:** save thousands of rays with their correct answers for the Phase 3 testbench.

### How the renderer works

For each pixel, shoot a ray from the camera through that pixel and keep the closest surface it hits.

- No hit: store the background gray.
- Hit, but a second ray toward the light is blocked: store a dark gray.
- Hit and lit: store a brightness based on how directly the surface faces the light.

There is no sphere until 1.3 and no light until 1.4. Before that, brightness is just a rule we picked, not lighting.

### Camera and rays

- Camera at (0, 0, 0). +x is right, +y is up, +z is forward.
- The image window is at z = 1, and each pixel is 1/256 wide and tall. A power of two makes the divide a shift in hardware.
- Ray direction for pixel (x, y): `dx = (x - 199.5) / 256`, `dy = (149.5 - y) / 256`, `dz = 1`. `dy` is flipped because y = 0 is the top row.
- Directions are not normalized, which avoids a square root and a divide.
- Corner rays should be about (±0.779, ±0.584, 1).
- Background: a flat gray of 128 for every ray that misses. (Step 1.2 used a vertical sky gradient, since replaced.)

### Sphere test

- Scene: three spheres and a flat floor, tested in this order. Gray is the surface's own gray level, from 0 to 1.

  | Sphere | Center | Radius | Gray |
  |---|---|---|---|
  | Middle | (0, 0, 3) | 1 | 1.0 |
  | Left | (-1.6, -0.3, 4) | 0.7 | 0.6 |
  | Right | (1.0, -0.5, 2.2) | 0.5 | 0.8 |

- Floor: a plane at y = -1 with gray 0.5 and normal (0, 1, 0). All three spheres touch it. A camera ray hits it only if `d.y < 0`, at `t = -1 / d.y`.
- Why the floor isn't a sphere: it used to be one with radius 100, and that needed about 7 extra bits in `h*h` for camera rays (a maximum of about 3842 instead of 29).
- The catch: floor points near the horizon are up to 512 away, which makes shadow rays worse. The cap under Number ranges fixes that.
- Closest hit: test the ray against every sphere and the floor, and keep the one with the smallest `t > 0`. If none hit, it's a miss and the pixel is the background gray. Every `t` uses the same `d`, so comparing `t` is the same as comparing distance.
- A point on the ray is `origin + t * d`. It's on the sphere when its distance from the center equals the radius, which gives `a*t*t - 2*h*t + c = 0`:
  - `oc = center - origin`
  - `a = dot(d, d)`, `h = dot(d, oc)`, `c = dot(oc, oc) - radius*radius`
  - `disc = h*h - a*c`. If `disc < 0`, it's a miss.
  - `t = (h - sqrt(disc)) / a`, the nearer crossing. Only count it as a hit if `t > 0`.
- `d` is not normalized, so `a` is not 1 and `t` is not the distance. The distance is `t * sqrt(a)`.

### Shading

- One directional light. The direction toward it is (1/3, 2/3, -2/3): right, up, and back toward the camera. Its length is already 1.
- Hit point: `P = origin + t * d`
- Surface normal: `n = (P - center) / radius` on a sphere, or (0, 1, 0) on the floor. Both have length 1.
- Brightness: `(30 + 225 * max(0, dot(n, light))) * gray`, rounded to the nearest whole number once, at the end. Surfaces facing away from the light get `30 * gray`.

### Shadows

- If `dot(n, light) > 0`, trace a shadow ray from `P` in the light direction. If it hits any other sphere with `t > 0`, the light is blocked and the brightness is `30 * gray`.
- If `dot(n, light) <= 0`, the brightness is already `30 * gray`, so there's no shadow ray.
- Any hit is enough, so stop at the first one. There's no need to find the closest.
- Floor points can be shadowed by any sphere. The floor never blocks light, so shadow rays don't test it.
- Skip the sphere that `P` is on. A sphere can't block its own lit side, and skipping it means rounding error in `P` can't make a surface shadow itself. No small offset is needed.

### Number ranges

Measured by `src/ranges.c` over the full image, testing every ray against every sphere. Shadow rays are measured with the floor cap below. Bits are the integer bits needed for both kinds of ray, including the sign bit.

| Value | Camera rays | Shadow rays | Bits |
|---|---|---|---|
| direction | -0.78 to 1 | -0.67 to 0.67 | 2 |
| oc | -1.6 to 4 | -7.74 to 7.14 | 4 |
| a | 1 to 1.95 | 1 | 2 |
| h | 1.13 to 5.42 | -2.43 to 6.50 | 4 |
| c | 5.84 to 18.16 | 0 to 83.19 | 8 |
| h*h | 1.27 to 29.40 | 0 to 42.22 | 7 |
| a*c | 5.84 to 35.38 | 0 to 83.19 | 8 |
| disc, all rays | -28.74 to 1 | -74.69 to 0.80 | 8 |
| disc, when it's >= 0 | 0 to 1 | 0 to 0.80 | 2 |
| sqrt(disc) | 0 to 1 | 0 to 0.89 | 2 |
| h - sqrt(disc) | 2 to 4.97 | -2.50 to 1.78 | 4 |
| t, sphere hits | 1.7 to 4.14 | 0 to 1.78 | 4 |
| t, floor hits | 1.71 to 512, or below 8 with the cap | none | 4 |
| hit point | -6.14 to 7.88 with the cap | same | 4 |
| normal | -1 to 1 | none | 2 |
| dot(n, light) | -0.63 to 1 | none | 2 |

- Some values that only just reach 1 could squeeze into 1 bit. They get 2 so that rounding up to 1.0 can't overflow.
- Floor cap: floor points with `t >= 8` skip the shadow ray and count as lit. Without it, hit points need 11 bits, `h` needs 10, and `c` needs 20.
- Why 8 is safe: the farthest floor point in shadow that the camera sees is at t = 4.88. Counting shadow hidden behind spheres, the farthest edge is t = 5.69.
- Why 8 is cheap: `t >= 8` is the same as `d.y >= -1/8`, so it's one comparison with no divide.
- If the scene or light changes, rerun `src/ranges.c` and recheck the cap.

### Fixed-point formats

`src/main.c` is the float reference and `src/fixed.c` is the fixed-point version. `src/widths.c` compares them at several widths. Everything is signed. A format of 2.16 means 2 integer bits, including the sign, and 16 fraction bits.

| Value | Format | Total bits |
|---|---|---|
| direction, `a`, normal, dot(n, light), gray | 2.16 | 18 |
| hit point, center, `oc`, `h`, `t` | 4.14 | 18 |
| 1 / radius | 3.15 | 18 |
| `c`, radius squared | 8.17 | 25 |
| brightness before the gray level | 9.16 | 25 |
| `h*h`, `a*c`, disc | 8.28 | 36 |
| sqrt input, once disc >= 0 | 2.28 | 30 |
| sqrt output | 2.14 | 16 |

Why these widths:

- The integer bits come from the number ranges above.
- The FPGA's DSP blocks multiply 25 x 18 bits signed. These widths fill a DSP without spilling into a second one, so a sphere test is 11 multiplies and about 11 DSPs.
- The difference from float is more than 1 at 3 of 120,000 pixels, all on outlines or shadow borders. The rest are within 1, and nothing overflows.

| Option | Pixels off by more than 1 | DSPs per sphere test | Why not |
|---|---|---|---|
| 12-bit | 5206 | 11 | overflows, and visible errors inside surfaces |
| 14-bit | 176 | 11 | 16 of them are inside surfaces |
| 16-bit | 41 | 11 | same DSPs as 18-bit, with more wrong edge pixels |
| **18-bit (chosen)** | **3** | **11** | |
| 25-bit | 0 | 16 | 5 more DSPs per test to fix 3 pixels |

How the math is done:

- Add up dot products at full precision, then round once. Rounding adds half of the last kept bit and shifts.
- Square root and divide make one result bit per step, using shifts, compares, and subtracts. They take 15 and 17 steps, and both round down.
- If `h - sqrt(disc) <= 0`, the sphere is behind the origin. That's a miss, with no divide.
- A hit closer than 1/16384 gives `t = 0` with hit still set.

### Output

After all 120,000 pixels, write the image to a file. On the FPGA, the image array becomes the block RAM frame buffer.

Suggested simplifications, not final: three spheres and a flat floor, fixed camera, directional light, one shared sphere-test unit, everything at 40 MHz to start.

## Status

- Phase 1 (C renderer) is done, as of Dec 15, 2026. Phase 2 (frame buffer) is next and hasn't been started.
- Update this section and the checkboxes when I confirm a step works.
- Bit widths and number formats: chosen on Dec 15, 2026. See Fixed-point formats.

## How to work with me

- I know SystemVerilog, FSMs, FSM + datapath design, testbenches, 800x600 HDMI video, and C from CMU's 18-240. Don't re-explain those.
- New to me: ray tracing, fractional fixed point, DSP blocks, hardware divide and square root, deep pipelines, block RAM frame buffers, and timing closure. Explain these as they come up.
- I need to be able to explain this design in interviews. For big choices like bit widths, pipeline stages, and the number of sphere-test units, give me two or three options with the costs and let me pick.
- Work in plain C, not C++. From the project root, build with `gcc -Wall -Wextra src/main.c -o build/raytracer -lm` and run with `./build/raytracer`.
- Keep explanations clear, direct, and conversational.

## Checks

- Expected values in hardware testbenches must come from the C renderer, not be made up in the testbench.
- Watch DSP and BRAM use. One wide multiply can take several DSPs, and block RAM is about 2.7 Mb total. A 400x300 frame is about 0.96 Mb in 8-bit grayscale or 1.44 Mb in 12-bit color, so two grayscale frames should fit but two color frames won't.
- My 18-240 lab code was team work. Flag it before any of it goes into a public repo.
