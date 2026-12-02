vec2 selectUV(float index, vec4 uv01, vec4 uv23, vec4 uv45, vec4 uv67)
{
    if (index < 0.5) return uv01.xy;
    if (index < 1.5) return uv01.zw;
    if (index < 2.5) return uv23.xy;
    if (index < 3.5) return uv23.zw;
    if (index < 4.5) return uv45.xy;
    if (index < 5.5) return uv45.zw;
    if (index < 6.5) return uv67.xy;
    return uv67.zw;
}

vec2 mapUV(int slot, vec4 uv01, vec4 uv23, vec4 uv45, vec4 uv67)
{
    vec2 uv = selectUV(u_mapParams[slot].y, uv01, uv23, uv45, uv67);
    vec3 p = vec3(uv, 1.0);
    return vec2(dot(u_mapTransform0[slot].xyz, p),
                dot(u_mapTransform1[slot].xyz, p));
}

// A transformed map owns a distinct generated coordinate in NiStandardMaterial.
vec2 stageUV(int slot, vec4 uv01, vec4 uv23, vec4 uv45, vec4 uv67, vec2 offset)
{
    vec2 uv = mapUV(slot, uv01, uv23, uv45, uv67);
    vec4 heightMap = u_mapParams[7]; // MAP_PARALLAX
    if (u_mapParams[slot].y == heightMap.y && u_mapParams[slot].z == 0.0 && heightMap.z == 0.0)
        uv += offset;
    return uv;
}
