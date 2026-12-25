#ifndef SHADOW_RENDERER_H
#define SHADOW_RENDERER_H

#include "engine/shader.h"
#include "engine/primitives.h"
#include "asteroidField.h"
#include "player.h"
#include "game_item.h"
#include "camera.h"

#include <vector>
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <string>

class ShadowRenderer {
public:
    // --- Configuration Thresholds ---
    // Asteroids smaller than this scale will NOT cast shadows (performance optimization)
    const float MIN_SHADOW_CASTER_SCALE = 1.0f; 
    // Max instances to batch per draw call (prevents reallocation)
    const size_t MAX_INSTANCE_COUNT = 10000;    

    // Constructor
    ShadowRenderer(unsigned int shadowW = 1024, unsigned int shadowH = 1024, unsigned int maxPoint = 20, float pointFar = 80.0f, float dir_cull_radius = 300.0f)
        : dirNearDepthMap(0), dirNearDepthFBO(0), dirDepthMap(0), dirDepthFBO(0),
          spotDepthMap(0), spotDepthFBO(0),
          SHADOW_WIDTH(shadowW), SHADOW_HEIGHT(shadowH), MAX_POINT_SHADOWS(maxPoint), pointLightFarPlane(pointFar),
          globalCullRadius(dir_cull_radius), sharedInstanceVBO(0)
    {
        pointDepthMaps.assign(MAX_POINT_SHADOWS, 0);
        pointDepthFBOs.assign(MAX_POINT_SHADOWS, 0);
    }

    ~ShadowRenderer() {
        if (dirNearDepthMap) glDeleteTextures(1, &dirNearDepthMap);
        if (dirNearDepthFBO) glDeleteFramebuffers(1, &dirNearDepthFBO);
        if (dirDepthMap) glDeleteTextures(1, &dirDepthMap);
        if (dirDepthFBO) glDeleteFramebuffers(1, &dirDepthFBO);
        for (unsigned int i = 0; i < pointDepthMaps.size(); ++i) {
            if (pointDepthMaps[i]) glDeleteTextures(1, &pointDepthMaps[i]);
            if (pointDepthFBOs[i]) glDeleteFramebuffers(1, &pointDepthFBOs[i]);
        }
        if (spotDepthMap) glDeleteTextures(1, &spotDepthMap);
        if (spotDepthFBO) glDeleteFramebuffers(1, &spotDepthFBO);
        if (sharedInstanceVBO) glDeleteBuffers(1, &sharedInstanceVBO);
    }

    void Init() {
        // --- 1A. Directional Light Cascade 0 (Near / Ship 2D Texture) ---
        glGenFramebuffers(1, &dirNearDepthFBO);
        glGenTextures(1, &dirNearDepthMap);
        glBindTexture(GL_TEXTURE_2D, dirNearDepthMap);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, NEAR_SHADOW_WIDTH, NEAR_SHADOW_HEIGHT, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        float nearBorderColor[] = { 1.0f, 1.0f, 1.0f, 1.0f };
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, nearBorderColor);
        glBindFramebuffer(GL_FRAMEBUFFER, dirNearDepthFBO);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, dirNearDepthMap, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        // --- 1B. Directional Light Cascade 1 (Far / World 2D Texture) ---
        glGenFramebuffers(1, &dirDepthFBO);
        glGenTextures(1, &dirDepthMap);
        glBindTexture(GL_TEXTURE_2D, dirDepthMap);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, SHADOW_WIDTH, SHADOW_HEIGHT, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        float borderColor[] = { 1.0f, 1.0f, 1.0f, 1.0f };
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
        glBindFramebuffer(GL_FRAMEBUFFER, dirDepthFBO);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, dirDepthMap, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        // --- 2. Point Lights (Cubemaps) ---
        for (unsigned int i = 0; i < MAX_POINT_SHADOWS; ++i) {
            glGenFramebuffers(1, &pointDepthFBOs[i]);
            glGenTextures(1, &pointDepthMaps[i]);
            glBindTexture(GL_TEXTURE_CUBE_MAP, pointDepthMaps[i]);
            for (unsigned int face = 0; face < 6; ++face) {
                glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_DEPTH_COMPONENT, SHADOW_WIDTH, SHADOW_HEIGHT, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
            }
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

            glBindFramebuffer(GL_FRAMEBUFFER, pointDepthFBOs[i]);
            // Cubemap attached via glFramebufferTexture in render loop (layered geometry shader)
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }

