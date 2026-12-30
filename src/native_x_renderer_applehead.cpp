// NativeXRenderer XDK 2.0.20353.0 D3D entry point hooks for Michael Jackson: The Experience

#include <atomic>
#include <cmath>

#include <native_x_renderer/hooks.h>
#include <native_x_renderer/native_x_renderer.h>
#include <rex/memory/mapped_ptr.h>

#include "applehead_gfx_hooks.h"
#include "generated/default/AppleheadReExperience_funcs.h"

namespace {

std::atomic<int> g_yeti_blur_mode{0};
std::atomic<bool> g_yeti_reflections{true};
thread_local bool g_in_hud_2d = false;

bool LooksLikePerspective(const float* m) {
  auto dot3 = [](const float* a, const float* b) {
    return static_cast<double>(a[0]) * b[0] + static_cast<double>(a[1]) * b[1] +
           static_cast<double>(a[2]) * b[2];
  };
  const float* x = m + 0;
  const float* y = m + 4;
  const float* z = m + 8;
  const float* w = m + 12;
  const double ww = dot3(w, w);
  const double xx = dot3(x, x);
  const double yy = dot3(y, y);
  if (!(ww > 1e-8) || !(xx > 1e-8) || !(yy > 1e-8)) {
    return false;
  }
  const double k = dot3(z, w) / ww;
  if (!(k > 0.8 && k < 1.25)) {
    return false;
  }
  double residual = 0.0;
  for (int i = 0; i < 3; ++i) {
    const double d = static_cast<double>(z[i]) - k * static_cast<double>(w[i]);
    residual += d * d;
  }
  if (residual > 0.0025 * ww) {
    return false;
  }
  const double aspect_ratio = std::sqrt(xx / yy);
  return aspect_ratio > 0.48 && aspect_ratio < 0.65;
}

int Detect16x9Perspective(const float m[16]) {
  if (LooksLikePerspective(m)) {
    return 1;
  }
  float mt[16];
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      mt[r * 4 + c] = m[c * 4 + r];
    }
  }
  if (LooksLikePerspective(mt)) {
    return 2;
  }
  return 0;
}

}  // namespace

namespace applehead::gfx {

void SetYetiBlurMode(YetiBlurMode mode) {
  g_yeti_blur_mode.store(static_cast<int>(mode), std::memory_order_relaxed);
}

YetiBlurMode GetYetiBlurMode() {
  return static_cast<YetiBlurMode>(g_yeti_blur_mode.load(std::memory_order_relaxed));
}

void SetYetiReflectionsEnabled(bool enabled) {
  g_yeti_reflections.store(enabled, std::memory_order_relaxed);
}

bool GetYetiReflectionsEnabled() {
  return g_yeti_reflections.load(std::memory_order_relaxed);
}

}  // namespace applehead::gfx

// Draws
NATIVE_X_RENDERER_HOOK(825785A8, DrawIndexedVertices)
NATIVE_X_RENDERER_HOOK(82578190, DrawVertices)
NATIVE_X_RENDERER_HOOK(82577B68, DrawVerticesUP)
NATIVE_X_RENDERER_HOOK(825776A8, BeginVertices)
NATIVE_X_RENDERER_HOOK(82577BB0, BeginIndexedVertices)

// Render targets, clears, resolves, tiling
NATIVE_X_RENDERER_HOOK(82570478, SetRenderTarget)
NATIVE_X_RENDERER_HOOK(825707C8, SetDepthStencilSurface)
NATIVE_X_RENDERER_HOOK(8257EF00, Clear)
NATIVE_X_RENDERER_HOOK(8257EDD8, ClearF)
NATIVE_X_RENDERER_HOOK(8257DC48, Resolve)
NATIVE_X_RENDERER_HOOK(82580168, BeginZPass)
NATIVE_X_RENDERER_HOOK(82580460, EndZPass)
NATIVE_X_RENDERER_HOOK(8257FFF8, SetPredication)
NATIVE_X_RENDERER_HOOK(82570348, SetViewport)

// Direct callers of sub_8257CAF8 (internal ResolveEx) pass destTexture in r8, destPoint in r9,
// level in r10, and [sp+84]/[sp+92] for slice/clearColor. Remap registers for NativeXRenderer;
// calls originating from sub_8257DC48 enter with nested == true and are ignored by OnEnter.
REX_EXTERN(__imp__sub_8257CAF8);
REX_HOOK_RAW(sub_8257CAF8) {
  if (!::native_x_renderer::detail::g_hooks_active) [[likely]] {
    __imp__sub_8257CAF8(ctx, base);
    return;
  }
  auto mapped = ctx;
  mapped.r6.u64 = ctx.r8.u64;
  mapped.r7.u64 = ctx.r9.u64;
  mapped.r8.u64 = ctx.r10.u64;
  mapped.r9.u64 = *rex::memory::GuestPtr<const rex::be_u32*>(base, ctx.r1.u32 + 84u);
  mapped.r10.u64 = *rex::memory::GuestPtr<const rex::be_u32*>(base, ctx.r1.u32 + 92u);
  ::native_x_renderer::detail::Enter(::native_x_renderer::Call::kResolve, mapped, base);
  __imp__sub_8257CAF8(ctx, base);
  ::native_x_renderer::detail::Leave(::native_x_renderer::Call::kResolve, mapped, base);
}

