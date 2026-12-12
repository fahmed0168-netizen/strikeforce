#version 330 core
// Samples the HUD font atlas; the glyph coverage lives in the alpha channel.
in vec2 v_uv;
in vec4 v_color;

uniform sampler2D u_fontAtlas;

out vec4 fragColor;

void main() {
    float coverage = texture(u_fontAtlas, v_uv).a;
    if (coverage <= 0.001) {
        discard;
    }
    fragColor = vec4(v_color.rgb, v_color.a * coverage);
}
