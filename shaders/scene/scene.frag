#version 330 core
out vec4 FragColor;

in vec3 FragPos;
in vec3 Normal;
in vec2 TexCoords;

const float bias = 0.05;

uniform vec3 viewPos;
uniform bool useSingleColor;
uniform vec3 singleColor;
uniform vec3 objectColor;
uniform float alpha = 1.0;

uniform bool isUnlit;
uniform int hasDiffuse;
uniform float brightness = 1.0;

uniform bool useShadows;

// Material properties
uniform sampler2D texture_diffuse1;
uniform sampler2D texture_specular1;
uniform float materialShininess = 32.0;

// Directional Light
struct DirLight {
    vec3 direction;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
};
uniform DirLight dirLight;

// Directional shadow maps (2D: Cascade 0 near ship, Cascade 1 far world)
uniform sampler2D dirNearShadowMap;
uniform mat4 dirNearLightSpaceMatrix;
uniform sampler2D dirShadowMap;
uniform mat4 dirLightSpaceMatrix;


// Point Light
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
// Active point-light shadow maps are signaled via pointShadowFarPlanes[i] > 0.0
#define MAX_POINT_LIGHTS_SHADOWS 1

uniform PointLight pointLights[MAX_POINT_LIGHTS];
uniform int nPointLights;
uniform bool FORCE_WHITE;

uniform samplerCube pointShadows[MAX_POINT_LIGHTS];
uniform float pointShadowFarPlanes[MAX_POINT_LIGHTS];


// Forward declarations for shadow helper functions (using index-based sampling)
float CalcShadowCubeIndex(vec3 fragPos, vec3 normal, vec3 lightPos, float far_plane, int shadowIndex);
vec3 CalcPointLightWithShadow(PointLight light, vec3 normal, vec3 fragPos, vec3 viewDir, vec3 diffColor, vec3 specColor, int shadowIndex, float far_plane);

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

// Spotlight shadow map (2D)
uniform sampler2D spotShadowMap;
uniform mat4 spotLightSpaceMatrix;
uniform float spotShadowFarPlane;

// Fog
uniform bool useFog = false;
uniform vec3 fogColor = vec3(0.0, 0.0, 0.0);
uniform float fogStart = 50.0;
uniform float fogEnd = 100.0;

// Function prototypes
vec3 CalcDirLight(DirLight light, vec3 normal, vec3 viewDir, vec3 diffColor, vec3 specColor);
vec3 CalcPointLight(PointLight light, vec3 normal, vec3 fragPos, vec3 viewDir, vec3 diffColor, vec3 specColor);
vec3 CalcSpotLight(SpotLight light, vec3 normal, vec3 fragPos, vec3 viewDir, vec3 diffColor, vec3 specColor);
// Shadow helpers for 2D shadow maps (directional cascades and spot)
float CalcShadow2D(sampler2D shadowMap, mat4 lightSpaceMatrix, vec3 fragPos, vec3 normal, vec3 lightDir, float minBias, float maxBias, float normalBias);
float CalcDirShadow(vec3 fragPos, vec3 normal, vec3 lightDir);

void main()
{
    if (useSingleColor)
    {
        FragColor = vec4(singleColor, alpha);
        return;
    }

    // Unlit mode for Skybox / Items (just return texture or object color)
    if (isUnlit)
    {
        vec3 color;
        if (hasDiffuse == 1)
            color = texture(texture_diffuse1, TexCoords).rgb;
        else
            color = objectColor;

        FragColor = vec4(color, alpha);
        return;
    }

    // Determine material colors
    vec3 diffColor;
    vec3 specColor;
    if (hasDiffuse == 1)
    {
        diffColor = vec3(texture(texture_diffuse1, TexCoords));
        specColor = vec3(texture(texture_specular1, TexCoords).r);
    }
    else
    {
        diffColor = objectColor;
        specColor = vec3(0.5); // Default specular
    }

    // Properties
    vec3 norm = normalize(Normal);
    vec3 viewDir = normalize(viewPos - FragPos);

    vec3 result = CalcDirLight(dirLight, norm, viewDir, diffColor, specColor);

    vec3 pointLightsResult = vec3(0.0);
    for (int i = 0; i < nPointLights && i < MAX_POINT_LIGHTS; i++) {
        float farp = pointShadowFarPlanes[i];
        if (useShadows && farp > 0.0) {
            pointLightsResult += CalcPointLightWithShadow(pointLights[i], norm, FragPos, viewDir, diffColor, specColor, i, farp);
        } else {
            pointLightsResult += CalcPointLight(pointLights[i], norm, FragPos, viewDir, diffColor, specColor);
        }
    }

    vec3 spotLightResult = CalcSpotLight(spotLight, norm, FragPos, viewDir, diffColor, specColor);

    result *= brightness;

    // Apply Fog
    if (useFog) {
        float dist = length(viewPos - FragPos);
        float fogFactor = (fogEnd - dist) / (fogEnd - fogStart);
        fogFactor = clamp(fogFactor, 0.0, 1.0);
        result = mix(fogColor, result, fogFactor);
    }

    // Add spotlight and pointLights AFTER fog to cut through it
    result += spotLightResult * brightness;
    result += pointLightsResult * brightness;

    FragColor = vec4(result, alpha);
}

