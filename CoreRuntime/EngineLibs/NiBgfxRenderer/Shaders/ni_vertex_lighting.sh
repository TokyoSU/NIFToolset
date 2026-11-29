#define MAX_LIGHTS 8
uniform vec4 u_materialAmbient;
uniform vec4 u_materialDiffuse;
uniform vec4 u_materialEmissive;
uniform vec4 u_materialSpecular;
uniform vec4 u_sceneAmbient;
uniform vec4 u_textureParams;
#include "ni_standard_lighting.sh"

void standardVertexLighting(vec3 worldPos, vec3 normal, vec3 color,
    out vec3 lighting, out vec3 specular)
{
    bool vertexDiffuse = int(u_textureParams.y + 0.5) == 2;
    vec3 ambient = vertexDiffuse ? color : u_materialAmbient.rgb;
    vec3 diffuse = vertexDiffuse ? color : u_materialDiffuse.rgb;
    vec3 viewDir = standardNormalize(u_cameraPosition.xyz - worldPos, normal);
    vec3 ambientAccum = u_sceneAmbient.rgb * ambient;
    vec3 diffuseAccum = vec3(0.0, 0.0, 0.0);
    specular = vec3(0.0, 0.0, 0.0);
    for (int i = 0; i < MAX_LIGHTS; ++i)
    {
        if (i >= int(u_lightCount.x + 0.5))
            break;
        accumulateStandardLight(i, worldPos, normal, viewDir, ambient, diffuse,
            u_textureParams.w > 0.5, 1.0, ambientAccum, diffuseAccum, specular);
    }
    vec3 emissive = int(u_textureParams.y + 0.5) == 1 ? color : u_materialEmissive.rgb;
    lighting = emissive + ambientAccum + diffuseAccum;
    if (u_lightCount.z > 0.5)
    {
        lighting = saturate(lighting);
        specular = saturate(specular);
    }
}
