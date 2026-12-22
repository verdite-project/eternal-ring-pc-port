#version 450
#extension GL_GOOGLE_include_directive : require
// From Holyland (github.com/verdite-project/holyland), which has it from Verdite1.
// Timothy Lottes' CRT on a curved tube, a shadow mask.
#define CRT_CURVED 1
#include "screen.glsl"
#include "crt_lottes.glsl"
