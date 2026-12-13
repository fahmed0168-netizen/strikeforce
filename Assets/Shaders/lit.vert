#version 330 core
// STRIKEFORCE forward lighting vertex stage.
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;

layout(location = 3) in uvec4 a_joints;
layout(location = 4) in vec4 a_weights;
layout(location = 5) in uint a_layer;

uniform int u_skinned;
uniform mat4 u_joints[24];
mat4 skinTransform() {
    if (u_skinned == 0) return mat4(1.0);
    return u_joints[a_joints.x] * a_weights.x + u_joints[a_joints.y] * a_weights.y +
           u_joints[a_joints.z] * a_weights.z + u_joints[a_joints.w] * a_weights.w;
}

uniform mat4 u_viewProj;
uniform mat4 u_model;
uniform mat3 u_normalMatrix;
uniform mat4 u_lightViewProj;

out vec3 v_worldPosition;
out vec3 v_normal;
out vec2 v_uv;
flat out uint v_layer;
out vec4 v_lightSpacePosition;

void main() {
    mat4 skin = skinTransform();
    vec4 worldPosition = u_model * skin * vec4(a_position, 1.0);
    v_worldPosition = worldPosition.xyz;
    v_normal = normalize(u_normalMatrix * mat3(skin) * a_normal);
    v_uv = a_uv;
    v_layer = a_layer;
    v_lightSpacePosition = u_lightViewProj * worldPosition;
    gl_Position = u_viewProj * worldPosition;
}