// Shaders, vertex input, textures, constants
NATIVE_X_RENDERER_HOOK(82572948, SetVertexShader)
NATIVE_X_RENDERER_HOOK(82572788, SetPixelShader)
NATIVE_X_RENDERER_HOOK(82572B18, SetVertexDeclaration)
NATIVE_X_RENDERER_HOOK(8256FAF0, SetStreamSource)
NATIVE_X_RENDERER_HOOK(8256FC10, SetIndices)
NATIVE_X_RENDERER_HOOK(8256D2B0, SetTexture)

REX_EXTERN(__imp__sub_825723E0);
REX_HOOK_RAW(sub_825723E0) {
  if (!::native_x_renderer::detail::g_hooks_active) [[likely]] {
    __imp__sub_825723E0(ctx, base);
    return;
  }
  const double af = ::native_x_renderer::AspectFactor();
  if (!g_in_hud_2d && std::abs(af - 1.0) > 0.01 && ctx.r6.u32 == 4u && ctx.r5.u32 != 0u) {
    auto* ptr = ::rex::memory::GuestPtr<::rex::be_f32*>(base, ctx.r5.u32);
    float m[16];
    for (int i = 0; i < 16; ++i) {
      m[i] = static_cast<float>(ptr[i]);
    }
    const int layout = Detect16x9Perspective(m);
    if (layout != 0) {
      const int idx[4] = {
          layout == 1 ? 0 : 0,
          layout == 1 ? 1 : 4,
          layout == 1 ? 2 : 8,
          layout == 1 ? 3 : 12,
      };
      float saved[4];
      const float inv_af = static_cast<float>(1.0 / af);
      for (int k = 0; k < 4; ++k) {
        saved[k] = m[idx[k]];
        ptr[idx[k]] = saved[k] * inv_af;
      }
      ::native_x_renderer::detail::Enter(
          ::native_x_renderer::Call::kSetVertexShaderConstantF, ctx, base);
      __imp__sub_825723E0(ctx, base);
      ::native_x_renderer::detail::Leave(
          ::native_x_renderer::Call::kSetVertexShaderConstantF, ctx, base);
      for (int k = 0; k < 4; ++k) {
        ptr[idx[k]] = saved[k];
      }
      return;
    }
  }
  ::native_x_renderer::detail::Enter(
      ::native_x_renderer::Call::kSetVertexShaderConstantF, ctx, base);
  __imp__sub_825723E0(ctx, base);
  ::native_x_renderer::detail::Leave(
      ::native_x_renderer::Call::kSetVertexShaderConstantF, ctx, base);
}

NATIVE_X_RENDERER_HOOK(825724B8, SetPixelShaderConstantF)

// Resources & cache
NATIVE_X_RENDERER_HOOK(8256C528, TextureLock)
NATIVE_X_RENDERER_HOOK(825882D0, FlushCpuRange)

// Command buffer, GPRs, frame
NATIVE_X_RENDERER_HOOK(8257B860, KickSegment)
NATIVE_X_RENDERER_HOOK(8257B6D8, NewSegment)
NATIVE_X_RENDERER_HOOK(82572CA0, SetShaderGPRAllocation)
NATIVE_X_RENDERER_HOOK(8257F7F0, Present)

// Live Yeti post-process, planar reflections, and 2D HUD aspect-box hooks
REX_EXTERN(__imp__sub_82F897C8);
REX_HOOK_RAW(sub_82F897C8) {
  const int mode = g_yeti_blur_mode.load(std::memory_order_relaxed);
  if (mode == static_cast<int>(applehead::gfx::YetiBlurMode::kOff)) {
    return;
  }
  if (mode == static_cast<int>(applehead::gfx::YetiBlurMode::kReduced) && ctx.r3.u32 != 0u) {
    auto* iter_ptr = ::rex::memory::GuestPtr<::rex::be_u32*>(base, ctx.r3.u32 + 192u);
    const ::rex::u32 orig = *iter_ptr;
    *iter_ptr = 0u;
    __imp__sub_82F897C8(ctx, base);
    *iter_ptr = orig;
    return;
  }
  __imp__sub_82F897C8(ctx, base);
}

REX_EXTERN(__imp__sub_82F89C30);
REX_HOOK_RAW(sub_82F89C30) {
  if (!g_yeti_reflections.load(std::memory_order_relaxed)) {
    return;
  }
  __imp__sub_82F89C30(ctx, base);
}

REX_EXTERN(__imp__sub_82F872C8);
REX_HOOK_RAW(sub_82F872C8) {
  const bool box = ::native_x_renderer::Renders() &&
                   std::abs(::native_x_renderer::AspectFactor() - 1.0) > 0.01;
  if (box) {
    g_in_hud_2d = true;
    ::native_x_renderer::SetGameAspectBox(true);
  }
  __imp__sub_82F872C8(ctx, base);
  if (box) {
    ::native_x_renderer::SetGameAspectBox(false);
    g_in_hud_2d = false;
  }
}

REX_EXTERN(__imp__sub_82F812A8);
REX_HOOK_RAW(sub_82F812A8) {
  const bool box = ::native_x_renderer::Renders() &&
                   std::abs(::native_x_renderer::AspectFactor() - 1.0) > 0.01;
  if (box) {
    g_in_hud_2d = true;
    ::native_x_renderer::SetGameAspectBox(true);
  }
  __imp__sub_82F812A8(ctx, base);
  if (box) {
    ::native_x_renderer::SetGameAspectBox(false);
    g_in_hud_2d = false;
  }
}
