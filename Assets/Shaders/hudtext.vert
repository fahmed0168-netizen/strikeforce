#version 330 core
// Pixel space textured text geometry for the HUD and developer console.
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;

uniform vec2 u_screenSize;

out vec2 v_uv;
out vec4 v_color;

void main() {
    vec2 clip = vec2((a_position.x / u_screenSize.x) * 2.0 - 1.0,
                     1.0 - (a_position.y / u_screenSize.y) * 2.0);
    v_uv = a_uv;
    v_color = a_color;
    gl_Position = vec4(clip, 0.0, 1.0);
}
