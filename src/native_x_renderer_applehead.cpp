#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

#include <native_x_renderer/hooks.h>
#include <native_x_renderer/native_x_renderer.h>
#include <rex/memory/mapped_ptr.h>

#include "applehead_gfx_hooks.h"
#include "generated/default/AppleheadReExperience_funcs.h"

namespace {

std::atomic<int> g_yeti_blur_mode{0};
std::atomic<bool> g_yeti_reflections{true};
std::atomic<int> g_yeti_particle_mode{2};

std::atomic<bool> g_freecam_enabled{false};
std::atomic<bool> g_freecam_hide_hud{false};
std::mutex g_freecam_mtx;
applehead::gfx::FreeCameraSnapshot g_freecam_state{};

thread_local bool g_in_hud_2d = false;

constexpr float kDegToRad = 0.01745329251994329577f;

double Dot3(const float* a, const float* b) {
  return static_cast<double>(a[0]) * b[0] + static_cast<double>(a[1]) * b[1] +
         static_cast<double>(a[2]) * b[2];
}

bool LooksLikePerspective(const float* m) {
  const float* x = m + 0;
  const float* y = m + 4;
  const float* z = m + 8;
  const float* w = m + 12;
  const double ww = Dot3(w, w);
  const double xx = Dot3(x, x);
  const double yy = Dot3(y, y);
  if (!(ww > 1e-8) || !(xx > 1e-8) || !(yy > 1e-8)) {
    return false;
  }
  const double k = Dot3(z, w) / ww;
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

void ApplyFreeCamAndAspectToRows(float rows[16], double af,
                                 const applehead::gfx::FreeCameraSnapshot& fc) {
  const float* x = rows + 0;
  const float* y = rows + 4;
  const float* z = rows + 8;
  const float* w = rows + 12;
  const double ww = Dot3(w, w);
  if (!(ww > 1e-8)) {
    return;
  }
  const double sx = std::sqrt(Dot3(x, x) / ww);
  const double sy = std::sqrt(Dot3(y, y) / ww);
  if (!(sx > 1e-6) || !(sy > 1e-6)) {
    return;
  }
  const double a = Dot3(z, w) / ww;
  const double b = static_cast<double>(z[3]) - a * static_cast<double>(w[3]);

  double u0[4];
  double u1[4];
  double u2[4];
  double u3[4];
  for (int i = 0; i < 4; ++i) {
    u0[i] = static_cast<double>(x[i]) / sx;
    u1[i] = static_cast<double>(y[i]) / sy;
    u2[i] = static_cast<double>(w[i]);
    if (std::abs(b) > 1e-5) {
      u3[i] = (static_cast<double>(z[i]) - a * static_cast<double>(w[i])) / b;
    } else {
      u3[i] = (i == 3) ? 1.0 : 0.0;
    }
  }

  const double cy = std::cos(static_cast<double>(fc.yaw_deg) * kDegToRad);
  const double syaw = std::sin(static_cast<double>(fc.yaw_deg) * kDegToRad);
  const double cp = std::cos(static_cast<double>(fc.pitch_deg) * kDegToRad);
  const double sp = std::sin(static_cast<double>(fc.pitch_deg) * kDegToRad);
  const double cr = std::cos(static_cast<double>(fc.roll_deg) * kDegToRad);
  const double sr = std::sin(static_cast<double>(fc.roll_deg) * kDegToRad);

  const double fov = std::clamp(static_cast<double>(fc.fov_scale), 0.30, 1.80);
  const double sx_out = sx / (fov * (af > 0.05 ? af : 1.0));
  const double sy_out = sy / fov;

  for (int i = 0; i < 4; ++i) {
    const double tx = u0[i] - static_cast<double>(fc.pos_x) * u3[i];
    const double ty = u1[i] - static_cast<double>(fc.pos_y) * u3[i];
    const double tz = u2[i] - static_cast<double>(fc.pos_z) * u3[i];

    const double rx1 = cy * tx - syaw * tz;
    const double rz1 = syaw * tx + cy * tz;

    const double ry2 = cp * ty - sp * rz1;
    const double rz2 = sp * ty + cp * rz1;

    const double rx3 = cr * rx1 - sr * ry2;
    const double ry3 = sr * rx1 + cr * ry2;

    rows[0 + i] = static_cast<float>(sx_out * rx3);
    rows[4 + i] = static_cast<float>(sy_out * ry3);
    rows[8 + i] = static_cast<float>(a * rz2 + b * u3[i]);
    rows[12 + i] = static_cast<float>(rz2);
  }
}

}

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

void SetYetiParticleMode(YetiParticleMode mode) {
  g_yeti_particle_mode.store(static_cast<int>(mode), std::memory_order_relaxed);
}

YetiParticleMode GetYetiParticleMode() {
  return static_cast<YetiParticleMode>(g_yeti_particle_mode.load(std::memory_order_relaxed));
}

void SetFreeCameraEnabled(bool enabled) {
  g_freecam_enabled.store(enabled, std::memory_order_release);
  std::lock_guard<std::mutex> lk(g_freecam_mtx);
  g_freecam_state.enabled = enabled;
  if (!enabled) {
    g_freecam_hide_hud.store(false, std::memory_order_release);
    g_freecam_state.hide_hud = false;
  }
}

bool IsFreeCameraEnabled() {
  return g_freecam_enabled.load(std::memory_order_acquire);
}

void SetFreeCameraHideHud(bool hide_hud) {
  g_freecam_hide_hud.store(hide_hud, std::memory_order_release);
  std::lock_guard<std::mutex> lk(g_freecam_mtx);
  g_freecam_state.hide_hud = hide_hud;
}

bool IsFreeCameraHideHud() {
  return g_freecam_hide_hud.load(std::memory_order_acquire);
}

void ResetFreeCamera() {
  std::lock_guard<std::mutex> lk(g_freecam_mtx);
  const bool en = g_freecam_state.enabled;
  const bool hh = g_freecam_state.hide_hud;
  g_freecam_state = {};
  g_freecam_state.enabled = en;
  g_freecam_state.hide_hud = hh;
  g_freecam_state.fov_scale = 1.0f;
}

void StepFreeCamera(float forward_cm, float right_cm, float up_cm, float yaw_delta_deg,
                    float pitch_delta_deg, float roll_delta_deg, float fov_delta) {
  std::lock_guard<std::mutex> lk(g_freecam_mtx);
  g_freecam_state.yaw_deg += yaw_delta_deg;
  while (g_freecam_state.yaw_deg > 180.0f) g_freecam_state.yaw_deg -= 360.0f;
  while (g_freecam_state.yaw_deg < -180.0f) g_freecam_state.yaw_deg += 360.0f;
  g_freecam_state.pitch_deg =
      std::clamp(g_freecam_state.pitch_deg + pitch_delta_deg, -85.0f, 85.0f);
  g_freecam_state.roll_deg =
      std::clamp(g_freecam_state.roll_deg + roll_delta_deg, -75.0f, 75.0f);
  g_freecam_state.fov_scale =
      std::clamp(g_freecam_state.fov_scale + fov_delta, 0.35f, 1.65f);

  const float yaw = g_freecam_state.yaw_deg * kDegToRad;
  const float pitch = g_freecam_state.pitch_deg * kDegToRad;
  const float cy = std::cos(yaw);
  const float sy = std::sin(yaw);
  const float cp = std::cos(pitch);
  const float sp = std::sin(pitch);

  const float fwd_x = sy * cp;
  const float fwd_y = sp;
  const float fwd_z = cy * cp;
  const float rgt_x = cy;
  const float rgt_z = -sy;

  g_freecam_state.pos_x += forward_cm * fwd_x + right_cm * rgt_x;
  g_freecam_state.pos_y += forward_cm * fwd_y + up_cm;
  g_freecam_state.pos_z += forward_cm * fwd_z + right_cm * rgt_z;
}

FreeCameraSnapshot GetFreeCameraSnapshot() {
  std::lock_guard<std::mutex> lk(g_freecam_mtx);
  g_freecam_state.enabled = g_freecam_enabled.load(std::memory_order_relaxed);
  g_freecam_state.hide_hud = g_freecam_hide_hud.load(std::memory_order_relaxed);
  return g_freecam_state;
}

}

