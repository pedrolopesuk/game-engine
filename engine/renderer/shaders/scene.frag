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
    vec4 sunDirectionIntensity;
    vec4 sunColorShadow;
    vec4 skyAmbient;
    vec4 groundAmbient;
    // ADR 0053 quality: x = sky reflections on, y = flat ambient (Global Illumination off),
    // z = sun shadow PCF radius in texels.
    vec4 qualityParameters;
    vec4 horizonColor;
    vec4 zenithColor;
    vec4 cameraForward;
    vec4 cameraRight;
    vec4 cameraUp;
    vec4 cameraParameters;
    vec4 viewportOrigin;
    // ADR 0051: xyz = camera position, w = local light count.
    vec4 cameraPosition;
    // x = cluster near plane, y = far plane, z = slices / log(far / near).
    vec4 clusterParameters;
    // x = 1 / resolution, y = resolution, z = point-face tan(half fov), w = shadow near plane.
    vec4 localShadowParameters;
    // x = number of extra (non-primary) directional lights, without shadows.
    vec4 extraSunInfo;
    // Per extra directional light: direction toward the light + intensity, and linear colour.
    vec4 extraSunDirection[3];
    vec4 extraSunColor[3];
    // ADR 0053 cascaded sun shadows: per-cascade orthographic matrix, far view depth of each
    // cascade, x = cascade count and y = transition fraction, and per cascade x = texel size in
    // metres and y = 1 / depth range in metres.
    mat4 cascadeViewProjection[4];
    vec4 cascadeSplits;
    vec4 cascadeParameters;
    vec4 cascadeTexel[4];
} lighting;
layout(set = 1, binding = 1) uniform sampler2DArray shadowMap;

// Per local light (std430, 144 bytes). Clustered forward lighting: the CPU assigns lights to a
// 16 x 9 x 24 froxel grid (renderer::assignLightsToClusters) and each fragment loops over its
// own cluster's lights only.
struct LocalLight {
    vec4 positionRadius;    // world position, attenuation radius
    vec4 colorIntensity;    // linear colour, intensity (radiance at 1 m)
    vec4 directionSpot;     // spot axis (travel direction), spot flag
    vec4 parameters;        // cos(inner), cos(outer), source radius, first shadow layer or -1
    vec4 shadowParameters;  // shadow bias, shadow slope bias, spot tan(half fov), unused
    mat4 shadowMatrix;      // spot view-projection (renderer::spotShadowMatrix)
};
layout(set = 1, binding = 2, std430) readonly buffer LocalLights {
    LocalLight lights[];
} localLights;
const uint clusterGridX = 16u;
const uint clusterGridY = 9u;
const uint clusterGridZ = 24u;
layout(set = 1, binding = 3, std430) readonly buffer Clusters {
    uvec2 ranges[3456]; // first index, count
    uint indices[];
} clusters;
// Spot: layer = first layer. Point: layers first .. first + 5 are the faces +X -X +Y -Y +Z -Z.
layout(set = 1, binding = 4) uniform sampler2DArray localShadowMap;
layout(location = 0) out vec4 color;

// Visibility (1 = lit) of this fragment in one sun cascade. The receiver is pushed along its
// normal and the depth compared with a slope-scaled bias, both in units of that cascade's texel
// footprint so the offsets stay proportional from the nearest to the farthest cascade.
float cascadeVisibility(int cascade, vec3 normal, float noL) {
    float texelWorld = lighting.cascadeTexel[cascade].x;
    float inverseRange = lighting.cascadeTexel[cascade].y;
    int radius = int(lighting.qualityParameters.z);
    vec3 biasedPosition = worldPosition + normal * texelWorld * (1.0 + 0.5 * float(radius));
    vec4 lightClip = lighting.cascadeViewProjection[cascade] * vec4(biasedPosition, 1.0);
    vec2 uv = lightClip.xy * 0.5 + 0.5;
    if (lightClip.z <= 0.0 || lightClip.z >= 1.0 || any(lessThan(uv, vec2(0.0))) ||
        any(greaterThan(uv, vec2(1.0))))
        return 1.0;
    float depthBias = texelWorld * (1.0 + 1.5 * float(radius)) * (0.5 + 2.0 * (1.0 - noL)) *
                      inverseRange;
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0).xy);
    float visible = 0.0;
    for (int y = -radius; y <= radius; ++y) {
        for (int x = -radius; x <= radius; ++x) {
            float closest = textureLod(shadowMap, vec3(uv + vec2(x, y) * texel, float(cascade)), 0.0).r;
            visible += lightClip.z - depthBias <= closest ? 1.0 : 0.0;
        }
    }
    float taps = float(2 * radius + 1);
    return visible / (taps * taps);
}

