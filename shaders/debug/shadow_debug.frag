#version 330 core
out vec4 FragColor;

in vec3 FragPos;
in vec3 Normal;
in vec2 TexCoords;

uniform bool useShadows;
uniform bool debugColorByLight = false;

// Directional Light
struct DirLight {
    vec3 direction;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
};
uniform DirLight dirLight;
uniform sampler2D dirNearShadowMap;
uniform mat4 dirNearLightSpaceMatrix;
uniform sampler2D dirShadowMap;
uniform mat4 dirLightSpaceMatrix;

// Point Lights
struct PointLight {
    vec3 position;

    float constant;
    float linear;
    float quadratic;

    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
};
#define MAX_POINT_LIGHTS 20

uniform PointLight pointLights[MAX_POINT_LIGHTS];
uniform int nPointLights;
uniform samplerCube pointShadows[MAX_POINT_LIGHTS];
uniform float pointShadowFarPlanes[MAX_POINT_LIGHTS];

// Spot Light
struct SpotLight {
    vec3 position;
    vec3 direction;
    float cutOff;
    float outerCutOff;

    float constant;
    float linear;
    float quadratic;

    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
};
uniform SpotLight spotLight;
uniform sampler2D spotShadowMap;
uniform mat4 spotLightSpaceMatrix;

float CalcShadow2D(sampler2D shadowMap, mat4 lightSpaceMatrix, vec3 fragPos, vec3 normal, vec3 lightDir, float minBias, float maxBias, float normalBias);
float CalcDirShadow(vec3 fragPos, vec3 normal, vec3 lightDir);
float CalcShadowCubeIndex(vec3 fragPos, vec3 normal, vec3 lightPos, float far_plane, int shadowIndex);

void main()
{
    vec3 norm = normalize(Normal);

    float dirShadow = 0.0;
    float spotShadow = 0.0;
    float pointShadow = 0.0;

    if (useShadows) {
        // Directional shadow (near ship cascade -> far world cascade)
        vec3 dirLightDir = normalize(-dirLight.direction);
        dirShadow = CalcDirShadow(FragPos, norm, dirLightDir);

        // Spotlight shadow (restricted to spotlight cone)
        vec3 spotLightDir = normalize(spotLight.position - FragPos);
        float spotTheta = dot(spotLightDir, normalize(-spotLight.direction));
        if (spotTheta > spotLight.outerCutOff) {
            spotShadow = CalcShadow2D(spotShadowMap, spotLightSpaceMatrix, FragPos, norm, spotLightDir, 0.0005, 0.002, 0.08);
        }

        // Point light shadows (active lights have pointShadowFarPlanes[i] > 0.0)
        for (int i = 0; i < nPointLights && i < MAX_POINT_LIGHTS; i++) {
            float farp = pointShadowFarPlanes[i];
            if (farp > 0.0) {
                pointShadow += CalcShadowCubeIndex(FragPos, norm, pointLights[i].position, farp, i);
            }
        }
    }

    if (debugColorByLight) {
        // R = directional, G = spotlight, B = point light shadow
        FragColor = vec4(dirShadow, spotShadow, clamp(pointShadow, 0.0, 1.0), 1.0);
    } else {
        // Grayscale visibility: 1.0 = lit (white), 0.0 = shadowed (black)
        float totalShadow = dirShadow + spotShadow + pointShadow;
        float visibility = 1.0 - clamp(totalShadow, 0.0, 1.0);
        FragColor = vec4(vec3(visibility), 1.0);
    }
}

float CalcDirShadow(vec3 fragPos, vec3 normal, vec3 lightDir)
{
    vec4 nearLight = dirNearLightSpaceMatrix * vec4(fragPos, 1.0);
    if (nearLight.w > 0.0) {
        vec3 nearProj = (nearLight.xyz / nearLight.w) * 0.5 + 0.5;
        if (nearProj.x >= 0.02 && nearProj.x <= 0.98 &&
            nearProj.y >= 0.02 && nearProj.y <= 0.98 &&
            nearProj.z >= 0.0 && nearProj.z <= 1.0) {
            return CalcShadow2D(dirNearShadowMap, dirNearLightSpaceMatrix, fragPos, normal, lightDir, 0.0002, 0.0008, 0.03);
        }
    }
    return CalcShadow2D(dirShadowMap, dirLightSpaceMatrix, fragPos, normal, lightDir, 0.0015, 0.004, 0.35);
}

