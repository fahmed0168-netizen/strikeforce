#version 330 core
// STRIKEFORCE forward lighting fragment stage: sun with a shadow map, a small
// set of point lights, exponential fog and gamma correction.
#define MAX_POINT_LIGHTS 8

in vec3 v_worldPosition;
in vec3 v_normal;
in vec2 v_uv;
flat in uint v_layer;
in vec4 v_lightSpacePosition;

uniform sampler2D u_albedo;
// A model whose parts each need their own map samples this instead, one layer
// per part, chosen by the per-vertex layer index.
uniform sampler2DArray u_albedoArray;
uniform int u_useAlbedoArray;
uniform sampler2D u_shadowMap;

uniform vec3 u_tint;
uniform vec3 u_emissive;
uniform sampler2D u_normalMap;
uniform sampler2D u_roughnessMap;
uniform int u_hasNormalMap;
uniform int u_hasRoughnessMap;
uniform float u_normalStrength;
uniform float u_roughness;
uniform float u_specular;
uniform float u_uvScale;
uniform float u_bumpStrength;

// View model lighting: the held weapon gets its own key light anchored to the
// camera, a fixed ambient floor and a rim on the upward edges, so it reads the
// same in every corner of the map instead of taking the sun where it stands.
uniform int u_viewModelLight;
uniform vec3 u_viewKeyDirection;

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
    // Bias scaled for a shadow map that covers the whole map: too small and a
    // flat floor shadows itself in patches, too large and contact shadows
    // detach. This is tuned against a 2048 map over roughly 60 m.
    float bias = max(0.0018 * (1.0 - ndotl * 0.6), 0.0006);
    float shadow = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float depth = texture(u_shadowMap,
                                  projected.xy + vec2(float(x), float(y)) * u_shadowTexelSize * 1.55).r;
            shadow += (projected.z - bias) > depth ? 0.0 : 1.0;
        }
    }
    return shadow / 9.0;
}

void main() {
    // Every albedo is a colour somebody looked at, so it is sRGB and decodes to
    // linear before lighting. Without this a dark asphalt is lit as if it were
    // mid grey, and the held weapon (whose texture is authored by the same eye)
    // comes out brighter than the world it stands in.
    vec3 albedo = u_useAlbedoArray == 1
                      ? pow(texture(u_albedoArray, vec3(v_uv * u_uvScale, float(v_layer))).rgb, vec3(2.2)) * u_tint
                      : pow(texture(u_albedo, v_uv * u_uvScale).rgb, vec3(2.2)) * u_tint;
    vec3 normal = normalize(v_normal);

    // Tangent frame derived from the surface itself, so a normal map works
    // without a tangent attribute on the mesh.
    if (u_hasNormalMap == 1) {
        vec3 dp1 = dFdx(v_worldPosition);
        vec3 dp2 = dFdy(v_worldPosition);
        vec2 duv1 = dFdx(v_uv * u_uvScale);
        vec2 duv2 = dFdy(v_uv * u_uvScale);
        vec3 dp2perp = cross(dp2, normal);
        vec3 dp1perp = cross(normal, dp1);
        vec3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
        vec3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;
        float scale = inversesqrt(max(dot(tangent, tangent), dot(bitangent, bitangent)));
        scale = max(scale, 1e-8);
        mat3 tbn = mat3(tangent * scale, bitangent * scale, normal);
        vec3 sampled = texture(u_normalMap, v_uv * u_uvScale).xyz * 2.0 - 1.0;
        sampled.xy *= u_normalStrength;
        normal = normalize(tbn * sampled);
    }

    // Relief from the albedo's own detail: the height is the luminance, and the
    // screen space derivatives of the surface give a tangent frame, so no
    // tangent attribute and no second texture are needed.
    if (u_bumpStrength > 0.0) {
        float height = dot(albedo, vec3(0.299, 0.587, 0.114));
        vec3 dpdx = dFdx(v_worldPosition);
        vec3 dpdy = dFdy(v_worldPosition);
        float dhdx = dFdx(height);
        float dhdy = dFdy(height);
        vec3 tangentX = cross(dpdy, normal);
        vec3 tangentY = cross(normal, dpdx);
        vec3 gradient = dhdx * tangentX + dhdy * tangentY;
        normal = normalize(normal - u_bumpStrength * 12.0 * gradient);
    }
    vec3 viewDirection = normalize(u_cameraPosition - v_worldPosition);

    float ndotl = max(dot(normal, -u_sunDirection), 0.0);
    float shadow = 1.0;
    if (u_shadowsEnabled == 1) {
        shadow = sampleShadow(v_lightSpacePosition, ndotl);
    }

    float roughness = u_roughness;
    if (u_hasRoughnessMap == 1) {
        roughness = texture(u_roughnessMap, v_uv * u_uvScale).r;
    }
    vec3 halfVector = normalize(viewDirection - u_sunDirection);
    float specularPower = mix(96.0, 6.0, clamp(roughness, 0.0, 1.0));
    float specular = pow(max(dot(normal, halfVector), 0.0), specularPower) * u_specular;

    // Hemisphere ambient: sky above, bounce light from below, plus a small
    // fill so faces turned away from the sun never read as pure black.
    // Strong vertical separation: sky light on upward faces, almost none on
    // undersides, which is what makes a shape read as solid.
    float hemisphere = 0.55 + 0.45 * normal.y;
    // Ambient that falls away inside the sun's shadow gives contact darkening
    // in corners and under cover without any extra geometry.
    float ambientShadow = 0.90 + 0.10 * shadow;
    float sunVisibility = mix(0.38, 1.0, shadow);
    vec3 lighting = u_ambientColor * u_ambientIntensity * hemisphere * ambientShadow;
    // A second, weaker fill from the side opposite the sun, plus a flat sky
    // bounce, so a surface in shadow still shows its material instead of
    // reading as a black slab.
    vec3 fillDirection = normalize(vec3(-u_sunDirection.x, 0.0, -u_sunDirection.z));
    lighting += vec3(0.105f, 0.115f, 0.140f) * max(dot(normal, fillDirection), 0.0);
    lighting += vec3(0.060f, 0.070f, 0.095f) * max(dot(normal, -fillDirection), 0.0);
    lighting += vec3(0.018f, 0.020f, 0.026f);
    lighting += u_sunColor * u_sunIntensity * ndotl * sunVisibility;
    lighting += u_sunColor * specular * sunVisibility;

    if (u_viewModelLight == 1) {
        // Fixed key from over the player's left shoulder, a cool ambient floor
        // so the shadowed side keeps its detail, and a rim along the top edges
        // that separates the weapon from the background.
        vec3 keyDirection = normalize(u_viewKeyDirection);
        float key = max(dot(normal, keyDirection), 0.0);
        float upness = clamp(normal.y, 0.0, 1.0);
        float rim = pow(1.0 - clamp(dot(normal, viewDirection), 0.0, 1.0), 2.5) * upness;
        // A low ambient floor and a strong key: the weapon has to show its own
        // facets, or it reads as a flat cut-out pasted over the world.
        vec3 viewLighting = vec3(0.062, 0.070, 0.088) * (0.70 + 0.30 * upness);
        viewLighting += vec3(1.00, 0.95, 0.88) * key * 1.45;
        viewLighting += vec3(0.42, 0.48, 0.58) * rim * 0.95;
        viewLighting += vec3(1.00, 0.96, 0.90) * specular * key;
        lighting = viewLighting;
    }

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
    color = clamp((color - 0.5) * 1.20 + 0.5, 0.0, 1.0);
    fragColor = vec4(color, 1.0);
}
