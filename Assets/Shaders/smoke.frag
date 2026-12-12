#version 330 core
// A soft puff: the texture carries the shape, the vertex colour carries the
// cloud's tint and how much of it is left.
in vec2 v_uv;
in vec4 v_color;
out vec4 fragColor;

uniform sampler2D u_texture;

void main() {
    float shape = texture(u_texture, v_uv).r;
    float alpha = shape * v_color.a;
    if (alpha < 0.004) discard;
    fragColor = vec4(v_color.rgb, alpha);
}