// Sun shadow: pick the cascade by view depth, blend into the next one across the transition
// band at the end of the cascade, and fade the last cascade out at the shadow distance.
// Mirrors renderer::selectCascade.
float shadowVisibility(vec3 normal, vec3 lightDirection) {
    if (lighting.sunColorShadow.w < 0.5)
        return 1.0;
    float depth = dot(worldPosition - lighting.cameraPosition.xyz, lighting.cameraForward.xyz);
    int count = int(lighting.cascadeParameters.x);
    int cascade = count;
    for (int index = 0; index < count; ++index) {
        if (depth < lighting.cascadeSplits[index]) {
            cascade = index;
            break;
        }
    }
    if (cascade >= count)
        return 1.0;
    float noL = max(dot(normal, lightDirection), 0.0);
    float cascadeStart = cascade == 0 ? lighting.clusterParameters.x : lighting.cascadeSplits[cascade - 1];
    float cascadeEnd = lighting.cascadeSplits[cascade];
    float band = lighting.cascadeParameters.y * (cascadeEnd - cascadeStart);
    float result = cascadeVisibility(cascade, normal, noL);
    if (band > 0.0 && depth > cascadeEnd - band) {
        float blend = clamp((depth - (cascadeEnd - band)) / band, 0.0, 1.0);
        float other = cascade + 1 < count ? cascadeVisibility(cascade + 1, normal, noL) : 1.0;
        result = mix(result, other, blend);
    }
    return result;
}

// Inverse-square falloff clamped inside the source radius (min 5 cm), smoothly windowed to zero
// at the attenuation radius; mirrored on the CPU by renderer::localLightAttenuation.
float localAttenuation(float distanceToLight, float radius, float sourceRadius) {
    float core = max(sourceRadius, 0.05);
    float ratio = distanceToLight / radius;
    float window = clamp(1.0 - ratio * ratio * ratio * ratio, 0.0, 1.0);
    return window * window / max(distanceToLight * distanceToLight, core * core);
}

// Cube face basis, identical to renderer::pointShadowFace: forward and up per face.
const vec3 faceForward[6] = vec3[6](vec3(1, 0, 0), vec3(-1, 0, 0), vec3(0, 1, 0), vec3(0, -1, 0),
                                    vec3(0, 0, 1), vec3(0, 0, -1));
const vec3 faceUp[6] = vec3[6](vec3(0, 1, 0), vec3(0, 1, 0), vec3(0, 0, 1), vec3(0, 0, 1),
                               vec3(0, 1, 0), vec3(0, 1, 0));

int pointFace(vec3 offset) {
    vec3 a = abs(offset);
    if (a.x >= a.y && a.x >= a.z)
        return offset.x >= 0.0 ? 0 : 1;
    if (a.y >= a.z)
        return offset.y >= 0.0 ? 2 : 3;
    return offset.z >= 0.0 ? 4 : 5;
}

// Hardware depth stored by a perspective map for a surface `distance` along its axis; mirrors
// renderer::shadowDepthForDistance.
float shadowDepth(float distanceAlong, float nearPlane, float farPlane) {
    return clamp(farPlane * (distanceAlong - nearPlane) /
                     (max(distanceAlong, 1e-4) * (farPlane - nearPlane)),
                 0.0, 1.0);
}

// 3x3 PCF over a layer; `receiver` is the biased receiver depth in the map's depth encoding.
float shadowPcf(vec2 uv, float layer, float receiver) {
    float texel = lighting.localShadowParameters.x;
    float visible = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float closest = texture(localShadowMap, vec3(uv + vec2(x, y) * texel, layer)).r;
            visible += receiver <= closest + 2e-5 ? 1.0 : 0.0;
        }
    }
    return visible * (1.0 / 9.0);
}

