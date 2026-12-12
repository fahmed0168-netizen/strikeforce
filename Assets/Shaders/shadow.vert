#version 330 core
// Depth only pass used to build the sun shadow map.
layout(location = 0) in vec3 a_position;

uniform mat4 u_lightViewProj;
uniform mat4 u_model;

void main() {
    gl_Position = u_lightViewProj * u_model * vec4(a_position, 1.0);
}
