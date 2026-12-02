uniform vec4 u_fogParams;
uniform vec4 u_cameraPosition;
uniform vec4 u_cameraDirection;

float vertexFogAmount(vec3 worldPos)
{
    if (u_fogParams.x < 0.5)
        return 0.0;

    vec3 offset = worldPos - u_cameraPosition.xyz;
    float distanceToEye = u_fogParams.y > 0.5 ? length(offset) :
        dot(offset, u_cameraDirection.xyz);
    return saturate((distanceToEye - u_fogParams.z) /
        max(u_fogParams.w - u_fogParams.z, 1e-5));
}
