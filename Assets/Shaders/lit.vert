#version 330 core
// STRIKEFORCE forward lighting vertex stage.
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;

uniform mat4 u_viewProj;
uniform mat4 u_model;
uniform mat3 u_normalMatrix;
uniform mat4 u_lightViewProj;

out vec3 v_worldPosition;
out vec3 v_normal;
out vec2 v_uv;
out vec4 v_lightSpacePosition;

void main() {
    vec4 worldPosition = u_model * vec4(a_position, 1.0);
    v_worldPosition = worldPosition.xyz;
    v_normal = normalize(u_normalMatrix * a_normal);
    v_uv = a_uv;
    v_lightSpacePosition = u_lightViewProj * worldPosition;
    gl_Position = u_viewProj * worldPosition;
}