        // --- 3. Spotlight (2D Texture) ---
        glGenFramebuffers(1, &spotDepthFBO);
        glGenTextures(1, &spotDepthMap);
        glBindTexture(GL_TEXTURE_2D, spotDepthMap);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, SHADOW_WIDTH, SHADOW_HEIGHT, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        float borderColor2[] = { 1.0f, 1.0f, 1.0f, 1.0f };
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor2);
        glBindFramebuffer(GL_FRAMEBUFFER, spotDepthFBO);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, spotDepthMap, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);

        // --- 4. Optimization: Single Persistent VBO ---
        glGenBuffers(1, &sharedInstanceVBO);
        glBindBuffer(GL_ARRAY_BUFFER, sharedInstanceVBO);
        // Pre-allocate memory for MAX_INSTANCE_COUNT matrices. usage = DYNAMIC_DRAW
        glBufferData(GL_ARRAY_BUFFER, MAX_INSTANCE_COUNT * sizeof(glm::mat4), NULL, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        
        // Reserve CPU side vector to avoid reallocations during frame
        tempMatrixBuffer.reserve(MAX_INSTANCE_COUNT);
    }

    // Main Render Function
    void RenderShadowPass(const glm::vec3& sunPos,
                          const std::vector<Item>& items,
                          AsteroidField& asteroidField,
                          Player& player,
                          Model& spaceshipModel,
                          Shader& simpleDepthShader,
                          Shader& pointDepthShader,
                          Camera& camera,
                          unsigned int screenWidth,
                          unsigned int screenHeight)
    {
        (void)camera;
        (void)screenWidth;
        (void)screenHeight;
        // 1. Save State
        GLint prevViewport[4];
        glGetIntegerv(GL_VIEWPORT, prevViewport);
        GLint prevFBO = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevFBO);

        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
        glEnable(GL_CULL_FACE);

        // 2A. Directional Cascade 0 (Near / Ship): tight +/-10 ortho with GL_BACK culling for ship open edges
        RenderDirectionalCascade(sunPos, items, asteroidField, player, spaceshipModel, simpleDepthShader,
                                 10.0f, 1.0f, 400.0f, 200.0f,
                                 NEAR_SHADOW_WIDTH, NEAR_SHADOW_HEIGHT, dirNearDepthFBO,
                                 GL_BACK, 200.0f, true, dirNearLightSpaceMatrix);

        // 2B. Directional Cascade 1 (Far / World): wide +/-300 ortho with GL_FRONT culling; skip ship self-cast
        RenderDirectionalCascade(sunPos, items, asteroidField, player, spaceshipModel, simpleDepthShader,
                                 300.0f, 1.0f, 800.0f, 400.0f,
                                 SHADOW_WIDTH, SHADOW_HEIGHT, dirDepthFBO,
                                 GL_FRONT, globalCullRadius * 1.5f, false, dirLightSpaceMatrix);

        // 3. Render Point Lights (Closest N lights)
        {
            // Gather valid lights
            std::vector<glm::vec3> pointLightPositions;
            for (const auto& it : items) {
                if (pointLightPositions.size() < MAX_POINT_SHADOWS)
                    pointLightPositions.push_back(it.position);
            }

            // Sort by distance to player
            activePointIndices.clear();
            if (!pointLightPositions.empty()) {
                std::vector<int> idx(pointLightPositions.size());
                for (size_t i = 0; i < idx.size(); ++i) idx[i] = (int)i;
                
                std::sort(idx.begin(), idx.end(), [&](int a, int b) {
                    return glm::distance(pointLightPositions[a], player.Position) < glm::distance(pointLightPositions[b], player.Position);
                });
                
                // Only render shadow cubemap for the closest point light
                int take = std::min((int)idx.size(), 1);
                for (int i = 0; i < take; ++i) activePointIndices.push_back(idx[i]);
            }

            // Projection for Cubemap
            float aspect = (float)SHADOW_WIDTH / (float)SHADOW_HEIGHT;
            glm::mat4 shadowProj = glm::perspective(glm::radians(90.0f), aspect, 1.0f, pointLightFarPlane);

            glViewport(0, 0, SHADOW_WIDTH, SHADOW_HEIGHT);
            
            for (int sel = 0; sel < (int)activePointIndices.size(); ++sel) {
                int i = activePointIndices[sel];
                glm::vec3 lightPos = pointLightPositions[i];

                std::vector<glm::mat4> shadowTransforms;
                shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3( 1, 0, 0), glm::vec3(0,-1, 0)));
                shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3(-1, 0, 0), glm::vec3(0,-1, 0)));
                shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3( 0, 1, 0), glm::vec3(0, 0, 1)));
                shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3( 0,-1, 0), glm::vec3(0, 0,-1)));
                shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3( 0, 0, 1), glm::vec3(0,-1, 0)));
                shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3( 0, 0,-1), glm::vec3(0,-1, 0)));

                glBindFramebuffer(GL_FRAMEBUFFER, pointDepthFBOs[i]);
                glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, pointDepthMaps[i], 0);
                glClear(GL_DEPTH_BUFFER_BIT);

                pointDepthShader.use();
                for (int m = 0; m < 6; ++m)
                    pointDepthShader.setMat4("shadowMatrices[" + std::to_string(m) + "]", shadowTransforms[m]);
                pointDepthShader.setVec3("lightPos", lightPos);
                pointDepthShader.setFloat("far_plane", pointLightFarPlane);

                // Pass: Center = Light, Radius = pointLightFarPlane (skip player ship to avoid self-acne)
                RenderSceneDepthInternal(pointDepthShader, asteroidField, player, spaceshipModel, items, 
                                         lightPos, pointLightFarPlane, false);

                glBindFramebuffer(GL_FRAMEBUFFER, 0);
            }
        }

        // 4. Render Spotlight (Flashlight)
        {
            // Front-face culling + polygon offset prevents self-shadow acne on lit surfaces
            glEnable(GL_CULL_FACE);
            glCullFace(GL_FRONT);
            glBindTexture(GL_TEXTURE_2D, spotDepthMap);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
            glBindTexture(GL_TEXTURE_2D, 0);

            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glDepthFunc(GL_LESS);

            // FOV = 32 deg covers the full 30 deg spotlight cone (outerCutOff = 15 deg half-angle) with margin;
            // near = 1.0f preserves depth buffer precision across [1, 150]
            float fov = 32.0f;
            glm::mat4 spotProj = glm::perspective(glm::radians(fov), 1.0f, 1.0f, spotLightFarPlane);

            glm::vec3 lightPos = player.Position + player.GetForwardVector() * 2.0f + glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 forward = glm::normalize(player.GetForwardVector());
            // Guard against collinearity when pitching nearly straight up/down
            glm::vec3 worldUp = (std::abs(forward.y) > 0.99f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 right   = glm::normalize(glm::cross(worldUp, forward));
            glm::vec3 up      = glm::normalize(glm::cross(forward, right));

            glm::mat4 spotView = glm::lookAt(lightPos, lightPos + forward, up);

            spotLightSpaceMatrix = spotProj * spotView;

            glViewport(0, 0, SHADOW_WIDTH, SHADOW_HEIGHT);
            glBindFramebuffer(GL_FRAMEBUFFER, spotDepthFBO);
            glClearDepth(1.0);
            glClear(GL_DEPTH_BUFFER_BIT);

            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(2.0f, 4.0f);

            simpleDepthShader.use();
            simpleDepthShader.setMat4("lightSpaceMatrix", spotLightSpaceMatrix);

            // Pass: Center = Light Position, Radius = spotLightFarPlane
            RenderSceneDepthInternal(simpleDepthShader, asteroidField, player, spaceshipModel, items, 
                                     lightPos, spotLightFarPlane, false);

            glDisable(GL_POLYGON_OFFSET_FILL);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }

        // 5. Restore State
        glCullFace(GL_BACK);
        glBindFramebuffer(GL_FRAMEBUFFER, prevFBO);
        glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    }

    // Helper to bind textures to shader slots
    int BindForShader(Shader& shader, int startTextureUnit = 10) {
        int texUnit = startTextureUnit;

        shader.use();
        
        // 1A. Bind Directional Near Cascade Shadow Map (Ship)
        shader.setBool("useShadows", true);
        shader.setInt("dirNearShadowMap", texUnit);
        glActiveTexture(GL_TEXTURE0 + texUnit);
        glBindTexture(GL_TEXTURE_2D, dirNearDepthMap);
        shader.setMat4("dirNearLightSpaceMatrix", dirNearLightSpaceMatrix);
        texUnit++;

        // 1B. Bind Directional Far Cascade Shadow Map (World)
        shader.setInt("dirShadowMap", texUnit);
        glActiveTexture(GL_TEXTURE0 + texUnit);
        glBindTexture(GL_TEXTURE_2D, dirDepthMap);
        shader.setMat4("dirLightSpaceMatrix", dirLightSpaceMatrix);
        texUnit++;

        // 2. Bind Point Shadow Maps
        // CRITICAL FIX: Initialize ALL shadow samplers to a safe unit first.
        // This prevents unused samplers from defaulting to Unit 0 (Diffuse) and breaking the render.
        int safeUnit = texUnit; // We will use this unit for all inactive/dummy shadows
        glActiveTexture(GL_TEXTURE0 + safeUnit);
        glBindTexture(GL_TEXTURE_CUBE_MAP, pointDepthMaps[0]); // Bind any valid cubemap here so it's not empty

        for (int i = 0; i < (int)MAX_POINT_SHADOWS; ++i) {
            std::string name = "pointShadows[" + std::to_string(i) + "]";
            std::string farName = "pointShadowFarPlanes[" + std::to_string(i) + "]";

            // Default state: Point to the safe unit, disable shadow calculation (far_plane = 0)
            shader.setInt(name.c_str(), safeUnit);
            shader.setFloat(farName.c_str(), 0.0f);
        }

        // Now overwrite only the ACTIVE lights with their unique texture units
        for (int j = 0; j < (int)activePointIndices.size(); ++j) {
            int i = activePointIndices[j];
            std::string name = "pointShadows[" + std::to_string(i) + "]";
            std::string farName = "pointShadowFarPlanes[" + std::to_string(i) + "]";

            // Assign a NEW unique texture unit for this active light
            int specificUnit = safeUnit + 1 + j; // Start after the safe unit
            
            shader.setInt(name.c_str(), specificUnit);
            shader.setFloat(farName.c_str(), pointLightFarPlane);
            
            glActiveTexture(GL_TEXTURE0 + specificUnit);
            glBindTexture(GL_TEXTURE_CUBE_MAP, pointDepthMaps[i]);
        }
        
        // Increment texUnit counter past all the used slots
        texUnit += (1 + (int)activePointIndices.size());

        // 3. Bind Spotlight Shadow Map
        if (spotDepthMap != 0) {
            shader.setInt("spotShadowMap", texUnit);
            glActiveTexture(GL_TEXTURE0 + texUnit);
            glBindTexture(GL_TEXTURE_2D, spotDepthMap);
            shader.setMat4("spotLightSpaceMatrix", spotLightSpaceMatrix);
            shader.setFloat("spotShadowFarPlane", spotLightFarPlane);
            texUnit++;
        }

        return texUnit;
    }

    // Public members to allow debug access if needed
    float GetSpotLightFarPlane() const { return spotLightFarPlane; }
    std::vector<unsigned int> pointDepthMaps;
    std::vector<unsigned int> pointDepthFBOs;
    unsigned int dirNearDepthMap, dirNearDepthFBO;
    unsigned int dirDepthMap, dirDepthFBO;
    unsigned int spotDepthMap, spotDepthFBO;
 