// Calculates the color when using a directional light.
vec3 CalcDirLight(DirLight light, vec3 normal, vec3 viewDir, vec3 diffColor, vec3 specColor)
{
    vec3 lightDir = normalize(-light.direction);
    // Diffuse shading
    float diff = max(dot(normal, lightDir), 0.0);
    // Specular shading
    vec3 halfwayDir = normalize(lightDir + viewDir);
    float spec = pow(max(dot(normal, halfwayDir), 0.0), materialShininess);
    // Combine results
    vec3 ambient = light.ambient * diffColor;
    vec3 diffuse = light.diffuse * diff * diffColor;
    vec3 specular = light.specular * spec * specColor;

    float shadow = 0.0;
    if (useShadows) {
        shadow = CalcDirShadow(FragPos, normal, lightDir);
    }
    return (ambient + (1.0 - shadow) * (diffuse + specular));
}

// Select near ship cascade when inside its inner bounds; otherwise fall back to far world cascade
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

// Calculates the color when using a point light.
vec3 CalcPointLight(PointLight light, vec3 normal, vec3 fragPos, vec3 viewDir, vec3 diffColor, vec3 specColor)
{
    vec3 lightDir = normalize(light.position - fragPos);
    
    // Diffuse shading
    float diff = max(dot(normal, lightDir), 0.0);
    
    // Specular shading
    vec3 halfwayDir = normalize(lightDir + viewDir);
    float spec = pow(max(dot(normal, halfwayDir), 0.0), materialShininess);
    
    // Attenuation
    float distance = length(light.position - fragPos);
    float attenuation = 1.0 / (light.constant + light.linear * distance + light.quadratic * (distance * distance));    
    
    // Combine results
    vec3 ambient = light.ambient * diffColor;
    vec3 diffuse = light.diffuse * diff * diffColor;
    vec3 specular = light.specular * spec * specColor;
    ambient *= attenuation;
    diffuse *= attenuation;
    specular *= attenuation;
    return (ambient + diffuse + specular);
}

// Simple omnidirectional shadow for point lights using a cubemap (single sample)
float CalcShadowCube(vec3 fragPos, vec3 normal, vec3 lightPos, float far_plane, samplerCube shadowMap)
{
    vec3 rawFragToLight = fragPos - lightPos;
    if (length(rawFragToLight) >= far_plane) return 0.0; // Outside point light shadow range

    vec3 lightDir = normalize(-rawFragToLight);
    float NdotL = dot(normal, lightDir);
    if (NdotL <= 0.0) return 1.0;

    vec3 fragToLight = (fragPos + normal * 0.15) - lightPos;
    float currentDepth = length(fragToLight);
    if (currentDepth >= far_plane) return 0.0;

    float closestDepth = texture(shadowMap, fragToLight).r;
    closestDepth *= far_plane; // undo [0,1]
    float currentBias = max(0.35 * (1.0 - NdotL), 0.15);
    return currentDepth - currentBias > closestDepth ? 1.0 : 0.0;
}

// Point light calculation with shadow sampling (index-based)
vec3 CalcPointLightWithShadow(PointLight light, vec3 normal, vec3 fragPos, vec3 viewDir, vec3 diffColor, vec3 specColor, int shadowIndex, float far_plane)
{
    vec3 lightDir = normalize(light.position - fragPos);
    float diff = max(dot(normal, lightDir), 0.0);
    vec3 halfwayDir = normalize(lightDir + viewDir);
    float spec = pow(max(dot(normal, halfwayDir), 0.0), materialShininess);
    float distance = length(light.position - fragPos);
    float attenuation = 1.0 / (light.constant + light.linear * distance + light.quadratic * (distance * distance));

    vec3 ambient = light.ambient * diffColor;
    vec3 diffuse = light.diffuse * diff * diffColor;
    vec3 specular = light.specular * spec * specColor;

    ambient *= attenuation;
    diffuse *= attenuation;
    specular *= attenuation;

    float shadow = 0.0;
    if (far_plane > 0.0) {
        shadow = CalcShadowCubeIndex(fragPos, normal, light.position, far_plane, shadowIndex);
    }

    // Apply shadow to diffuse and specular only
    vec3 lighting = ambient + (1.0 - shadow) * (diffuse + specular);
    return lighting;
}

