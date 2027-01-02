#pragma once

namespace applehead::gfx {

enum class YetiBlurMode : int {
  kOriginal = 0,
  kReduced = 1,
  kOff = 2,
};

enum class YetiParticleMode : int {
  kOff = 0,
  kReduced = 1,
  kNormal = 2,
  kUltra = 3,
};

struct FreeCameraSnapshot {
  bool enabled = false;
  bool hide_hud = false;
  float pos_x = 0.0f;
  float pos_y = 0.0f;
  float pos_z = 0.0f;
  float yaw_deg = 0.0f;
  float pitch_deg = 0.0f;
  float roll_deg = 0.0f;
  float fov_scale = 1.0f;
};

void SetYetiBlurMode(YetiBlurMode mode);
YetiBlurMode GetYetiBlurMode();

void SetYetiReflectionsEnabled(bool enabled);
bool GetYetiReflectionsEnabled();

void SetYetiParticleMode(YetiParticleMode mode);
YetiParticleMode GetYetiParticleMode();

void SetFreeCameraEnabled(bool enabled);
bool IsFreeCameraEnabled();

void SetFreeCameraHideHud(bool hide_hud);
bool IsFreeCameraHideHud();

void ResetFreeCamera();
void StepFreeCamera(float forward_cm, float right_cm, float up_cm, float yaw_delta_deg,
                    float pitch_delta_deg, float roll_delta_deg, float fov_delta);
FreeCameraSnapshot GetFreeCameraSnapshot();
bool ProjectWorldPointToScreen(float wx, float wy, float wz, float& out_nx, float& out_ny);

}
