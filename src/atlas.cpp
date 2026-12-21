#include "atlas.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "game.h"
#include "hook.h"

namespace atlas {
namespace {

struct Rect {
  int x, y, w, h, flag;
};

using RepackFn = char(__fastcall*)();
using PackFn = int(__fastcall*)(int64_t packer, int count, Rect* rects, int width, int height, uint8_t flag);
using PlaceFn = void(__fastcall*)(int64_t packer, unsigned index, uint8_t flag);

constexpr float kFillLimit = 0.5f;  // Largest share of the atlas to fill.

int Multiple8(float v) { return std::max(8, static_cast<int>(v) & ~7); }

// Caps each live window at its creation size.
char __fastcall OnRepack() {
  uintptr_t pool = game::Base() + game::kWindowPool;
  uintptr_t end = pool + game::kWindowSize * game::kWindowCount;
  uintptr_t window = game::At<uintptr_t>(game::kWindowList);
  for (int i = 0; i < game::kWindowCount && window >= pool && window < end; ++i) {
    auto nominalW = *reinterpret_cast<int*>(window + game::kWindowNominalW);
    auto nominalH = *reinterpret_cast<int*>(window + game::kWindowNominalH);
    auto& w = *reinterpret_cast<int*>(window + game::kWindowCurrentW);
    auto& h = *reinterpret_cast<int*>(window + game::kWindowCurrentH);
    if (nominalW > 0 && w > nominalW) w = nominalW;
    if (nominalH > 0 && h > nominalH) h = nominalH;
    window = *reinterpret_cast<uintptr_t*>(window);
  }
  return reinterpret_cast<RepackFn>(game::Base() + game::kAtlasRepack)();
}

// Scales the rects down to fit the atlas.
int __fastcall OnPack(int64_t packer, int count, Rect* rects, int width, int height, uint8_t flag) {
  if (rects && count > 0 && width > 0 && height > 0) {
    float area = 0.0f;
    for (int i = 0; i < count; ++i) area += static_cast<float>(rects[i].w) * static_cast<float>(rects[i].h);
    float scale = 1.0f;
    float limit = kFillLimit * static_cast<float>(width) * static_cast<float>(height);
    if (area > limit && area > 0.0f) scale = std::sqrt(limit / area);
    for (int i = 0; i < count; ++i) {
      Rect& r = rects[i];
      float s = scale;
      if (count > 1) {  // Caps each side at three quarters of the atlas.
        s = std::min(s, 0.75f * static_cast<float>(width) / std::max(1, r.w));
        s = std::min(s, 0.75f * static_cast<float>(height) / std::max(1, r.h));
      }
      if (s < 1.0f) {
        r.w = Multiple8(static_cast<float>(r.w) * s);
        r.h = Multiple8(static_cast<float>(r.h) * s);
      }
    }
  }
  return reinterpret_cast<PackFn>(game::Base() + game::kAtlasPack)(packer, count, rects, width, height, flag);
}

// Stops the packer before its node list overflows.
void __fastcall OnPlace(int64_t packer, unsigned index, uint8_t flag) {
  if (*reinterpret_cast<int*>(packer + game::kPackerNodes) >= game::kPackerNodeLimit - 8) {
    *reinterpret_cast<int*>(packer + game::kPackerPlaced) = *reinterpret_cast<int*>(packer + game::kPackerCount);
    return;
  }
  reinterpret_cast<PlaceFn>(game::Base() + game::kAtlasPlace)(packer, index, flag);
}

}  // namespace

bool Install() {
  bool ok = hook::Call(game::Base() + game::kAtlasRepackCall, game::Base() + game::kAtlasRepack, reinterpret_cast<void*>(OnRepack));
  ok &= hook::Call(game::Base() + game::kAtlasPackCall, game::Base() + game::kAtlasPack, reinterpret_cast<void*>(OnPack));
  ok &= hook::Call(game::Base() + game::kAtlasPlaceCall, game::Base() + game::kAtlasPlace, reinterpret_cast<void*>(OnPlace));
  return ok;
}

}  // namespace atlas
