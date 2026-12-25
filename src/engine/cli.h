#ifndef CLI_H
#define CLI_H

#include "engine/debug/debug_quad.h"

#include <getopt.h>
#include <iostream>
#include <string>
#include <vector>

enum class DebugShaderMode { Shadow, ShadowRgb };

struct DebugShaderInfo {
  const char *name;
  DebugShaderMode mode;
  const char *vertexPath;
  const char *fragmentPath;
  const char *description;
  bool requiresShadows;
  bool debugColorByLight;
};

struct AppConfig {
  bool useShadows = true;
  const DebugShaderInfo *debugShader = nullptr;
  const DebugQuadInfo *debugQuad = nullptr;
  bool shouldExit = false;
  int exitCode = 0;
};

// Central registry for debug scene shaders; add new debug shaders here.
inline const std::vector<DebugShaderInfo> &GetDebugShaders() {
  static const std::vector<DebugShaderInfo> shaders = {
      {"shadow", DebugShaderMode::Shadow, "shaders/scene/scene.vert",
       "shaders/debug/shadow_debug.frag",
       "Grayscale shadow visibility debug (white = lit, black = shadowed)",
       true, false},
      {"shadow-rgb", DebugShaderMode::ShadowRgb, "shaders/scene/scene.vert",
       "shaders/debug/shadow_debug.frag",
       "Per-light shadow mask (R = directional, G = spotlight, B = point "
       "light)",
       true, true}};
  return shaders;
}

inline void PrintDebugShaders() {
  std::cout << "Available debug shaders:\n";
  for (const auto &info : GetDebugShaders()) {
    std::string name(info.name);
    std::string pad(name.size() < 14 ? 14 - name.size() : 2, ' ');
    std::cout << "  " << info.name << pad << info.description << " ["
              << info.fragmentPath << "]\n";
  }
}

inline void PrintUsage(const char *progName) {
  std::cout
      << "Usage: " << progName << " [OPTIONS]\n\n"
      << "Options:\n"
      << "  -h, --help                 Show this help message and exit\n"
      << "  --no-shadows               Disable shadow rendering\n"
      << "  --debug-shader <name>      Activate a debug scene shader\n"
      << "  --list-debug-shaders       List available debug shaders and exit\n"
      << "  --debug-quad <name>        Show a debug quad overlay in "
         "bottom-right corner\n"
      << "  --list-debug-quads         List available debug quads and exit\n\n";
  PrintDebugShaders();
  std::cout << "\n";
  PrintDebugQuads();
  std::cout << "\nExamples:\n"
            << "  " << progName << "\n"
            << "  " << progName << " --no-shadows\n"
            << "  " << progName << " --debug-shader shadow\n"
            << "  " << progName
            << " --debug-shader shadow-rgb --debug-quad dir-near\n";
}

inline AppConfig ParseCommandLine(int argc, char **argv) {
  AppConfig config;
  const char *progName = (argc > 0 && argv[0]) ? argv[0] : "trabalho_gc";

  enum {
    OPT_NO_SHADOWS = 1000,
    OPT_DEBUG_SHADER,
    OPT_LIST_DEBUG_SHADERS,
    OPT_DEBUG_QUAD,
    OPT_LIST_DEBUG_QUADS
  };

  static const struct option longOptions[] = {
      {"help", no_argument, nullptr, 'h'},
      {"no-shadows", no_argument, nullptr, OPT_NO_SHADOWS},
      {"debug-shader", required_argument, nullptr, OPT_DEBUG_SHADER},
      {"list-debug-shaders", no_argument, nullptr, OPT_LIST_DEBUG_SHADERS},
      {"debug-quad", required_argument, nullptr, OPT_DEBUG_QUAD},
      {"list-debug-quads", no_argument, nullptr, OPT_LIST_DEBUG_QUADS},
      {nullptr, 0, nullptr, 0}};

  optind = 1;
  int opt;
  while ((opt = getopt_long(argc, argv, "h", longOptions, nullptr)) != -1) {
    switch (opt) {
    case 'h':
      PrintUsage(progName);
      config.shouldExit = true;
      config.exitCode = 0;
      return config;

    case OPT_NO_SHADOWS:
      config.useShadows = false;
      break;

    case OPT_LIST_DEBUG_SHADERS:
      PrintDebugShaders();
      config.shouldExit = true;
      config.exitCode = 0;
      return config;

    case OPT_LIST_DEBUG_QUADS:
      PrintDebugQuads();
      config.shouldExit = true;
      config.exitCode = 0;
      return config;

    case OPT_DEBUG_SHADER: {
      const DebugShaderInfo *matched = nullptr;
      for (const auto &info : GetDebugShaders()) {
        if (std::string(optarg) == info.name) {
          matched = &info;
          break;
        }
      }
      if (!matched) {
        std::cerr << "Error: unknown debug shader '" << optarg << "'.\n";
        PrintDebugShaders();
        config.shouldExit = true;
        config.exitCode = 1;
        return config;
      }
      config.debugShader = matched;
      break;
    }

    case OPT_DEBUG_QUAD: {
      const DebugQuadInfo *matched = nullptr;
      for (const auto &info : GetDebugQuads()) {
        if (std::string(optarg) == info.name) {
          matched = &info;
          break;
        }
      }
      if (!matched) {
        std::cerr << "Error: unknown debug quad '" << optarg << "'.\n";
        PrintDebugQuads();
        config.shouldExit = true;
        config.exitCode = 1;
        return config;
      }
      config.debugQuad = matched;
      break;
    }

    case '?':
    default:
      std::cerr << "Run '" << progName << " --help' for usage.\n";
      config.shouldExit = true;
      config.exitCode = 1;
      return config;
    }
  }

  if (optind < argc) {
    std::cerr << "Error: unexpected positional argument '" << argv[optind]
              << "'\n"
              << "Run '" << progName << " --help' for usage.\n";
    config.shouldExit = true;
    config.exitCode = 1;
    return config;
  }

  if (!config.useShadows &&
      ((config.debugShader && config.debugShader->requiresShadows) ||
       (config.debugQuad && config.debugQuad->requiresShadows))) {
    std::cerr << "Error: --no-shadows cannot be combined with";
    if (config.debugShader && config.debugShader->requiresShadows) {
      std::cerr << " --debug-shader " << config.debugShader->name;
    }
    if (config.debugQuad && config.debugQuad->requiresShadows) {
      std::cerr << " --debug-quad " << config.debugQuad->name;
    }
    std::cerr << " (requires shadows).\n";
    config.shouldExit = true;
    config.exitCode = 1;
    return config;
  }

  return config;
}

inline void PrintActiveConfig(const AppConfig &config) {
  const char *shaderName =
      config.debugShader ? config.debugShader->name : "default";
  const char *shaderPath = config.debugShader ? config.debugShader->fragmentPath
                                              : "shaders/scene/scene.frag";
  const char *quadName = config.debugQuad ? config.debugQuad->name : "none";

  std::cout << "[Config] shadows=" << (config.useShadows ? "on" : "off")
            << ", shader=" << shaderName << " (" << shaderPath << ")"
            << ", debug-quad=" << quadName << std::endl;
}

#endif // CLI_H
