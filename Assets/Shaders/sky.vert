#version 330 core
// Full screen triangle used for the procedural sky.
layout(location = 0) in vec2 a_position;

uniform mat4 u_inverseViewProj;
uniform vec3 u_cameraPosition;

out vec3 v_rayDirection;

void main() {
    vec4 nearPoint = u_inverseViewProj * vec4(a_position, -1.0, 1.0);
    vec4 farPoint = u_inverseViewProj * vec4(a_position, 1.0, 1.0);
    nearPoint /= nearPoint.w;
    farPoint /= farPoint.w;
    v_rayDirection = farPoint.xyz - nearPoint.xyz;
    gl_Position = vec4(a_position, 0.0, 1.0);
}
