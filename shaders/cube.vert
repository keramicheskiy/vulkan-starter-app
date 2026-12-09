#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 2) out vec2 texCoord;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;

layout(set = 0, binding = 1, std140) uniform Model {
    mat4 model;
    mat4 viewProjection;
    vec4 tint;
    vec4 specular;
} transform;

void main() {
    vec4 world = transform.model * vec4(position, 1.0);
    texCoord = uv;
    worldPosition = world.xyz;
    // The cubes use rotation and uniform scale.
    worldNormal = mat3(transform.model) * normal;
    gl_Position = transform.viewProjection * world;
}
