#pragma once

namespace applehead::gfx {

enum class YetiBlurMode : int {
  kOriginal = 0,
  kReduced = 1,
  kOff = 2,
};

void SetYetiBlurMode(YetiBlurMode mode);
YetiBlurMode GetYetiBlurMode();

void SetYetiReflectionsEnabled(bool enabled);
bool GetYetiReflectionsEnabled();

}  // namespace applehead::gfx
