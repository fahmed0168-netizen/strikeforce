#version 330 core
// STRIKEFORCE forward lighting fragment stage: sun with a shadow map, a small
// set of point lights, exponential fog and gamma correction.
#define MAX_POINT_LIGHTS 8

in vec3 v_worldPosition;
in vec3 v_normal;
in vec2 v_uv;
in vec4 v_lightSpacePosition;

uniform sampler2D u_albedo;
uniform sampler2D u_shadowMap;

uniform vec3 u_tint;
uniform vec3 u_emissive;
uniform float u_roughness;
uniform float u_specular;
uniform float u_uvScale;

uniform vec3 u_cameraPosition;
uniform vec3 u_sunDirection;
uniform vec3 u_sunColor;
uniform float u_sunIntensity;

uniform vec3 u_ambientColor;
uniform float u_ambientIntensity;

uniform int u_pointLightCount;
uniform vec3 u_pointLightPosition[MAX_POINT_LIGHTS];
uniform vec3 u_pointLightColor[MAX_POINT_LIGHTS];
uniform float u_pointLightRadius[MAX_POINT_LIGHTS];

uniform int u_shadowsEnabled;
uniform float u_shadowTexelSize;

uniform int u_fogEnabled;
uniform vec3 u_fogColor;
uniform float u_fogDensity;

uniform float u_gamma;

out vec4 fragColor;

float sampleShadow(vec4 lightSpacePosition, float ndotl) {
    vec3 projected = lightSpacePosition.xyz / lightSpacePosition.w;
    projected = projected * 0.5 + 0.5;
    if (projected.x < 0.0 || projected.x > 1.0 || projected.y < 0.0 || projected.y > 1.0 ||
        projected.z > 1.0) {
        return 1.0;
    }
    // Slope scaled bias keeps thin geometry from shadow acne.
    float bias = max(0.00035 * (1.0 - ndotl), 0.00008);
    float shadow = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float depth = texture(u_shadowMap,
                                  projected.xy + vec2(float(x), float(y)) * u_shadowTexelSize).r;
            shadow += (projected.z - bias) > depth ? 0.0 : 1.0;
        }
    }
    return shadow / 9.0;
}

void main() {
    vec3 albedo = texture(u_albedo, v_uv * u_uvScale).rgb * u_tint;
    vec3 normal = normalize(v_normal);
    vec3 viewDirection = normalize(u_cameraPosition - v_worldPosition);

    float ndotl = max(dot(normal, -u_sunDirection), 0.0);
    float shadow = 1.0;
    if (u_shadowsEnabled == 1) {
        shadow = sampleShadow(v_lightSpacePosition, ndotl);
    }

    vec3 halfVector = normalize(viewDirection - u_sunDirection);
    float specularPower = mix(96.0, 6.0, clamp(u_roughness, 0.0, 1.0));
    float specular = pow(max(dot(normal, halfVector), 0.0), specularPower) * u_specular;

    // Hemisphere ambient: sky above, bounce light from below, plus a small
    // fill so faces turned away from the sun never read as pure black.
    float hemisphere = 0.90 + 0.10 * normal.y;
    vec3 lighting = u_ambientColor * u_ambientIntensity * hemisphere;
    // A second, weaker fill from the side opposite the sun, plus a flat sky
    // bounce, so a surface in shadow still shows its material instead of
    // reading as a black slab.
    vec3 fillDirection = normalize(vec3(-u_sunDirection.x, 0.0, -u_sunDirection.z));
    lighting += vec3(0.16f, 0.17f, 0.20f) * max(dot(normal, fillDirection), 0.0);
    lighting += vec3(0.095f, 0.105f, 0.130f) * max(dot(normal, -fillDirection), 0.0);
    lighting += vec3(0.035f, 0.038f, 0.045f);
    lighting += u_sunColor * u_sunIntensity * ndotl * shadow;
    lighting += u_sunColor * specular * shadow;

    for (int i = 0; i < MAX_POINT_LIGHTS; ++i) {
        if (i >= u_pointLightCount) {
            break;
        }
        vec3 toLight = u_pointLightPosition[i] - v_worldPosition;
        float distance = length(toLight);
        float radius = max(u_pointLightRadius[i], 0.001);
        float attenuation = clamp(1.0 - distance / radius, 0.0, 1.0);
        attenuation *= attenuation;
        if (attenuation <= 0.0) {
            continue;
        }
        vec3 lightDirection = toLight / max(distance, 0.0001);
        float pointNdotl = max(dot(normal, lightDirection), 0.0);
        lighting += u_pointLightColor[i] * attenuation * pointNdotl;

        vec3 pointHalf = normalize(viewDirection + lightDirection);
        float pointSpecular = pow(max(dot(normal, pointHalf), 0.0), specularPower) * u_specular;
        lighting += u_pointLightColor[i] * pointSpecular * attenuation;
    }

    vec3 color = albedo * lighting + u_emissive * albedo;

    if (u_fogEnabled == 1) {
        float distanceToCamera = length(u_cameraPosition - v_worldPosition);
        float fogFactor = 1.0 - exp(-u_fogDensity * u_fogDensity * distanceToCamera * distanceToCamera);
        color = mix(color, u_fogColor, clamp(fogFactor, 0.0, 1.0));
    }

    color = pow(max(color, vec3(0.0)), vec3(1.0 / u_gamma));
    // Gentle contrast curve keeps the scene from looking washed out.
    color = clamp((color - 0.5) * 1.06 + 0.5, 0.0, 1.0);
    fragColor = vec4(color, 1.0);
}
