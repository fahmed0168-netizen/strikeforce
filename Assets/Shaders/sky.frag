#version 330 core
// Procedural sky: horizon gradient, sun disc and sun glow. No cubemap asset.
in vec3 v_rayDirection;

uniform vec3 u_sunDirection;
uniform vec3 u_horizonColor;
uniform vec3 u_zenithColor;
uniform vec3 u_groundColor;
uniform float u_gamma;

out vec4 fragColor;

void main() {
    vec3 direction = normalize(v_rayDirection);
    float height = direction.y;

    vec3 sky = mix(u_horizonColor, u_zenithColor, clamp(pow(max(height, 0.0), 0.55), 0.0, 1.0));
    sky = mix(u_groundColor, sky, smoothstep(-0.08, 0.02, height));

    float sunDot = max(dot(direction, -u_sunDirection), 0.0);
    sky += vec3(1.0, 0.86, 0.66) * pow(sunDot, 6.0) * 0.45;
    sky += vec3(1.0, 0.94, 0.82) * pow(sunDot, 900.0) * 2.4;

    // Distant low-contrast industrial skyline; no geometry or draw calls.
    float bearing = (atan(direction.z, direction.x) + 3.14159265) * 5.092958;
    float block = floor(bearing);
    float local = fract(bearing);
    float roof = 0.07 + fract(block * 0.618034) * 0.10;
    float shed = (1.0 - smoothstep(roof - 0.002, roof + 0.002, height)) *
                 smoothstep(0.07, 0.09, local) * (1.0 - smoothstep(0.82, 0.84, local));
    float tower = (1.0 - smoothstep(roof + 0.060, roof + 0.064, height)) *
                  smoothstep(0.64, 0.65, local) * (1.0 - smoothstep(0.70, 0.71, local)) *
                  step(0.74, fract(block * 0.414214));
    sky = mix(sky, sky * vec3(0.57, 0.65, 0.73), max(shed, tower) * smoothstep(-0.04, 0.02, height));
    sky = pow(max(sky, vec3(0.0)), vec3(1.0 / u_gamma));
    fragColor = vec4(sky, 1.0);
}
