#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

#include <rex/ppc/context.h>
#include <rex/types.h>

namespace applehead::shape360 {

struct NativeOptionsCallbacks {
  std::function<std::string()> get_player_name;
  std::function<void()> edit_player_name;
  std::function<bool()> get_fullscreen;
  std::function<void(bool)> set_fullscreen;
  std::function<std::string()> get_resolution_label;
  std::function<void(int)> step_resolution;
  std::function<bool()> get_vsync;
  std::function<void(bool)> set_vsync;
  std::function<std::string()> get_upscaler_label;
  std::function<void(int)> step_upscaler;
  std::function<std::string()> get_postfx_label;
  std::function<void(int)> step_postfx;
  std::function<std::string()> get_particles_label;
  std::function<void(int)> step_particles;
  std::function<bool()> get_photo_mode;
  std::function<void(bool)> set_photo_mode;
  std::function<void()> open_kinect_tuner;
  std::function<bool()> get_mic_enabled;
  std::function<void(bool)> set_mic_enabled;
  std::function<void()> open_advanced_settings;
  std::function<void()> open_recomp_credits;
  std::function<void()> open_native_options;
  std::function<void()> request_exit_game;
  std::function<void()> request_quit_prompt;
};

struct DirectMenuFocusVisual {
  bool visible = false;
  float nx = 0.5f;
  float ny = 0.5f;
  bool is_options_btn = false;
  bool is_back = false;
  bool is_carousel = false;
  bool has_native_glow = false;
  int zone_count = 0;
};

struct DirectMenuInputFrame {
  bool move_up = false;
  bool move_down = false;
  bool move_left = false;
  bool move_right = false;
  bool confirm = false;
  bool back = false;
  bool page_prev = false;
  bool page_next = false;
  bool mouse_moved = false;
  bool mouse_click = false;
  float mouse_nx = 0.5f;
  float mouse_ny = 0.5f;
  float mouse_wheel = 0.0f;
  bool pointer_captured = false;
  bool overlay_open = false;
  bool freecam_active = false;
  bool on_main_menu = false;
};

struct DirectMenuInputFeedback {
  bool focus_moved = false;
  bool confirmed = false;
  bool backed = false;
  bool scrolled = false;
};

void SetNativeOptionsCallbacks(NativeOptionsCallbacks callbacks);
void LoadMenuPatches(const std::filesystem::path& exe_dir,
                     const std::filesystem::path& data_dir);
inline void LoadMenuPatches(const std::filesystem::path& exe_dir) {
  LoadMenuPatches(exe_dir, exe_dir);
}
void SetMenuLanguageCode(const std::string& lang_code);

void OnCircularTriggerUpdatePre(PPCContext& ctx, rex::u8* base, rex::u32 cte_addr, rex::u32 dt);
void OnCircularTriggerUpdatePost(PPCContext& ctx, rex::u8* base, rex::u32 cte_addr, rex::u32 dt);
void OnCircularTriggerRenderPost(PPCContext& ctx, rex::u8* base, rex::u32 cte_addr,
                                 rex::u32 render_pass);
void OnCircularTriggerDeactivatePre(PPCContext& ctx, rex::u8* base, rex::u32 cte_addr);

bool TryApplyLocalizationOverride(PPCContext& ctx, rex::u8* base, rex::u32 out_gear_str,
                                  const std::string& loc_key);
void PostProcessLocalizedString(PPCContext& ctx, rex::u8* base, rex::u32 out_gear_str);
std::string RewriteDynamicPromptText(std::string_view raw_text);
bool RunGearStringToFireWStringHook(PPCContext& ctx, rex::u8* base, rex::u32 out_wstr,
                                    rex::u32 in_gear_str);

bool TryHandleCarouselGetCount(rex::u8* base, rex::u32 carousel_addr, rex::u32& out_count);
bool TryHandleCarouselPopulateSlot(PPCContext& ctx, rex::u8* base, rex::u32 carousel_addr,
                                   rex::u32 slot_idx, rex::u32 item_idx);
bool TryHandleCarouselProcessSelection(PPCContext& ctx, rex::u8* base, rex::u32 carousel_addr);
void OnCarouselSetCenteredSlot(rex::u32 carousel_addr, rex::u32 slot_idx);
bool IsOptionsCarouselActive();
void RequestOptionsCarouselConfirm();
void RequestOriginalCreditsContinue();

void OnFlashGotoAndPlayLabel(rex::u8* base, rex::u32 fh_ptr, rex::u32 cstr_addr);

void OnCircularTriggerZoneEvalPost(PPCContext& ctx, rex::u8* base, rex::u32 zone_addr);
void OnCircularTriggerStateStepPre(PPCContext& ctx, rex::u8* base, rex::u32 st_obj_addr);
void OnAnyCarouselTick(rex::u8* base, rex::u32 carousel_addr);
DirectMenuInputFeedback UpdateDirectMenuInput(const DirectMenuInputFrame& in);
bool IsDirectMenuNavActive();
bool HasActiveDirectMenuBackZone();
void RequestNativeBackNavigation();
DirectMenuFocusVisual GetDirectMenuFocusVisual();

bool IsNativeOpcionesButtonActive();
void SetNativeOpcionesInteraction(bool hovered, float dwell_progress);
void GetNativeOpcionesScreenCenter(float& out_nx, float& out_ny);
bool IsPointOverNativeOpciones(float cursor_nx, float cursor_ny);
bool TryClickNativeMainMenuButton(float cursor_nx, float cursor_ny);

}
