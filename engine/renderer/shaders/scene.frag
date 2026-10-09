#version 450
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 meshUv;
layout(location = 3) flat in float solid;
layout(location = 4) flat in vec2 material;
layout(location = 5) flat in vec4 tint;
layout(location = 6) flat in float textureScale;
layout(location = 7) flat in float useMeshUv;
layout(set = 0, binding = 0) uniform sampler2D baseColor;
layout(set = 1, binding = 0, std140) uniform Lighting {
    mat4 viewProjection;
    mat4 lightViewProjection;
    vec4 sunDirectionIntensity;
    vec4 sunColorShadow;
    vec4 skyAmbient;
    vec4 groundAmbient;
    vec4 shadowParameters;
    vec4 horizonColor;
    vec4 zenithColor;
    vec4 cameraForward;
    vec4 cameraRight;
    vec4 cameraUp;
    vec4 cameraParameters;
    vec4 viewportOrigin;
    // ADR 0050 local lights: x = count. Per light, 4 vec4s: position + radius, linear colour +
    // intensity, travel direction + spot flag, cos(inner), cos(outer), source radius.
    vec4 localLightInfo;
    vec4 localLights[256];
} lighting;
layout(set = 1, binding = 1) uniform sampler2D shadowMap;
layout(location = 0) out vec4 color;

float shadowVisibility(vec3 normal, vec3 lightDirection) {
    if (lighting.sunColorShadow.w < 0.5)
        return 1.0;
    vec3 biasedPosition = worldPosition + normal * lighting.shadowParameters.x;
    vec4 lightClip = lighting.lightViewProjection * vec4(biasedPosition, 1.0);
    vec3 projected = lightClip.xyz / lightClip.w;
    vec2 uv = projected.xy * 0.5 + 0.5;
    if (projected.z <= 0.0 || projected.z >= 1.0 || any(lessThan(uv, vec2(0.0))) ||
        any(greaterThan(uv, vec2(1.0))))
        return 1.0;
    float slopeBias = max(0.00035, 0.0018 * (1.0 - max(dot(normal, lightDirection), 0.0)));
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    float visible = 0.0;
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            float closest = texture(shadowMap, uv + vec2(x, y) * texel).r;
            visible += projected.z - slopeBias <= closest ? 1.0 : 0.0;
        }
    }
    return visible * (1.0 / 25.0);
}

// Inverse-square falloff clamped inside the source radius (min 5 cm), smoothly windowed to zero
// at the attenuation radius; mirrored on the CPU by renderer::localLightAttenuation.
float localAttenuation(float distanceToLight, float radius, float sourceRadius) {
    float core = max(sourceRadius, 0.05);
    float ratio = distanceToLight / radius;
    float window = clamp(1.0 - ratio * ratio * ratio * ratio, 0.0, 1.0);
    return window * window / max(distanceToLight * distanceToLight, core * core);
}

void main() {
    if (solid > 0.5) {
        color = vec4(1.0, 0.32, 0.015, 1.0);
        return;
    }
    // Emissive (ADR 0046): tint alpha above 1.5 marks an unlit, self-illuminated surface such as
    // a muzzle flash, tracer or spark; rgb * (alpha - 1) is its HDR radiance before tonemapping.
    if (tint.a > 1.5) {
        color = vec4(tint.rgb * (tint.a - 1.0), 1.0);
        return;
    }
    vec3 normal = normalize(worldNormal);
    vec3 projectionWeights = pow(abs(normal), vec3(8.0));
    projectionWeights /= max(dot(projectionWeights, vec3(1.0)), 0.0001);
    // Imported art keeps its authored UV layout (texture atlases); primitives use the
    // world-space grid so scaled boxes keep square ~1 m cells.
    vec3 projectedAlbedo =
        useMeshUv > 0.5
            ? texture(baseColor, meshUv).rgb
            : texture(baseColor, worldPosition.zy * textureScale).rgb * projectionWeights.x +
                  texture(baseColor, worldPosition.xz * textureScale).rgb * projectionWeights.y +
                  texture(baseColor, worldPosition.xy * textureScale).rgb * projectionWeights.z;
    vec4 albedo = vec4(projectedAlbedo, 1.0) * tint;
    vec3 lightDirection = normalize(lighting.sunDirectionIntensity.xyz);
    float noL = max(dot(normal, lightDirection), 0.0);
    float visibility = shadowVisibility(normal, lightDirection);
    float hemisphere = normal.y * 0.5 + 0.5;
    vec3 ambient = mix(lighting.groundAmbient.rgb, lighting.skyAmbient.rgb, hemisphere);
    vec3 direct = lighting.sunColorShadow.rgb * lighting.sunDirectionIntensity.w * noL * visibility;
    vec3 base = albedo.rgb;
    float roughness = clamp(material.x, 0.04, 1.0);
    float metallic = clamp(material.y, 0.0, 1.0);
    vec3 diffuse = base * (ambient + direct) * (1.0 - metallic);
    vec3 viewDirection = normalize(-lighting.cameraForward.xyz);
    vec3 halfVector = normalize(lightDirection + viewDirection);
    float exponent = max(2.0 / (roughness * roughness) - 2.0, 1.0);
    vec3 f0 = mix(vec3(0.04), base, metallic);
    vec3 specular = f0 * pow(max(dot(normal, halfVector), 0.0), exponent) *
                    lighting.sunColorShadow.rgb * lighting.sunDirectionIntensity.w * noL * visibility;
    int localCount = min(int(lighting.localLightInfo.x), 64);
    vec3 localDiffuse = vec3(0.0);
    vec3 localSpecular = vec3(0.0);
    for (int index = 0; index < localCount; ++index) {
        vec4 positionRadius = lighting.localLights[index * 4];
        vec4 colorIntensity = lighting.localLights[index * 4 + 1];
        vec4 directionSpot = lighting.localLights[index * 4 + 2];
        vec4 parameters = lighting.localLights[index * 4 + 3];
        vec3 toLight = positionRadius.xyz - worldPosition;
        float distanceToLight = length(toLight);
        if (distanceToLight >= positionRadius.w || distanceToLight <= 0.0)
            continue;
        vec3 l = toLight / distanceToLight;
        float lightNoL = max(dot(normal, l), 0.0);
        if (lightNoL <= 0.0)
            continue;
        float attenuation = localAttenuation(distanceToLight, positionRadius.w, parameters.z);
        if (directionSpot.w > 0.5)
            attenuation *= smoothstep(parameters.y, parameters.x, dot(-l, directionSpot.xyz));
        vec3 radiance = colorIntensity.rgb * colorIntensity.w * attenuation * lightNoL;
        localDiffuse += radiance;
        vec3 localHalf = normalize(l + viewDirection);
        localSpecular += radiance * pow(max(dot(normal, localHalf), 0.0), exponent);
    }
    diffuse += base * localDiffuse * (1.0 - metallic);
    specular += f0 * localSpecular;
    color = vec4(diffuse + specular, albedo.a);
}
