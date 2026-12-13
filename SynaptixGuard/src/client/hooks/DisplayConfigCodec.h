#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace Hooks {
namespace D3D {

enum class CodecDisplayMode : uint8_t {
  Windowed = 0,
  Borderless = 1,
  Fullscreen = 2
};

struct ProtectedDisplayConfig {
  uint8_t version = 1;
  CodecDisplayMode mode = CodecDisplayMode::Windowed;
  uint32_t width = 1920;
  uint32_t height = 1080;
  float renderScale = 1.0f;
  float uiScale = 1.0f;
  std::string jsonTail;
};

inline float ClampFloatRange(float v, float lo, float hi, float defVal) {
  if (!std::isfinite(v))
    return defVal;
  return (std::max)(lo, (std::min)(v, hi));
}

// Parses both legacy SRC1 (13-byte header + JSON) and SRC2 (21-byte header + JSON).
inline bool ParseProtectedDisplayBlob(const uint8_t *data, size_t len, ProtectedDisplayConfig &out) {
  if (!data || len < 14 || len > 65536)
    return false;

  const bool isSrc1 = (std::memcmp(data, "SRC1", 4) == 0);
  const bool isSrc2 = (std::memcmp(data, "SRC2", 4) == 0);
  if (!isSrc1 && !isSrc2)
    return false;
  if (data[4] > 2)
    return false;

  uint32_t w = 0, h = 0;
  std::memcpy(&w, data + 5, 4);
  std::memcpy(&h, data + 9, 4);
  if (w < 640 || w > 7680 || h < 480 || h > 4320)
    return false;

  out.mode = static_cast<CodecDisplayMode>(data[4]);
  out.width = w;
  out.height = h;

  if (isSrc1) {
    out.version = 1;
    out.renderScale = 1.0f;
    out.uiScale = 1.0f;
    out.jsonTail.assign(reinterpret_cast<const char *>(data + 13), len - 13);
    return true;
  }

  if (len < 22)
    return false;

  float rs = 1.0f, us = 1.0f;
  std::memcpy(&rs, data + 13, 4);
  std::memcpy(&us, data + 17, 4);
  out.version = 2;
  out.renderScale = ClampFloatRange(rs, 0.5f, 2.0f, 1.0f);
  out.uiScale = ClampFloatRange(us, 0.75f, 2.0f, 1.0f);
  out.jsonTail.assign(reinterpret_cast<const char *>(data + 21), len - 21);
  return true;
}

inline void EncodeSrc2Blob(const ProtectedDisplayConfig &cfg, std::vector<uint8_t> &out) {
  const float rs = ClampFloatRange(cfg.renderScale, 0.5f, 2.0f, 1.0f);
  const float us = ClampFloatRange(cfg.uiScale, 0.75f, 2.0f, 1.0f);
  out.clear();
  out.reserve(21 + cfg.jsonTail.size());
  out.push_back('S');
  out.push_back('R');
  out.push_back('C');
  out.push_back('2');
  out.push_back(static_cast<uint8_t>(cfg.mode));
  const uint8_t *wp = reinterpret_cast<const uint8_t *>(&cfg.width);
  const uint8_t *hp = reinterpret_cast<const uint8_t *>(&cfg.height);
  const uint8_t *rp = reinterpret_cast<const uint8_t *>(&rs);
  const uint8_t *up = reinterpret_cast<const uint8_t *>(&us);
  out.insert(out.end(), wp, wp + 4);
  out.insert(out.end(), hp, hp + 4);
  out.insert(out.end(), rp, rp + 4);
  out.insert(out.end(), up, up + 4);
  out.insert(out.end(), cfg.jsonTail.begin(), cfg.jsonTail.end());
}

inline void UpsertJsonScalarField(std::string &json, const char *key, const std::string &valueLiteral) {
  if (!key || !*key)
    return;
  const std::string needle = std::string("\"") + key + "\"";
  const size_t keyPos = json.find(needle);
  if (keyPos != std::string::npos) {
    const size_t colon = json.find(':', keyPos + needle.size());
    if (colon != std::string::npos) {
      size_t valStart = colon + 1;
      while (valStart < json.size() && (json[valStart] == ' ' || json[valStart] == '\t'))
        ++valStart;
      size_t valEnd = valStart;
      if (valStart < json.size() && json[valStart] == '"') {
        valEnd = json.find('"', valStart + 1);
        if (valEnd != std::string::npos)
          ++valEnd;
      } else {
        while (valEnd < json.size() && json[valEnd] != ',' && json[valEnd] != '}' &&
               json[valEnd] != ' ' && json[valEnd] != '\r' && json[valEnd] != '\n') {
          ++valEnd;
        }
      }
      if (valEnd >= valStart) {
        json.replace(valStart, valEnd - valStart, valueLiteral);
        return;
      }
    }
  }
  const size_t closeBrace = json.rfind('}');
  if (closeBrace != std::string::npos) {
    const bool hasContent = json.find(':') != std::string::npos && json.find(':') < closeBrace;
    const std::string insertion = (hasContent ? "," : "") + needle + ":" + valueLiteral;
    json.insert(closeBrace, insertion);
  }
}

inline const char *CodecDisplayModeName(CodecDisplayMode mode) {
  switch (mode) {
    case CodecDisplayMode::Borderless: return "borderless";
    case CodecDisplayMode::Fullscreen: return "fullscreen";
    default: return "windowed";
  }
}

inline std::string SyncOptionValuesIntoJson(std::string json, int textureDetail, int dynLight,
                                            int bboShasi, int shadowDetail, bool detailTex,
                                            float gammaVal, bool soundOn, bool musicOn,
                                            float renderScale, float uiScale,
                                            uint32_t width = 1920, uint32_t height = 1080,
                                            CodecDisplayMode mode = CodecDisplayMode::Windowed,
                                            bool mouseAccel = true, bool vsync = false) {
  if (json.empty() || json.find('{') == std::string::npos ||
      json.find("\"detail\"") == std::string::npos) {
    char skel[512]{};
    std::snprintf(
        skel, sizeof(skel),
        "{\"width\":%u,\"height\":%u,\"displayMode\":\"%s\","
        "\"detail\":{\"texture\":0,\"light\":0,\"glow\":0,\"shadow\":0,\"detailTexture\":true},"
        "\"gammaStep\":10,\"adapter\":\"\",\"sound\":true,\"music\":true,"
        "\"mouseAccel\":%s,\"vsync\":%s,\"renderScale\":1.000,\"uiScale\":1.000}",
        width ? width : 1920u, height ? height : 1080u, CodecDisplayModeName(mode),
        mouseAccel ? "true" : "false", vsync ? "true" : "false");
    json = skel;
  }
  const int gammaStep = (std::max)(8, (std::min)(18, static_cast<int>(std::lround(gammaVal * 10.0f))));
  char rsBuf[32]{}, usBuf[32]{};
  std::snprintf(rsBuf, sizeof(rsBuf), "%.3f", ClampFloatRange(renderScale, 0.5f, 2.0f, 1.0f));
  std::snprintf(usBuf, sizeof(usBuf), "%.3f", ClampFloatRange(uiScale, 0.75f, 2.0f, 1.0f));

  UpsertJsonScalarField(json, "texture", std::to_string((std::max)(0, (std::min)(3, textureDetail))));
  UpsertJsonScalarField(json, "light", std::to_string((std::max)(0, (std::min)(3, dynLight))));
  UpsertJsonScalarField(json, "glow", std::to_string((std::max)(0, (std::min)(2, bboShasi))));
  UpsertJsonScalarField(json, "shadow", std::to_string((std::max)(0, (std::min)(3, shadowDetail))));
  UpsertJsonScalarField(json, "detailTexture", detailTex ? "true" : "false");
  UpsertJsonScalarField(json, "gammaStep", std::to_string(gammaStep));
  UpsertJsonScalarField(json, "sound", soundOn ? "true" : "false");
  UpsertJsonScalarField(json, "music", musicOn ? "true" : "false");
  UpsertJsonScalarField(json, "renderScale", rsBuf);
  UpsertJsonScalarField(json, "uiScale", usBuf);
  return json;
}

} // namespace D3D
} // namespace Hooks
