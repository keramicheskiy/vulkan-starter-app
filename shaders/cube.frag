#version 450
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0, std140) uniform Lighting {
    vec4 eyePosition;
    vec4 towardCameraOrtho; // w is 1 for orthographic projection
    vec4 towardLight;
    vec4 lightRadiance;
    vec4 ambientRadiance;
    vec4 albedo;
    vec4 specular; // rgb = highlight color, w = shininess
} scene;

void main() {
    vec3 N = normalize(worldNormal);
    vec3 L = scene.towardLight.xyz;
    vec3 V = scene.towardCameraOrtho.w > 0.5
        ? scene.towardCameraOrtho.xyz : normalize(scene.eyePosition.xyz - worldPosition);
    float diffuse = max(dot(N, L), 0.0);
    vec3 halfVector = L + V;
    float highlight = 0.0;
    if (diffuse > 0.0 && dot(halfVector, halfVector) > 1e-8) {
        highlight = pow(max(dot(N, normalize(halfVector)), 0.0), scene.specular.w);
    }
    vec3 ambient = scene.ambientRadiance.rgb * scene.albedo.rgb;
    vec3 direct = scene.lightRadiance.rgb * (scene.albedo.rgb * diffuse + scene.specular.rgb * highlight);
    outColor = vec4(ambient + direct, 1.0);
}