float CalcShadow2D(sampler2D shadowMap, mat4 lightSpaceMatrix, vec3 fragPos, vec3 normal, vec3 lightDir, float minBias, float maxBias, float normalBias)
{
    // 1. Check raw fragment against light frustum before applying normal offset
    vec4 fragPosLight = lightSpaceMatrix * vec4(fragPos, 1.0);
    if (fragPosLight.w <= 0.0) return 0.0;
    vec3 rawProj = (fragPosLight.xyz / fragPosLight.w) * 0.5 + 0.5;
    if (rawProj.z > 1.0 || rawProj.z < 0.0 ||
        rawProj.x < 0.0 || rawProj.x > 1.0 ||
        rawProj.y < 0.0 || rawProj.y > 1.0) return 0.0;

    // 2. Back-facing surfaces inside the frustum are self-shadowed; skip depth lookup
    // because GL_FRONT culling writes back faces into the shadow map
    float NdotL = dot(normal, lightDir);
    if (NdotL <= 0.0) return 1.0;

    // 3. Normal-offset bias shifts sample along surface normal to eliminate grazing-angle acne
    vec3 samplePos = fragPos + normal * normalBias;
    vec4 sampleLight = lightSpaceMatrix * vec4(samplePos, 1.0);
    if (sampleLight.w <= 0.0) return 0.0;
    vec3 projCoords = (sampleLight.xyz / sampleLight.w) * 0.5 + 0.5;
    if (projCoords.z > 1.0 || projCoords.z < 0.0 ||
        projCoords.x < 0.0 || projCoords.x > 1.0 ||
        projCoords.y < 0.0 || projCoords.y > 1.0) return 0.0;

    float currentBias = max(maxBias * (1.0 - NdotL), minBias);
    float currentDepth = projCoords.z;
    float shadow = 0.0;
    vec2 texelSize = 1.0 / textureSize(shadowMap, 0);

    // 4. 3x3 PCF
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float pcfDepth = texture(shadowMap, projCoords.xy + vec2(x, y) * texelSize).r;
            shadow += currentDepth - currentBias > pcfDepth ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

float CalcShadowCubeIndex(vec3 fragPos, vec3 normal, vec3 lightPos, float far_plane, int shadowIndex)
{
    vec3 rawFragToLight = fragPos - lightPos;
    if (length(rawFragToLight) >= far_plane) return 0.0;

    vec3 lightDir = normalize(-rawFragToLight);
    float NdotL = dot(normal, lightDir);
    if (NdotL <= 0.0) return 1.0;

    vec3 fragToLight = (fragPos + normal * 0.15) - lightPos;
    float currentDepth = length(fragToLight);
    if (currentDepth >= far_plane) return 0.0;

    float closestDepth = 0.0;
    if (shadowIndex == 0) closestDepth = texture(pointShadows[0], fragToLight).r;
    else if (shadowIndex == 1) closestDepth = texture(pointShadows[1], fragToLight).r;
    else if (shadowIndex == 2) closestDepth = texture(pointShadows[2], fragToLight).r;
    else if (shadowIndex == 3) closestDepth = texture(pointShadows[3], fragToLight).r;
    else if (shadowIndex == 4) closestDepth = texture(pointShadows[4], fragToLight).r;
    else if (shadowIndex == 5) closestDepth = texture(pointShadows[5], fragToLight).r;
    else if (shadowIndex == 6) closestDepth = texture(pointShadows[6], fragToLight).r;
    else if (shadowIndex == 7) closestDepth = texture(pointShadows[7], fragToLight).r;
    else if (shadowIndex == 8) closestDepth = texture(pointShadows[8], fragToLight).r;
    else if (shadowIndex == 9) closestDepth = texture(pointShadows[9], fragToLight).r;
    else if (shadowIndex == 10) closestDepth = texture(pointShadows[10], fragToLight).r;
    else if (shadowIndex == 11) closestDepth = texture(pointShadows[11], fragToLight).r;
    else if (shadowIndex == 12) closestDepth = texture(pointShadows[12], fragToLight).r;
    else if (shadowIndex == 13) closestDepth = texture(pointShadows[13], fragToLight).r;
    else if (shadowIndex == 14) closestDepth = texture(pointShadows[14], fragToLight).r;
    else if (shadowIndex == 15) closestDepth = texture(pointShadows[15], fragToLight).r;
    else if (shadowIndex == 16) closestDepth = texture(pointShadows[16], fragToLight).r;
    else if (shadowIndex == 17) closestDepth = texture(pointShadows[17], fragToLight).r;
    else if (shadowIndex == 18) closestDepth = texture(pointShadows[18], fragToLight).r;
    else if (shadowIndex == 19) closestDepth = texture(pointShadows[19], fragToLight).r;
    else closestDepth = texture(pointShadows[0], fragToLight).r;

    closestDepth *= far_plane;
    float currentBias = max(0.35 * (1.0 - NdotL), 0.15);
    return currentDepth - currentBias > closestDepth ? 1.0 : 0.0;
}