NATIVE_X_RENDERER_HOOK(825785A8, DrawIndexedVertices)
NATIVE_X_RENDERER_HOOK(82578190, DrawVertices)
NATIVE_X_RENDERER_HOOK(82577B68, DrawVerticesUP)
NATIVE_X_RENDERER_HOOK(825776A8, BeginVertices)
NATIVE_X_RENDERER_HOOK(82577BB0, BeginIndexedVertices)

NATIVE_X_RENDERER_HOOK(82570478, SetRenderTarget)
NATIVE_X_RENDERER_HOOK(825707C8, SetDepthStencilSurface)
NATIVE_X_RENDERER_HOOK(8257EF00, Clear)
NATIVE_X_RENDERER_HOOK(8257EDD8, ClearF)
NATIVE_X_RENDERER_HOOK(8257DC48, Resolve)
NATIVE_X_RENDERER_HOOK(82580168, BeginZPass)
NATIVE_X_RENDERER_HOOK(82580460, EndZPass)
NATIVE_X_RENDERER_HOOK(8257FFF8, SetPredication)
NATIVE_X_RENDERER_HOOK(82570348, SetViewport)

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
  const bool freecam = g_freecam_enabled.load(std::memory_order_relaxed);
  if (!g_in_hud_2d && (freecam || std::abs(af - 1.0) > 0.01) && ctx.r6.u32 == 4u &&
      ctx.r5.u32 != 0u) {
    auto* ptr = ::rex::memory::GuestPtr<::rex::be_f32*>(base, ctx.r5.u32);
    float m[16];
    for (int i = 0; i < 16; ++i) {
      m[i] = static_cast<float>(ptr[i]);
    }
    const int layout = Detect16x9Perspective(m);
    if (layout != 0) {
      if (freecam) {
        const auto fc = applehead::gfx::GetFreeCameraSnapshot();
        float rows[16];
        if (layout == 1) {
          for (int i = 0; i < 16; ++i) rows[i] = m[i];
        } else {
          for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) rows[r * 4 + c] = m[c * 4 + r];
          }
        }
        ApplyFreeCamAndAspectToRows(rows, af, fc);
        for (int r = 0; r < 4; ++r) {
          for (int c = 0; c < 4; ++c) {
            ptr[r * 4 + c] = (layout == 1) ? rows[r * 4 + c] : rows[c * 4 + r];
          }
        }
        ::native_x_renderer::detail::Enter(
            ::native_x_renderer::Call::kSetVertexShaderConstantF, ctx, base);
        __imp__sub_825723E0(ctx, base);
        ::native_x_renderer::detail::Leave(
            ::native_x_renderer::Call::kSetVertexShaderConstantF, ctx, base);
        for (int i = 0; i < 16; ++i) {
          ptr[i] = m[i];
        }
        return;
      }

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

