// Implements the handful of exported OpenVR entry points that openvr.h's
// inline helpers call, by forwarding to the libopenvr_api.so (Windows:
// openvr_api.dll, found through openvrpaths.vrpath) shipped with the installed
// SteamVR. This way FrameHands never bundles a Valve binary and always
// matches the runtime's ABI.

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include <openvr.h>

namespace {

void* g_lib = nullptr;
bool g_tried = false;

#ifdef _WIN32
// The first "runtime" folder in %LOCALAPPDATA%\openvr\openvrpaths.vrpath (SteamVR keeps it there), "" if none.
std::string steamvr_runtime() {
  const char* la = std::getenv("LOCALAPPDATA");
  if (!la) return "";
  std::ifstream f(std::string(la) + "\\openvr\\openvrpaths.vrpath");
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string t = ss.str();
  size_t p = t.find("\"runtime\"");
  if (p == std::string::npos) return "";
  p = t.find('"', t.find('[', p) + 1);
  if (p == std::string::npos) return "";
  std::string out;
  for (size_t i = p + 1; i < t.size() && t[i] != '"'; ++i) {
    if (t[i] == '\\' && i + 1 < t.size()) ++i;  // JSON escapes: \\ -> \ (enough for paths)
    out += t[i];
  }
  return out;
}

void* load_lib() {
  if (g_tried) return g_lib;
  g_tried = true;
  const char* env = std::getenv("FRAMEHANDS_OPENVR_LIB");
  const std::string rt = steamvr_runtime();
  const std::string candidates[] = {
      env ? env : "",
      rt.empty() ? "" : rt + "\\bin\\win64\\openvr_api.dll",
      "C:\\Program Files (x86)\\Steam\\steamapps\\common\\SteamVR\\bin\\win64\\openvr_api.dll",
  };
  for (const std::string& path : candidates) {
    if (path.empty()) continue;
    g_lib = reinterpret_cast<void*>(LoadLibraryExA(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH));
    if (g_lib) {
      std::fprintf(stderr, "[framehands] using %s\n", path.c_str());
      return g_lib;
    }
  }
  std::fprintf(stderr, "[framehands] openvr_api.dll not found (set FRAMEHANDS_OPENVR_LIB)\n");
  return nullptr;
}

template <typename F>
F sym(const char* name) {
  void* lib = load_lib();
  return lib ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib), name))) : nullptr;
}
#else
void* load_lib() {
  if (g_tried) return g_lib;
  g_tried = true;
  std::string home = std::getenv("HOME") ? std::getenv("HOME") : "";
  const std::string candidates[] = {
      std::getenv("FRAMEHANDS_OPENVR_LIB") ? std::getenv("FRAMEHANDS_OPENVR_LIB") : "",
      "/opt/steamvr/bin/linuxarm64/libopenvr_api.so",
      home + "/.steam/steam/steamapps/common/SteamVR/bin/linuxarm64/libopenvr_api.so",
      home + "/.local/share/Steam/steamapps/common/SteamVR/bin/linuxarm64/libopenvr_api.so",
      home + "/.steam/steam/steamapps/common/SteamVR/bin/linux64/libopenvr_api.so",
      home + "/.local/share/Steam/steamapps/common/SteamVR/bin/linux64/libopenvr_api.so",
      "libopenvr_api.so",
  };
  for (const std::string& path : candidates) {
    if (path.empty()) continue;
    g_lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (g_lib) {
      std::fprintf(stderr, "[framehands] using %s\n", path.c_str());
      return g_lib;
    }
  }
  std::fprintf(stderr, "[framehands] libopenvr_api.so not found (set FRAMEHANDS_OPENVR_LIB)\n");
  return nullptr;
}

template <typename F>
F sym(const char* name) {
  void* lib = load_lib();
  return lib ? reinterpret_cast<F>(dlsym(lib, name)) : nullptr;
}
#endif

}  // namespace

namespace vr {

uint32_t VR_InitInternal2(EVRInitError* err, EVRApplicationType type, const char* startup) {
  auto f = sym<uint32_t (*)(EVRInitError*, EVRApplicationType, const char*)>("VR_InitInternal2");
  if (!f) {
    if (err) *err = VRInitError_Init_InstallationNotFound;
    return 0;
  }
  return f(err, type, startup);
}

void VR_ShutdownInternal() {
  if (auto f = sym<void (*)()>("VR_ShutdownInternal")) f();
}

void* VR_GetGenericInterface(const char* version, EVRInitError* err) {
  auto f = sym<void* (*)(const char*, EVRInitError*)>("VR_GetGenericInterface");
  if (!f) {
    if (err) *err = VRInitError_Init_InstallationNotFound;
    return nullptr;
  }
  return f(version, err);
}

bool VR_IsInterfaceVersionValid(const char* version) {
  auto f = sym<bool (*)(const char*)>("VR_IsInterfaceVersionValid");
  return f && f(version);
}

uint32_t VR_GetInitToken() {
  auto f = sym<uint32_t (*)()>("VR_GetInitToken");
  return f ? f() : 0;
}

const char* VR_GetVRInitErrorAsEnglishDescription(EVRInitError error) {
  auto f = sym<const char* (*)(EVRInitError)>("VR_GetVRInitErrorAsEnglishDescription");
  return f ? f(error) : "OpenVR runtime not found";
}

}  // namespace vr
