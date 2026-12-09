#version 450
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 texCoord;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0, std140) uniform Lighting {
    vec4 eyePosition;
    vec4 towardCameraOrtho; // w is 1 for orthographic projection
    vec4 towardLight;
    vec4 lightRadiance;
    vec4 ambientRadiance;
    mat4 lightVP;
    vec4 shadowParameters; // x: receiver depth bias
} scene;

layout(set = 0, binding = 1, std140) uniform Model {
    mat4 model;
    mat4 viewProjection;
    vec4 tint;
    vec4 specular;
} object;
layout(set = 0, binding = 2) uniform sampler2D albedoTexture;

layout(set = 0, binding = 3) uniform sampler2DShadow shadowMap;

float visibility() {
    vec4 clip = scene.lightVP * vec4(worldPosition, 1.0);
    vec3 ndc = clip.xyz / clip.w;
    vec2 uv = ndc.xy * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0))) || any(greaterThan(uv, vec2(1))) || ndc.z <= 0.0 || ndc.z >= 1.0)
        return 1.0;
    return texture(shadowMap, vec3(uv, ndc.z - scene.shadowParameters.x));
}

void main() {
    vec3 albedo = mix(vec3(1), texture(albedoTexture, texCoord).rgb, object.tint.a) * object.tint.rgb;
    vec3 N = normalize(worldNormal);
    vec3 L = scene.towardLight.xyz;
    vec3 V = scene.towardCameraOrtho.w > 0.5
        ? scene.towardCameraOrtho.xyz : normalize(scene.eyePosition.xyz - worldPosition);
    float diffuse = max(dot(N, L), 0.0);
    vec3 halfVector = L + V;
    float highlight = 0.0;
    if (diffuse > 0.0 && dot(halfVector, halfVector) > 1e-8) {
        highlight = pow(max(dot(N, normalize(halfVector)), 0.0), object.specular.w);
    }
    vec3 ambient = scene.ambientRadiance.rgb * albedo;
    vec3 direct = scene.lightRadiance.rgb * (albedo * diffuse + object.specular.rgb * highlight);
    outColor = vec4(ambient + visibility() * direct, 1.0);
}