NATIVE_X_RENDERER_HOOK(8256C528, TextureLock)
NATIVE_X_RENDERER_HOOK(825882D0, FlushCpuRange)

NATIVE_X_RENDERER_HOOK(8257B860, KickSegment)
NATIVE_X_RENDERER_HOOK(8257B6D8, NewSegment)
NATIVE_X_RENDERER_HOOK(82572CA0, SetShaderGPRAllocation)
NATIVE_X_RENDERER_HOOK(8257F7F0, Present)

REX_EXTERN(__imp__sub_82F897C8);
REX_HOOK_RAW(sub_82F897C8) {
  const int mode = g_yeti_blur_mode.load(std::memory_order_relaxed);
  if (mode == static_cast<int>(applehead::gfx::YetiBlurMode::kOff) ||
      mode == static_cast<int>(applehead::gfx::YetiBlurMode::kNoPostFx)) {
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

REX_EXTERN(__imp__sub_82F80388);
REX_HOOK_RAW(sub_82F80388) {
  const int mode = g_yeti_blur_mode.load(std::memory_order_relaxed);
  if (mode == static_cast<int>(applehead::gfx::YetiBlurMode::kNoPostFx)) {
    return;
  }
  __imp__sub_82F80388(ctx, base);
}

REX_EXTERN(__imp__sub_82F89C30);
REX_HOOK_RAW(sub_82F89C30) {
  if (!g_yeti_reflections.load(std::memory_order_relaxed)) {
    return;
  }
  __imp__sub_82F89C30(ctx, base);
}

REX_EXTERN(__imp__sub_82F8B9C0);
REX_HOOK_RAW(sub_82F8B9C0) {
  const int pmode = g_yeti_particle_mode.load(std::memory_order_relaxed);
  const int bmode = g_yeti_blur_mode.load(std::memory_order_relaxed);
  if (pmode <= static_cast<int>(applehead::gfx::YetiParticleMode::kReduced) ||
      bmode == static_cast<int>(applehead::gfx::YetiBlurMode::kNoPostFx)) {
    return;
  }
  __imp__sub_82F8B9C0(ctx, base);
}

REX_EXTERN(__imp__sub_82F858D8);
REX_HOOK_RAW(sub_82F858D8) {
  if (ctx.lr == 0x82F8D40Cu && ctx.r3.u32 >= 0x10000u && ctx.r3.u32 < 0xF0000000u) {
    const int pmode = g_yeti_particle_mode.load(std::memory_order_relaxed);
    if (pmode == static_cast<int>(applehead::gfx::YetiParticleMode::kOff)) {
      return;
    }
    if (pmode == static_cast<int>(applehead::gfx::YetiParticleMode::kReduced)) {
      auto* hdr_ptr = ::rex::memory::GuestPtr<::rex::be_u32*>(base, ctx.r3.u32);
      const ::rex::u32 orig_hdr = *hdr_ptr;
      const ::rex::u32 count = orig_hdr >> 3u;
      if (count > 1u) {
        *hdr_ptr = ((count / 2u) << 3u) | (orig_hdr & 7u);
        __imp__sub_82F858D8(ctx, base);
        *hdr_ptr = orig_hdr;
        return;
      }
    }
  }
  __imp__sub_82F858D8(ctx, base);
}

REX_EXTERN(__imp__sub_82F872C8);
REX_HOOK_RAW(sub_82F872C8) {
  if (g_freecam_enabled.load(std::memory_order_relaxed) &&
      g_freecam_hide_hud.load(std::memory_order_relaxed)) {
    return;
  }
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
  if (g_freecam_enabled.load(std::memory_order_relaxed) &&
      g_freecam_hide_hud.load(std::memory_order_relaxed)) {
    return;
  }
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
