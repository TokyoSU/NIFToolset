uniform vec4 u_lightCount;
uniform vec4 u_lightPositionType[MAX_LIGHTS];
uniform vec4 u_lightDirectionRange[MAX_LIGHTS];
uniform vec4 u_lightDiffuseDimmer[MAX_LIGHTS];
uniform vec4 u_lightAmbientFalloff[MAX_LIGHTS];
uniform vec4 u_lightSpecularSpot[MAX_LIGHTS];
uniform vec4 u_lightSpotParams[MAX_LIGHTS];

vec3 standardNormalize(vec3 value, vec3 fallback)
{
    float len2 = dot(value, value);
    return len2 > 1e-8 ? value * inversesqrt(len2) : fallback;
}

float standardFalloff(float weight, float exponent)
{
    return weight > 0.0 ? pow(weight, exponent) : 0.0;
}

void accumulateStandardLight(int i, vec3 worldPos, vec3 normal, vec3 viewDir,
    vec3 materialAmbient, vec3 materialDiffuse, bool specularEnabled, float shadow,
    inout vec3 ambientAccum, inout vec3 diffuseAccum, inout vec3 specularAccum)
{
    float type = u_lightPositionType[i].w;
    vec3 L;
    float attenuation = 1.0;
    if (type < 0.5)
    {
        L = standardNormalize(-u_lightDirectionRange[i].xyz, vec3(0.0, 0.0, 1.0));
    }
    else
    {
        vec3 toLight = u_lightPositionType[i].xyz - worldPos;
        float distanceToLight = length(toLight);
        L = distanceToLight > 1e-6 ? toLight / distanceToLight : normal;
        float range = u_lightDirectionRange[i].w;
        if (range > 0.0)
        {
            attenuation = saturate(1.0 - distanceToLight / range);
            float falloff = u_lightAmbientFalloff[i].w;
            attenuation = standardFalloff(attenuation, falloff);
        }

        if (type > 1.5)
        {
            vec3 spotDir = standardNormalize(u_lightDirectionRange[i].xyz, vec3(0.0, 0.0, 1.0));
            float cone = dot(-L, spotDir);
            float innerCos = u_lightSpotParams[i].x;
            float outerCos = u_lightSpotParams[i].y;
            float coneRange = max(innerCos - outerCos, 1e-5);
            float spot = saturate((cone - outerCos) / coneRange);
            spot = standardFalloff(spot, u_lightSpotParams[i].z);
            attenuation *= spot;
        }
    }

    attenuation *= shadow;

    float dimmer = u_lightDiffuseDimmer[i].w;
    float ndotl = max(dot(normal, L), 0.0);
    ambientAccum += materialAmbient * u_lightAmbientFalloff[i].rgb * dimmer * attenuation;
    diffuseAccum += materialDiffuse * u_lightDiffuseDimmer[i].rgb * dimmer * ndotl * attenuation;

    if (specularEnabled && ndotl > 0.0)
    {
        vec3 H = standardNormalize(L + viewDir, viewDir);
        float spec = pow(max(dot(normal, H), 0.00001), u_materialSpecular.w);
        specularAccum += u_materialSpecular.rgb * u_lightSpecularSpot[i].rgb *
            dimmer * spec * attenuation;
    }
}
