# FPGA Ray Tracer

A ray tracer in SystemVerilog that runs on an FPGA and shows a 3D scene over HDMI. The end goal is to compare its speed and energy efficiency to the same renderer in C on a Mac.

## Hardware and tools

- Board: RealDigital Boolean Board (Spartan-7 XC7S50, 120 DSPs, 75 36Kb BRAMs, HDMI, no DDR3)
- Tools: Vivado, VCS, SystemVerilog, C, Python
- Repo: https://github.com/AayanSharms/FPGA-Ray-Tracing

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

- [ ] **1.1 Image output:** save a 400x300 grayscale gradient as `image.pgm`. Done when it opens on the Mac, black on the left and white on the right.
- [ ] **1.2 Camera rays:** work out a ray direction for each pixel and shade by direction. Done when there is a smooth gray sky fade.
- [ ] **1.3 One sphere:** test each ray against a sphere. Done when a flat, round circle shows up.
- [ ] **1.4 Shading:** find the hit point and surface normal, then set brightness from the light. Done when the circle looks like a ball.
- [ ] **1.5 Full scene:** several spheres, closest hit, and shadow rays. Done when spheres overlap correctly and cast hard shadows.
- [ ] **1.6 Fixed point:** redo the math with integers and compare bit widths. Done when it matches the float image and I can defend the widths.
- [ ] **1.7 Test data:** save thousands of rays with their correct answers for the Phase 3 testbench.

### How the renderer works

For each pixel, shoot a ray from the camera through that pixel and keep the closest sphere it hits.

- No hit: store the background gray.
- Hit, but a second ray toward the light is blocked: store a dark gray.
- Hit and lit: store a brightness based on how directly the surface faces the light.

After all 120,000 pixels, write the image to a file. On the FPGA, the image array becomes the block RAM frame buffer.

Suggested simplifications, not final: four spheres, fixed camera, directional light, one shared sphere-test unit, everything at 40 MHz to start.

## Status

- Phase 1, step 1.1 (image output) is next. No code yet as of Dec 15, 2026.
- Update this section and the checkboxes when I confirm a step works.
- Bit widths and number formats: not chosen yet. Settle these in C before writing the Phase 3 hardware.

## How to work with me

- I know SystemVerilog, FSMs, FSM + datapath design, testbenches, 800x600 HDMI video, and C from CMU's 18-240. Don't re-explain those.
- New to me: ray tracing, fractional fixed point, DSP blocks, hardware divide and square root, deep pipelines, block RAM frame buffers, and timing closure. Explain these as they come up.
- I need to be able to explain this design in interviews. For big choices like bit widths, pipeline stages, and the number of sphere-test units, give me two or three options with the costs and let me pick.
- Work in plain C, not C++. Build with `gcc main.c -o raytracer`.
- Keep explanations clear, direct, and conversational.

## Checks

- Expected values in hardware testbenches must come from the C renderer, not be made up in the testbench.
- Watch DSP and BRAM use. One wide multiply can take several DSPs, and block RAM is about 2.7 Mb total. A 400x300 frame is about 0.96 Mb in 8-bit grayscale or 1.44 Mb in 12-bit color, so two grayscale frames should fit but two color frames won't.
- My 18-240 lab code was team work. Flag it before any of it goes into a public repo.
