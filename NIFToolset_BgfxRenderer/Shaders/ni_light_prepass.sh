uniform vec4 u_lppParams; // x: clip-to-texture Y sign, y: lighting sampler
uniform vec4 u_lppDepthScale;
vec2 lppScreenUV(vec4 clipPos)
{
    float safeW = abs(clipPos.w) > 1e-6 ? clipPos.w : 1.0;
    vec2 ndc = clipPos.xy / safeW;
    vec2 uv = vec2(ndc.x, ndc.y * u_lppParams.x) * 0.5 + vec2(0.5, 0.5);
    return uv;
}

vec4 lppEncodeGBuffer(vec3 normal, vec3 worldPos, float specularPower)
{
    float viewZ = abs(dot(worldPos - u_cameraPosition.xyz,
        safeNormalize(u_cameraDirection.xyz, vec3(0.0, 0.0, 1.0))));
    float packedDepth = (viewZ / max(u_lppDepthScale.x, 1e-6)) - u_lppDepthScale.y;
    packedDepth = min(max(packedDepth, 0.0), 255.0);

    vec3 n = safeNormalize(normal, vec3(0.0, 0.0, 1.0));
    float p = sqrt(max(n.z * 8.0 + 8.0, 1e-6));
    vec2 scaledNorm = n.z < -0.999999 ? vec2(1.0, 0.5) : n.xy / p + vec2(0.5, 0.5);
    return vec4(scaledNorm, saturate(specularPower / 255.0), packedDepth / 255.0);
}

