#version 330 core
// Unlit coloured lines: tracers, impact marks and debug geometry.
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_color;

uniform mat4 u_viewProj;

out vec4 v_color;

void main() {
    v_color = a_color;
    gl_Position = u_viewProj * vec4(a_position, 1.0);
}
