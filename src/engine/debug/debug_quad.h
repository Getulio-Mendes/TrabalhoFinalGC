#ifndef DEBUG_QUAD_H
#define DEBUG_QUAD_H

#include "libs/glad.h"
#include "engine/shader.h"

#include <iostream>
#include <string>
#include <vector>

enum class DebugQuadTarget { DirNearDepth, DirFarDepth, SpotDepth };

struct DebugQuadInfo {
  const char *name;
  DebugQuadTarget target;
  const char *vertexPath;
  const char *fragmentPath;
  const char *description;
  bool isPerspective;
  bool requiresShadows;
};

// Central registry for debug quad overlays; add new quad modes here.
inline const std::vector<DebugQuadInfo> &GetDebugQuads() {
  static const std::vector<DebugQuadInfo> quads = {
      {"dir-near", DebugQuadTarget::DirNearDepth,
       "shaders/debug/debug_quad.vert", "shaders/debug/debug_quad.frag",
       "Near directional shadow cascade (ship, +/-10 ortho)", false, true},
      {"dir-far", DebugQuadTarget::DirFarDepth,
       "shaders/debug/debug_quad.vert", "shaders/debug/debug_quad.frag",
       "Far directional shadow cascade (world, +/-300 ortho)", false, true},
      {"spot", DebugQuadTarget::SpotDepth, "shaders/debug/debug_quad.vert",
       "shaders/debug/debug_quad.frag",
       "Spotlight shadow map (linearized perspective depth)", true, true}};
  return quads;
}

inline void PrintDebugQuads() {
  std::cout << "Available debug quads:\n";
  for (const auto &info : GetDebugQuads()) {
    std::string name(info.name);
    std::string pad(name.size() < 14 ? 14 - name.size() : 2, ' ');
    std::cout << "  " << info.name << pad << info.description << " ["
              << info.fragmentPath << "]\n";
  }
}

inline void RenderDebugQuad(Shader &debugShader, unsigned int textureID,
                            bool isPerspective, float nearPlane, float farPlane,
                            int fbWidth, int fbHeight) {
  (void)fbHeight;
  static unsigned int quadVAO = 0;
  static unsigned int quadVBO = 0;

  if (quadVAO == 0) {
    float quadVertices[] = {
        // positions        // texture Coords
        -1.0f,  1.0f, 0.0f, 0.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 0.0f, 1.0f, 1.0f,
         1.0f, -1.0f, 0.0f, 1.0f, 0.0f,
    };
    glGenVertexArrays(1, &quadVAO);
    glGenBuffers(1, &quadVBO);
    glBindVertexArray(quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), &quadVertices,
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float),
                          (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float),
                          (void *)(3 * sizeof(float)));
    glBindVertexArray(0);
  }

  GLint prevViewport[4];
  glGetIntegerv(GL_VIEWPORT, prevViewport);

  const int quadSize = 320;
  glViewport(fbWidth - quadSize - 10, 10, quadSize, quadSize);
  glDisable(GL_DEPTH_TEST);

  debugShader.use();
  debugShader.setInt("depthMap", 0);
  debugShader.setBool("isPerspective", isPerspective);
  debugShader.setFloat("near_plane", nearPlane);
  debugShader.setFloat("far_plane", farPlane);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, textureID);

  glBindVertexArray(quadVAO);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glBindVertexArray(0);

  glEnable(GL_DEPTH_TEST);
  glViewport(prevViewport[0], prevViewport[1], prevViewport[2],
             prevViewport[3]);
}

#endif // DEBUG_QUAD_H