// Sample and compare using sampler index
float CalcShadowCubeIndex(vec3 fragPos, vec3 normal, vec3 lightPos, float far_plane, int shadowIndex) {
    vec3 rawFragToLight = fragPos - lightPos;
    if (length(rawFragToLight) >= far_plane) return 0.0; // Outside point light shadow range

    vec3 lightDir = normalize(-rawFragToLight);
    float NdotL = dot(normal, lightDir);
    if (NdotL <= 0.0) return 1.0;

    vec3 fragToLight = (fragPos + normal * 0.15) - lightPos;
    float currentDepth = length(fragToLight);
    if (currentDepth >= far_plane) return 0.0;
    float closestDepth = 0.0;
    // Manually select the correct sampler to avoid dynamic sampler-array indexing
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
    closestDepth *= far_plane;   // undo [0;1]
    float currentBias = max(0.35 * (1.0 - NdotL), 0.15);
    float shadow = currentDepth - currentBias > closestDepth ? 1.0 : 0.0;
    return shadow;
}

float CalcShadow2D(sampler2D shadowMap, mat4 lightSpaceMatrix, vec3 fragPos, vec3 normal, vec3 lightDir, float minBias, float maxBias, float normalBias) {
    // 1. Check raw fragment against light frustum before applying normal offset
    vec4 fragPosLight = lightSpaceMatrix * vec4(fragPos, 1.0);
    if (fragPosLight.w <= 0.0) return 0.0; // Behind perspective light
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
    
    // 4. Adaptive Bias: small slope-scaled bias (paired with front-face culling + polygon offset)
    float currentBias = max(maxBias * (1.0 - NdotL), minBias);

    float currentDepth = projCoords.z;
    float shadow = 0.0;
    vec2 texelSize = 1.0 / textureSize(shadowMap, 0);
    
    // 5. PCF (Percentage-Closer Filtering): Samples 9 pixels to smooth edges
    for(int x = -1; x <= 1; ++x) {
        for(int y = -1; y <= 1; ++y) {
            float pcfDepth = texture(shadowMap, projCoords.xy + vec2(x, y) * texelSize).r; 
            shadow += currentDepth - currentBias > pcfDepth ? 1.0 : 0.0;        
        }    
    }
    shadow /= 9.0;
    
    return shadow;
}

// Calculates the color when using a spot light.
vec3 CalcSpotLight(SpotLight light, vec3 normal, vec3 fragPos, vec3 viewDir, vec3 diffColor, vec3 specColor)
{
    vec3 lightDir = normalize(light.position - fragPos);
    // Diffuse shading
    float diff = max(dot(normal, lightDir), 0.0);
    // Specular shading
    vec3 halfwayDir = normalize(lightDir + viewDir);
    float spec = pow(max(dot(normal, halfwayDir), 0.0), materialShininess);
    // Attenuation
    float distance = length(light.position - fragPos);
    float attenuation = 1.0 / (light.constant + light.linear * distance + light.quadratic * (distance * distance));    
    // Spotlight intensity
    float theta = dot(lightDir, normalize(-light.direction)); 
    float epsilon = light.cutOff - light.outerCutOff;
    float intensity = clamp((theta - light.outerCutOff) / epsilon, 0.0, 1.0);
    // Combine results
    vec3 ambient = light.ambient * diffColor;
    vec3 diffuse = light.diffuse * diff * diffColor;
    vec3 specular = light.specular * spec * specColor;
    ambient *= attenuation * intensity;
    diffuse *= attenuation * intensity;
    specular *= attenuation * intensity;

    float shadow = 0.0;
    if (useShadows && intensity > 0.0) {
        shadow = CalcShadow2D(spotShadowMap, spotLightSpaceMatrix, fragPos, normal, lightDir, 0.0005, 0.002, 0.08);
    }

    return (ambient + (1.0 - shadow) * (diffuse + specular));
}