private:
    const unsigned int NEAR_SHADOW_WIDTH = 1024;
    const unsigned int NEAR_SHADOW_HEIGHT = 1024;
    unsigned int SHADOW_WIDTH, SHADOW_HEIGHT, MAX_POINT_SHADOWS;
    float pointLightFarPlane;
    float globalCullRadius; 

    float spotLightFarPlane = 150.0f;

    glm::mat4 dirNearLightSpaceMatrix = glm::mat4(1.0f);
    glm::mat4 dirLightSpaceMatrix = glm::mat4(1.0f);
    glm::mat4 spotLightSpaceMatrix = glm::mat4(1.0f);

    std::vector<int> activePointIndices;

    // Optimization Members
    unsigned int sharedInstanceVBO;
    std::vector<glm::mat4> tempMatrixBuffer;

    // Render one directional shadow cascade with texel snapping to avoid shimmering
    void RenderDirectionalCascade(const glm::vec3& sunPos,
                                  const std::vector<Item>& items,
                                  AsteroidField& asteroidField,
                                  Player& player,
                                  Model& spaceshipModel,
                                  Shader& simpleDepthShader,
                                  float orthoHalfSize,
                                  float nearPlane,
                                  float farPlane,
                                  float sunOffset,
                                  unsigned int shadowW,
                                  unsigned int shadowH,
                                  unsigned int fbo,
                                  GLenum cullFace,
                                  float cullRadius,
                                  bool renderPlayer,
                                  glm::mat4& outLightSpaceMatrix)
    {
        glm::mat4 lightProjection = glm::ortho(-orthoHalfSize, orthoHalfSize, -orthoHalfSize, orthoHalfSize, nearPlane, farPlane);

        glm::vec3 lightDir = glm::normalize(sunPos);
        // Fallback up vector avoids collinearity with nearly vertical sun directions
        glm::vec3 lightUp = (std::abs(lightDir.y) > 0.99f) ? glm::vec3(0.0f, 0.0f, -1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
        glm::vec3 sunTarget = player.Position;
        glm::vec3 sunPosAdjusted = sunTarget + lightDir * sunOffset;

        glm::mat4 lightView = glm::lookAt(sunPosAdjusted, sunTarget, lightUp);
        outLightSpaceMatrix = lightProjection * lightView;

        // Texel snapping: lock world origin to the shadow-map texel grid to prevent shimmering
        glm::vec4 shadowOrigin = outLightSpaceMatrix * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        shadowOrigin.x *= static_cast<float>(shadowW) * 0.5f;
        shadowOrigin.y *= static_cast<float>(shadowH) * 0.5f;
        glm::vec2 roundedOrigin = glm::round(glm::vec2(shadowOrigin.x, shadowOrigin.y));
        glm::vec2 roundOffset = roundedOrigin - glm::vec2(shadowOrigin.x, shadowOrigin.y);
        roundOffset.x *= 2.0f / static_cast<float>(shadowW);
        roundOffset.y *= 2.0f / static_cast<float>(shadowH);
        lightProjection[3].x += roundOffset.x;
        lightProjection[3].y += roundOffset.y;
        outLightSpaceMatrix = lightProjection * lightView;

        glCullFace(cullFace);
        glViewport(0, 0, shadowW, shadowH);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);

        simpleDepthShader.use();
        simpleDepthShader.setMat4("lightSpaceMatrix", outLightSpaceMatrix);

        RenderSceneDepthInternal(simpleDepthShader, asteroidField, player, spaceshipModel, items,
                                 player.Position, cullRadius, renderPlayer);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    // Internal Scene Renderer
    void RenderSceneDepthInternal(Shader &depthShader, 
                                  AsteroidField& asteroidField, 
                                  Player& player, 
                                  Model& spaceshipModel, 
                                  const std::vector<Item>& items, 
                                  const glm::vec3& cullCenter, 
                                  float currentPassRadius,
                                  bool renderPlayer) 
    {
        depthShader.use();
        if (renderPlayer) {
            // 1. Render Player (when enabled for this pass)
            depthShader.setBool("useInstancing", false);
            depthShader.setMat4("model", player.GetModelMatrix());
            player.Draw(depthShader, spaceshipModel);
        }
        // 2. Render Asteroids (Optimized Instanced Batching)
        if (!asteroidField.asteroidModel.meshes.empty()) {
            
            // Bind the persistent VBO once
            glBindBuffer(GL_ARRAY_BUFFER, sharedInstanceVBO);

            for (size_t meshIdx = 0; meshIdx < asteroidField.asteroidModel.meshes.size(); ++meshIdx) {
                tempMatrixBuffer.clear();

                // CPU-Side Culling and Filtering
                for (const auto& ast : asteroidField.asteroids) {
                    // Optimization: Skip small debris shadows
                    if (ast.Scale < MIN_SHADOW_CASTER_SCALE) continue;

                    // Match Mesh
                    if (ast.MeshIndex != (int)meshIdx) continue;

                    // Distance culling using world-space mesh center (OBJ sub-meshes have non-zero LocalCenter offsets)
                    glm::mat4 modelMatrix = ast.GetModelMatrix();
                    glm::vec3 astWorldCenter = glm::vec3(modelMatrix * glm::vec4(ast.LocalCenter, 1.0f));
                    float dist = glm::distance(astWorldCenter, cullCenter);
                    if (dist > (currentPassRadius + (ast.LocalRadius * ast.Scale))) continue;

                    tempMatrixBuffer.push_back(modelMatrix);
                }

                if (tempMatrixBuffer.empty()) continue;

                // GPU Upload - BufferSubData (Fast)
                size_t count = std::min(tempMatrixBuffer.size(), MAX_INSTANCE_COUNT);
                glBufferSubData(GL_ARRAY_BUFFER, 0, count * sizeof(glm::mat4), tempMatrixBuffer.data());

                // Setup VAO
                unsigned int VAO = asteroidField.asteroidModel.meshes[meshIdx].VAO;
                glBindVertexArray(VAO);
                
                // Configure Instanced Attributes
                std::size_t vec4Size = sizeof(glm::vec4);
                for (unsigned int i = 0; i < 4; i++) {
                    glEnableVertexAttribArray(5 + i);
                    glVertexAttribPointer(5 + i, 4, GL_FLOAT, GL_FALSE, sizeof(glm::mat4), (void*)(i * vec4Size));
                    glVertexAttribDivisor(5 + i, 1);
                }

                depthShader.setBool("useInstancing", true);
                
                // Draw Call
                glDrawElementsInstanced(GL_TRIANGLES, 
                                        asteroidField.asteroidModel.meshes[meshIdx].indices.size(), 
                                        GL_UNSIGNED_INT, 0, 
                                        (GLsizei)count);

                // Cleanup
                for (unsigned int i = 0; i < 4; i++) glVertexAttribDivisor(5 + i, 0);
                glBindVertexArray(0);
            }
            
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        }

        // 3. Render Items (reset useInstancing after instanced asteroids, and skip light's own item sphere)
        depthShader.setBool("useInstancing", false);
        for (const auto& item : items) {
            float dist = glm::distance(item.position, cullCenter);
            if (dist < 0.5f || dist > currentPassRadius + 2.0f) continue;
            
            glm::mat4 model = glm::mat4(1.0f);
            model = glm::translate(model, item.position);
            model = glm::scale(model, item.scale);
            depthShader.setMat4("model", model);
            renderSphere();
        }
    }
};

#endif // SHADOW_RENDERER_H