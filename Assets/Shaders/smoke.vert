#version 330 core
// Camera-facing puffs for smoke clouds and flash bursts. The quads are built on
// the CPU from the camera's right and up vectors, so the billboard costs nothing
// on a card as small as a GT 210.
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;

uniform mat4 u_viewProj;

out vec2 v_uv;
out vec4 v_color;

void main() {
    v_uv = a_uv;
    v_color = a_color;
    gl_Position = u_viewProj * vec4(a_position, 1.0);
}
