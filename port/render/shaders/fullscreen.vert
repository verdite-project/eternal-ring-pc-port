#version 450
// From Holyland (github.com/verdite-project/holyland).
// One triangle over the whole target, for the full-screen passes
// (screen.cpp).
void main() {
    vec2 corner = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
