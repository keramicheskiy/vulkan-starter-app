#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;

layout(push_constant) uniform Transform {
    mat4 model;
    mat4 viewProjection;
} transform;

void main() {
    vec4 world = transform.model * vec4(position, 1.0);
    worldPosition = world.xyz;
    // The cube's model transform is a rotation.
    worldNormal = mat3(transform.model) * normal;
    gl_Position = transform.viewProjection * world;
}