// Spot and Point shadow visibility (1 = lit). Bias controls follow Unreal: `shadowBias` offsets
// depth and `shadowSlopeBias` grows both offsets on grazing surfaces, all in units of the shadow
// texel footprint at the receiver, so the offsets stay proportional at any distance/resolution.
float localShadowVisibility(LocalLight light, vec3 normal, vec3 toLight, float distanceToLight) {
    float layer = light.parameters.w;
    if (layer < 0.0)
        return 1.0;
    float resolution = lighting.localShadowParameters.y;
    float nearPlane = lighting.localShadowParameters.w;
    float farPlane = light.positionRadius.w;
    float bias = light.shadowParameters.x;
    float slope = light.shadowParameters.y;
    float nol = clamp(dot(normal, toLight), 0.0, 1.0);
    float sinTheta = sqrt(max(1.0 - nol * nol, 0.0));
    float tanTheta = min(sinTheta / max(nol, 0.05), 4.0);
    vec3 fromLight = worldPosition - light.positionRadius.xyz;
    if (light.directionSpot.w > 0.5) {
        float tanHalf = light.shadowParameters.z;
        float depth = max(dot(fromLight, light.directionSpot.xyz), nearPlane);
        float texel = 2.0 * depth * tanHalf / resolution;
        vec3 position = worldPosition + normal * texel * (0.5 + 2.5 * slope) * (0.3 + sinTheta);
        vec4 clip = light.shadowMatrix * vec4(position, 1.0);
        if (clip.w <= nearPlane)
            return 1.0;
        vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))))
            return 1.0;
        float biasLinear = texel * (1.0 + 4.0 * bias + 3.0 * slope * tanTheta);
        return shadowPcf(uv, layer, shadowDepth(clip.w - biasLinear, nearPlane, farPlane));
    }
    float tanHalf = lighting.localShadowParameters.z;
    int face = pointFace(fromLight);
    float depth = max(dot(fromLight, faceForward[face]), nearPlane);
    float texel = 2.0 * depth * tanHalf / resolution;
    vec3 position = worldPosition + normal * texel * (0.5 + 2.5 * slope) * (0.3 + sinTheta);
    vec3 offset = position - light.positionRadius.xyz;
    face = pointFace(offset);
    vec3 forwardAxis = faceForward[face];
    vec3 upAxis = faceUp[face];
    vec3 rightAxis = cross(forwardAxis, upAxis);
    float along = dot(offset, forwardAxis);
    if (along <= nearPlane)
        return 1.0;
    vec2 uv = vec2(dot(offset, rightAxis), dot(offset, upAxis)) / (along * tanHalf) * 0.5 + 0.5;
    float biasLinear = texel * (1.0 + 4.0 * bias + 3.0 * slope * tanTheta);
    return shadowPcf(uv, layer + float(face), shadowDepth(along - biasLinear, nearPlane, farPlane));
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
    // Global Illumination off (ADR 0053): a flat ambient term without the sky/ground gradient.
    if (lighting.qualityParameters.y > 0.5)
        ambient = 0.5 * (lighting.groundAmbient.rgb + lighting.skyAmbient.rgb);
    vec3 direct = lighting.sunColorShadow.rgb * lighting.sunDirectionIntensity.w * noL * visibility;
    vec3 base = albedo.rgb;
    float roughness = clamp(material.x, 0.04, 1.0);
    float metallic = clamp(material.y, 0.0, 1.0);
    vec3 viewDirection = normalize(-lighting.cameraForward.xyz);
    vec3 halfVector = normalize(lightDirection + viewDirection);
    float exponent = max(2.0 / (roughness * roughness) - 2.0, 1.0);
    vec3 f0 = mix(vec3(0.04), base, metallic);
    vec3 specular = f0 * pow(max(dot(normal, halfVector), 0.0), exponent) *
                    lighting.sunColorShadow.rgb * lighting.sunDirectionIntensity.w * noL * visibility;
    // Additional directional lights (ADR 0051) light without shadows.
    int extraCount = min(int(lighting.extraSunInfo.x), 3);
    for (int extra = 0; extra < extraCount; ++extra) {
        vec3 extraDirection = normalize(lighting.extraSunDirection[extra].xyz);
        float extraNoL = max(dot(normal, extraDirection), 0.0);
        vec3 extraRadiance = lighting.extraSunColor[extra].rgb *
                             lighting.extraSunDirection[extra].w * extraNoL;
        direct += extraRadiance;
        specular += f0 * pow(max(dot(normal, normalize(extraDirection + viewDirection)), 0.0),
                             exponent) *
                    extraRadiance;
    }
    vec3 diffuse = base * (ambient + direct) * (1.0 - metallic);
    // Clustered local lights: this fragment's froxel holds only the lights that can reach it.
    vec2 viewportUv = (gl_FragCoord.xy - lighting.viewportOrigin.xy) / lighting.cameraParameters.zw;
    uvec2 tile = uvec2(clamp(viewportUv * vec2(float(clusterGridX), float(clusterGridY)), vec2(0.0),
                             vec2(float(clusterGridX - 1u), float(clusterGridY - 1u))));
    float viewDepth = dot(worldPosition - lighting.cameraPosition.xyz, lighting.cameraForward.xyz);
    float nearDepth = lighting.clusterParameters.x;
    uint slice = viewDepth <= nearDepth
                     ? 0u
                     : uint(clamp(floor(log(viewDepth / nearDepth) * lighting.clusterParameters.z),
                                  0.0, float(clusterGridZ - 1u)));
    uint cluster = (slice * clusterGridY + tile.y) * clusterGridX + tile.x;
    uvec2 range = clusters.ranges[cluster];
    vec3 localDiffuse = vec3(0.0);
    vec3 localSpecular = vec3(0.0);
    for (uint entry = 0u; entry < range.y; ++entry) {
        LocalLight light = localLights.lights[clusters.indices[range.x + entry]];
        vec3 toLight = light.positionRadius.xyz - worldPosition;
        float distanceToLight = length(toLight);
        if (distanceToLight >= light.positionRadius.w || distanceToLight <= 0.0)
            continue;
        vec3 l = toLight / distanceToLight;
        float lightNoL = max(dot(normal, l), 0.0);
        if (lightNoL <= 0.0)
            continue;
        float attenuation = localAttenuation(distanceToLight, light.positionRadius.w,
                                             light.parameters.z);
        if (light.directionSpot.w > 0.5)
            attenuation *= smoothstep(light.parameters.y, light.parameters.x,
                                      dot(-l, light.directionSpot.xyz));
        if (attenuation <= 0.0)
            continue;
        attenuation *= localShadowVisibility(light, normal, l, distanceToLight);
        vec3 radiance = light.colorIntensity.rgb * light.colorIntensity.w * attenuation * lightNoL;
        localDiffuse += radiance;
        vec3 localHalf = normalize(l + viewDirection);
        localSpecular += radiance * pow(max(dot(normal, localHalf), 0.0), exponent);
    }
    diffuse += base * localDiffuse * (1.0 - metallic);
    specular += f0 * localSpecular;
    // Sky reflections (ADR 0053): Schlick fresnel of the sky gradient along the reflected view
    // ray, scaled by gloss. A slot for screen-space and Lumen-style reflections follows later.
    if (lighting.qualityParameters.x > 0.5) {
        vec3 toEye = normalize(lighting.cameraPosition.xyz - worldPosition);
        vec3 reflected = reflect(-toEye, normal);
        float skyBlend = smoothstep(0.02, 0.78, reflected.y);
        vec3 skyColor = reflected.y < 0.0 ? lighting.horizonColor.rgb * 0.82
                                          : mix(lighting.horizonColor.rgb, lighting.zenithColor.rgb, skyBlend);
        vec3 fresnel = f0 + (vec3(1.0) - f0) * pow(1.0 - clamp(dot(normal, toEye), 0.0, 1.0), 5.0);
        float gloss = (1.0 - roughness) * (1.0 - roughness);
        specular += skyColor * fresnel * gloss;
    }
    color = vec4(diffuse + specular, albedo.a);
}
