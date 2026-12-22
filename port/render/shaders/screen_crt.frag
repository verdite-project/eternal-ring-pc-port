#version 450
#extension GL_GOOGLE_include_directive : require
// From Holyland (github.com/verdite-project/holyland), which has it from Verdite1.
// Timothy Lottes' CRT on the flat tube, an aperture grille.
#define CRT_CURVED 0
#include "screen.glsl"
#include "crt_lottes.glsl"
