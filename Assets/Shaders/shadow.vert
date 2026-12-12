#version 330 core
// Depth only pass used to build the sun shadow map.
layout(location = 0) in vec3 a_position;

layout(location = 3) in uvec4 a_joints;
layout(location = 4) in vec4 a_weights;

uniform int u_skinned;
uniform mat4 u_joints[24];
mat4 skinTransform() {
    if (u_skinned == 0) return mat4(1.0);
    return u_joints[a_joints.x] * a_weights.x + u_joints[a_joints.y] * a_weights.y +
           u_joints[a_joints.z] * a_weights.z + u_joints[a_joints.w] * a_weights.w;
}

uniform mat4 u_lightViewProj;
uniform mat4 u_model;

void main() {
    gl_Position = u_lightViewProj * u_model * skinTransform() * vec4(a_position, 1.0);
}
