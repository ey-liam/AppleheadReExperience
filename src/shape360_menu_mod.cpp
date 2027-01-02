#include "shape360_menu_mod.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <unordered_map>
#include <vector>

#include <rex/kernel/heap.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/memory/mapped_ptr.h>
#include <rex/ppc/hook.h>

#include "applehead_gfx_hooks.h"
#include "generated/default/AppleheadReExperience_funcs.h"
#include "kinect_nui_bridge.h"
#include "mod_manager.h"

REX_EXTERN(__imp__sub_8255C990);
REX_EXTERN(__imp__sub_8255C828);
REX_EXTERN(__imp__sub_8255DF48);
REX_EXTERN(__imp__sub_825570E0);
REX_EXTERN(__imp__sub_82557058);
REX_EXTERN(__imp__sub_82556D70);
REX_EXTERN(__imp__sub_82DCCB50);
REX_EXTERN(__imp__sub_82DCA9D0);
REX_EXTERN(__imp__sub_82DC88C8);
REX_EXTERN(__imp__sub_82EF5D80);
REX_EXTERN(__imp__sub_82EF2C40);
REX_EXTERN(__imp__sub_83003388);
REX_EXTERN(__imp__sub_822ABF10);
REX_EXTERN(__imp__sub_82E62948);
REX_EXTERN(__imp__sub_82E5C6D0);

namespace applehead::shape360 {

namespace {

using rex::be_f32;
using rex::be_u32;
using rex::u32;
using rex::u8;

constexpr u32 kVtFireEntity = 0x82222FE0u;
constexpr u32 kVtFireMovieClip = 0x822231F0u;
constexpr u32 kVtFireTextField = 0x82223280u;
constexpr u32 kVtCircularTriggerZone = 0x82213F70u;
constexpr u32 kVtGenericCarouselData = 0x82200980u;

inline bool IsValidGuestPtr(u32 a) {
  return a >= 0x00010000u && a < 0xF0000000u && (a & 3u) == 0u;
}

inline u32 Rd32(u8* base, u32 addr) {
  return static_cast<u32>(*rex::memory::GuestPtr<const be_u32*>(base, addr));
}

inline void Wr32(u8* base, u32 addr, u32 val) {
  *rex::memory::GuestPtr<be_u32*>(base, addr) = val;
}

inline float RdF32(u8* base, u32 addr) {
  return static_cast<float>(*rex::memory::GuestPtr<const be_f32*>(base, addr));
}

inline void WrF32(u8* base, u32 addr, float val) {
  *rex::memory::GuestPtr<be_f32*>(base, addr) = val;
}

std::string ReadGearString(u8* base, u32 str_obj) {
  if (!IsValidGuestPtr(str_obj)) return {};
  const u32 flags = Rd32(base, str_obj + 8u);
  if ((flags & 0x10000000u) == 0u) return {};
  const u32 hdr = Rd32(base, str_obj + 4u);
  if (!IsValidGuestPtr(hdr)) return {};
  const char* s = rex::memory::GuestPtr<const char*>(base, hdr + 12u);
  std::string out;
  for (int i = 0; i < 512 && s[i] != '\0'; ++i) {
    out.push_back(s[i]);
  }
  return out;
}

std::string ReadMenuItemStringProp(u8* base, u32 prop_addr) {
  if (!IsValidGuestPtr(prop_addr)) return {};
  const u32 track = Rd32(base, prop_addr + 16u);
  if (IsValidGuestPtr(track) && (Rd32(base, track + 180u) & 0x08000000u) != 0u) {
    return ReadGearString(base, track + 264u);
  }
  return ReadGearString(base, prop_addr + 28u);
}

struct ScopedPpcFrame {
  PPCContext& ctx;
  u8* base;
  PPCContext saved;
  u32 scratch_addr = 0;

  ScopedPpcFrame(PPCContext& c, u8* b) : ctx(c), base(b), saved(c) {
    const u32 old_sp = c.r1.u32;
    const u32 new_sp = (old_sp - 512u) & ~15u;
    Wr32(base, new_sp, old_sp);
    c.r1.u32 = new_sp;
    scratch_addr = new_sp + 128u;
  }

  ~ScopedPpcFrame() { ctx = saved; }
};

void WriteGearStringCStr(PPCContext& ctx, u8* base, u32 out_gear_str, const std::string& text) {
  ScopedPpcFrame frame(ctx, base);
  const u32 cstr_addr = frame.scratch_addr;
  const size_t n = std::min<size_t>(text.size(), 240u);
  std::memcpy(base + cstr_addr, text.data(), n);
  base[cstr_addr + n] = '\0';

  Wr32(base, out_gear_str + 0u, 0u);
  Wr32(base, out_gear_str + 4u, 0u);
  Wr32(base, out_gear_str + 8u, 0u);
  ctx.r3.u64 = out_gear_str;
  ctx.r4.u64 = cstr_addr;
  __imp__sub_83003388(ctx, base);
}

void SetFireTextFieldText(PPCContext& ctx, u8* base, u32 tf_addr, const std::string& text) {
  if (!IsValidGuestPtr(tf_addr)) return;
  ScopedPpcFrame frame(ctx, base);
  const u32 gs_addr = frame.scratch_addr;
  const u32 cstr_addr = frame.scratch_addr + 32u;
  Wr32(base, gs_addr + 0u, 0u);
  Wr32(base, gs_addr + 4u, 0u);
  Wr32(base, gs_addr + 8u, 0u);

  const size_t n = std::min<size_t>(text.size(), 240u);
  std::memcpy(base + cstr_addr, text.data(), n);
  base[cstr_addr + n] = '\0';

  ctx.r3.u64 = gs_addr;
  ctx.r4.u64 = cstr_addr;
  __imp__sub_83003388(ctx, base);

  ctx.r3.u64 = tf_addr;
  ctx.r4.u64 = gs_addr;
  __imp__sub_825570E0(ctx, base);

  ctx.r3.u64 = gs_addr + 4u;
  __imp__sub_822ABF10(ctx, base);
}

void PlayFireMovieClipLabel(PPCContext& ctx, u8* base, u32 mc_addr, const std::string& label) {
  if (!IsValidGuestPtr(mc_addr) || label.empty()) return;
  ScopedPpcFrame frame(ctx, base);
  const u32 gs_addr = frame.scratch_addr;
  const u32 cstr_addr = frame.scratch_addr + 32u;
  Wr32(base, gs_addr + 0u, 0u);
  Wr32(base, gs_addr + 4u, 0u);
  Wr32(base, gs_addr + 8u, 0u);

  const size_t n = std::min<size_t>(label.size(), 120u);
  std::memcpy(base + cstr_addr, label.data(), n);
  base[cstr_addr + n] = '\0';

  ctx.r3.u64 = gs_addr;
  ctx.r4.u64 = cstr_addr;
  __imp__sub_83003388(ctx, base);

  ctx.r3.u64 = mc_addr;
  ctx.r4.u64 = gs_addr;
  __imp__sub_82557058(ctx, base);

  ctx.r3.u64 = gs_addr + 4u;
  __imp__sub_822ABF10(ctx, base);
}

u32 CloneFireTextField(PPCContext& ctx, u8* base, u32 src_tf, u32 new_parent_fe) {
  if (!IsValidGuestPtr(src_tf)) return 0u;
  ScopedPpcFrame frame(ctx, base);
  ctx.r3.u64 = 0u;
  ctx.r4.u64 = src_tf;
  __imp__sub_8255C828(ctx, base);
  const u32 cloned = ctx.r3.u32;
  if (!IsValidGuestPtr(cloned)) return 0u;

  Wr32(base, cloned + 484u, new_parent_fe);
  Wr32(base, cloned + 488u, 0u);
  Wr32(base, cloned + 508u, 0u);
  Wr32(base, cloned + 528u, 0u);
  Wr32(base, cloned + 576u, 0u);
  Wr32(base, cloned + 180u, Rd32(base, cloned + 180u) | 0x02000000u);
  return cloned;
}

u32 CloneFireMovieClip(PPCContext& ctx, u8* base, u32 src_mc, u32 new_parent_fe, int depth = 0) {
  if (!IsValidGuestPtr(src_mc) || depth > 4) return 0u;
  auto* rt = REX_RUNTIME();
  if (!rt) return 0u;
  const u32 mem = rt->GetGuestHeap().SystemHeapAlloc(704u, 16u);
  if (!IsValidGuestPtr(mem)) return 0u;
  std::memset(base + mem, 0, 704u);

  {
    ScopedPpcFrame frame(ctx, base);
    ctx.r3.u64 = mem;
    ctx.r4.u64 = src_mc;
    __imp__sub_8255DF48(ctx, base);
  }

  Wr32(base, mem + 484u, new_parent_fe);
  Wr32(base, mem + 488u, 0u);
  Wr32(base, mem + 508u, 0u);
  Wr32(base, mem + 528u, 0u);
  Wr32(base, mem + 568u, 0u);
  Wr32(base, mem + 180u, Rd32(base, mem + 180u) | 0x02000000u);

  const u32 sub_cnt = Rd32(base, mem + 616u) >> 3;
  const u32 sub_ptr = Rd32(base, mem + 624u);
  if (IsValidGuestPtr(sub_ptr) && sub_cnt > 0u && sub_cnt <= 32u) {
    for (u32 i = 0; i < sub_cnt; ++i) {
      const u32 child = Rd32(base, sub_ptr + i * 24u + 12u);
      if (!IsValidGuestPtr(child)) continue;
      const u32 cvt = Rd32(base, child);
      u32 new_child = 0u;
      if (cvt == kVtFireTextField) {
        new_child = CloneFireTextField(ctx, base, child, new_parent_fe);
      } else if (cvt == kVtFireMovieClip) {
        new_child = CloneFireMovieClip(ctx, base, child, new_parent_fe, depth + 1);
      }
      if (IsValidGuestPtr(new_child)) {
        Wr32(base, sub_ptr + i * 24u + 12u, new_child);
      }
    }
  }
  return mem;
}

struct ClonedFireButton {
  std::string id;
  std::string action;
  std::string template_side = "left";
  std::string title;
  std::string subtitle;
  u32 fe_addr = 0u;
  u32 default_mc = 0u;
  u32 title_tf = 0u;
  u32 desc_tf = 0u;
  u32 anim_mc = 0u;
  float pos_x = 0.0f;
  float pos_y = 0.0f;
  float pos_z = -14961.2f;
  float base_scale = 4.0f;
  bool has_explicit_pos = false;
  float offset_x = 0.0f;
  float offset_y = 0.0f;
  float offset_z = 0.0f;
  float norm_x = 0.297f;
  float norm_y = 0.595f;
  bool hovered = false;
  bool was_hovered = false;
  bool flash_state_initialized = false;
  float dwell_progress = 0.0f;
  bool activated = false;
  bool text_pushed = false;
};

struct ButtonTransformPatch {
  std::string match;
  std::string title;
  std::string subtitle;
  float offset_x = 0.0f;
  float offset_y = 0.0f;
  float offset_z = 0.0f;
  float scale = 0.0f;
  bool hidden = false;
};

struct CustomButtonPatch {
  std::string id;
  std::string template_side = "left";
  std::string title;
  std::string subtitle;
  std::string action = "open_settings";
  bool has_explicit_pos = false;
  float pos_x = 0.0f;
  float pos_y = 0.0f;
  float pos_z = 0.0f;
  float offset_x = 0.0f;
  float offset_y = 0.0f;
  float offset_z = 0.0f;
  float scale = 4.0f;
};

struct NativeButtonInfo {
  u32 zone_addr = 0u;
  u32 fe_addr = 0u;
  u32 title_tf = 0u;
  u32 desc_tf = 0u;
  u32 anim_mc = 0u;
  std::string loc_key;
  float pos_x = 0.0f;
  float pos_y = 0.0f;
  float pos_z = -14961.2f;
  bool patched_text = false;
};

enum class VirtualOptionKind {
  kNativeForward,
  kNativeCreditsIntercept,
  kPlayerName,
  kFullscreen,
  kResolution,
  kVsync,
  kUpscaler,
  kPostProcess,
  kParticles,
  kPhotoMode,
  kKinectTuner,
  kMicrophone,
  kAdvancedSettings,
  kExitGame,
};

struct VirtualCarouselEntry {
  VirtualOptionKind kind = VirtualOptionKind::kNativeForward;
  u32 native_idx = 0u;
};

struct OptionsCarouselState {
  u32 carousel_addr = 0u;
  u32 orig_count = 0u;
  bool from_main_menu = false;
  std::vector<VirtualCarouselEntry> entries;
  std::unordered_map<u32, u32> item_to_slot;
  std::unordered_map<u32, u32> slot_to_item;
  u32 centered_slot = 0xFFFFFFFFu;
  bool logged_keys = false;
};

struct EngineMenuState {
  std::mutex mtx;
  std::unordered_map<std::string, std::string> text_overrides;
  std::vector<ButtonTransformPatch> button_transforms;
  std::vector<CustomButtonPatch> custom_buttons;
  NativeOptionsCallbacks callbacks{};

  u32 active_cte = 0u;
  NativeButtonInfo school_btn{};
  NativeButtonInfo tour_btn{};
  NativeButtonInfo coop_btn{};
  std::vector<ClonedFireButton> spawned;
  std::string menu_lang_code = "es";
  std::set<std::string> logged_labels;
  int update_ticks = 0;

  OptionsCarouselState options_carousel{};

  std::atomic<bool> native_opciones_active{false};
  std::atomic<bool> ext_opciones_hovered{false};
  std::atomic<float> ext_opciones_progress{0.0f};
  std::atomic<float> opciones_norm_x{0.342f};
  std::atomic<float> opciones_norm_y{0.550f};
  std::atomic<bool> has_button_transforms{false};
  std::atomic<bool> logged_opciones_proj{false};
  std::atomic<int64_t> carousel_last_tick_ms{0};
  std::atomic<int64_t> main_menu_last_tick_ms{0};
  std::atomic<bool> pending_carousel_confirm{false};
  std::atomic<bool> pending_original_credits{false};

  std::mutex dm_mtx;
  struct TrackedZone {
    u32 zone_addr = 0u;
    u32 st_obj = 0u;
    u32 fe_addr = 0u;
    u32 default_mc = 0u;
    bool native_flash_hovered = false;
    std::string loc_key;
    bool state5 = false;
    bool is_right = false;
    bool is_scroll_zone = false;
    bool is_back_zone = false;
    bool hidden = false;
    std::array<u32, 4> child_zones{};
    u32 child_count = 0u;
    bool is_child_zone = false;
    float elev_deg = 0.0f;
    float half_span_deg = 0.0f;
    float screen_nx = 0.5f;
    float screen_ny = 0.5f;
    int64_t last_seen_ms = 0;
  };
  std::vector<TrackedZone> tracked_zones;
  u32 focused_zone = 0u;
  u32 pending_confirm_zone = 0u;
  bool pending_confirm_side = false;
  int64_t pending_confirm_start_ms = 0;
  int64_t pending_confirm_until_ms = 0;
  u32 pending_back_zone = 0u;
  bool pending_back_side = false;
  int64_t pending_back_start_ms = 0;
  int64_t pending_back_until_ms = 0;
  int pending_scroll_dir = 0;
  int64_t pending_scroll_until_ms = 0;
  u32 last_any_carousel_addr = 0u;
  int64_t last_any_carousel_ms = 0;
  int64_t carousel_first_seen_ms = 0;
  int64_t last_any_menu_seen_ms = 0;
  int64_t main_menu_stable_since_ms = 0;
  int64_t last_back_action_ms = 0;
  int64_t pending_any_carousel_confirm_until_ms = 0;
  int64_t last_direct_input_ms = 0;
  bool direct_nav_ui_suppressed = false;
  bool focus_from_mouse = false;
  std::atomic<bool> atomic_direct_nav_active{false};
  std::atomic<bool> atomic_has_back_zone{false};
};

int64_t SteadyNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

EngineMenuState& State() {
  static EngineMenuState s;
  return s;
}

bool IsMainMenuCurrentlyTicking(const EngineMenuState& st, int64_t now_ms) {
  const int64_t last_tick = st.main_menu_last_tick_ms.load(std::memory_order_acquire);
  const int64_t car_tick = st.carousel_last_tick_ms.load(std::memory_order_acquire);
  const bool car_active = (car_tick > 0 && (now_ms - car_tick) < 250);
  return st.native_opciones_active.load(std::memory_order_acquire) &&
         !car_active && last_tick > 0 && (now_ms - last_tick) < 250;
}

thread_local int tl_carousel_loc_override_stage = 0;
thread_local std::string tl_carousel_title;
thread_local std::string tl_carousel_desc;

std::string Trim(std::string s) {
  auto not_space = [](unsigned char c) { return !std::isspace(c); };
  s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
  s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
  return s;
}

std::string Unquote(std::string s) {
  s = Trim(std::move(s));
  if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') ||
                        (s.front() == '\'' && s.back() == '\''))) {
    return s.substr(1, s.size() - 2);
  }
  return s;
}

std::string ToUpperAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return s;
}

bool ParseFloatArray3(const std::string& raw, float& x, float& y, float& z) {
  std::string s = Trim(raw);
  if (s.size() < 2 || s.front() != '[' || s.back() != ']') return false;
  s = s.substr(1, s.size() - 2);
  std::stringstream ss(s);
  std::string tok;
  float vals[3] = {0, 0, 0};
  int idx = 0;
  while (std::getline(ss, tok, ',') && idx < 3) {
    try {
      vals[idx++] = std::stof(Trim(tok));
    } catch (...) {
      return false;
    }
  }
  if (idx != 3) return false;
  x = vals[0];
  y = vals[1];
  z = vals[2];
  return true;
}

void ParseMenuPatchesToml(const std::filesystem::path& path, EngineMenuState& st) {
  std::ifstream f(path);
  if (!f.is_open()) return;

  enum class Section { kNone, kTextOverrides, kButtonTransform, kCustomButton };
  Section sec = Section::kNone;
  std::string line;
  while (std::getline(f, line)) {
    bool in_q = false;
    for (size_t i = 0; i < line.size(); ++i) {
      if (line[i] == '"' && (i == 0 || line[i - 1] != '\\')) in_q = !in_q;
      else if (line[i] == '#' && !in_q) {
        line.resize(i);
        break;
      }
    }
    line = Trim(line);
    if (line.empty()) continue;

    if (line == "[text_overrides]") {
      sec = Section::kTextOverrides;
      continue;
    }
    if (line == "[[button_transforms]]") {
      sec = Section::kButtonTransform;
      st.button_transforms.emplace_back();
      continue;
    }
    if (line == "[[custom_buttons]]") {
      sec = Section::kCustomButton;
      st.custom_buttons.emplace_back();
      continue;
    }
    if (line.front() == '[') {
      sec = Section::kNone;
      continue;
    }

    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = Unquote(line.substr(0, eq));
    const std::string val_raw = Trim(line.substr(eq + 1));
    const std::string val = Unquote(val_raw);

    if (sec == Section::kTextOverrides) {
      if (!key.empty()) st.text_overrides[key] = val;
    } else if (sec == Section::kButtonTransform && !st.button_transforms.empty()) {
      auto& bt = st.button_transforms.back();
      if (key == "match") bt.match = val;
      else if (key == "title") bt.title = val;
      else if (key == "subtitle") bt.subtitle = val;
      else if (key == "hidden") bt.hidden = (val == "true" || val == "1");
      else if (key == "scale") {
        try { bt.scale = std::stof(val); } catch (...) {}
      } else if (key == "offset_xyz") {
        ParseFloatArray3(val_raw, bt.offset_x, bt.offset_y, bt.offset_z);
      }
    } else if (sec == Section::kCustomButton && !st.custom_buttons.empty()) {
      auto& cb = st.custom_buttons.back();
      if (key == "id") cb.id = val;
      else if (key == "template") cb.template_side = val;
      else if (key == "title") cb.title = val;
      else if (key == "subtitle") cb.subtitle = val;
      else if (key == "action") cb.action = val;
      else if (key == "scale") {
        try { cb.scale = std::stof(val); } catch (...) {}
      } else if (key == "pos_xyz") {
        cb.has_explicit_pos = ParseFloatArray3(val_raw, cb.pos_x, cb.pos_y, cb.pos_z);
      } else if (key == "offset_xyz") {
        ParseFloatArray3(val_raw, cb.offset_x, cb.offset_y, cb.offset_z);
      }
    }
  }
  REXLOG_INFO("Shape360MenuMod: loaded menu patches from '{}'", path.string());
}

void InspectFireEntity(u8* base, u32 fe_addr, NativeButtonInfo& out) {
  out.fe_addr = fe_addr;
  if (!IsValidGuestPtr(fe_addr) || Rd32(base, fe_addr) != kVtFireEntity) return;
  const u32 ecnt = Rd32(base, fe_addr + 960u) >> 3;
  const u32 eptr = Rd32(base, fe_addr + 968u);
  if (!IsValidGuestPtr(eptr) || ecnt == 0u || ecnt > 16u) return;

  int tf_idx = 0;
  for (u32 i = 0; i < ecnt; ++i) {
    const u32 el = Rd32(base, eptr + i * 24u + 12u);
    if (!IsValidGuestPtr(el)) continue;
    const u32 vt = Rd32(base, el);
    if (vt == kVtFireTextField) {
      if (tf_idx == 0) {
        out.title_tf = el;
        out.loc_key = ReadGearString(base, el + 540u);
      } else if (tf_idx == 1) {
        out.desc_tf = el;
      }
      ++tf_idx;
    } else if (vt == kVtFireMovieClip && out.anim_mc == 0u) {
      out.anim_mc = el;
    }
  }
  out.pos_x = RdF32(base, fe_addr + 324u + 48u);
  out.pos_y = RdF32(base, fe_addr + 324u + 52u);
  out.pos_z = RdF32(base, fe_addr + 324u + 56u);
}

void CollectZonesRecursive(u8* base, u32 z_addr, EngineMenuState& st, int depth = 0) {
  if (!IsValidGuestPtr(z_addr) || depth > 3) return;
  if (Rd32(base, z_addr) != kVtCircularTriggerZone) return;

  const u32 ent = Rd32(base, z_addr + 388u);
  if (IsValidGuestPtr(ent) && Rd32(base, ent) == kVtFireEntity) {
    NativeButtonInfo info{};
    info.zone_addr = z_addr;
    InspectFireEntity(base, ent, info);
    if (info.loc_key == "@MAIN_CTRL_MJSCHOOL") {
      st.school_btn = info;
    } else if (info.loc_key == "@MAIN_CTRL_TOUR") {
      st.tour_btn = info;
    } else if (info.loc_key == "@MAIN_CTRL_COOP") {
      st.coop_btn = info;
    }
  }

  const u32 subc = Rd32(base, z_addr + 336u) >> 3;
  const u32 subp = Rd32(base, z_addr + 344u);
  if (IsValidGuestPtr(subp) && subc > 0u && subc <= 16u) {
    for (u32 i = 0; i < subc; ++i) {
      CollectZonesRecursive(base, Rd32(base, subp + i * 24u + 12u), st, depth + 1);
    }
  }
}

bool SpawnClonedFireButton(PPCContext& ctx, u8* base, u32 src_fe, ClonedFireButton& btn) {
  if (!IsValidGuestPtr(src_fe) || Rd32(base, src_fe) != kVtFireEntity) return false;

  u32 cloned_fe = 0u;
  {
    ScopedPpcFrame frame(ctx, base);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = src_fe;
    __imp__sub_8255C990(ctx, base);
    cloned_fe = ctx.r3.u32;
  }
  if (!IsValidGuestPtr(cloned_fe)) {
    REXLOG_WARN("Shape360MenuMod: FireEntity::Clone returned null for '{}'", btn.id);
    return false;
  }

  if (Rd32(base, cloned_fe + 2676u) == 0u) {
    Wr32(base, cloned_fe + 2676u, Rd32(base, src_fe + 2676u));
  }
  if (Rd32(base, cloned_fe + 876u) == 0u) {
    Wr32(base, cloned_fe + 876u, Rd32(base, src_fe + 876u));
  }
  Wr32(base, cloned_fe + 984u, 1u);
  Wr32(base, cloned_fe + 988u, 0x000000FFu);
  Wr32(base, cloned_fe + 180u, 0xDA000000u);
  Wr32(base, cloned_fe + 2656u, 0u);
  Wr32(base, cloned_fe + 976u, 0u);

  const u32 src_mc = Rd32(base, src_fe + 944u);
  if (IsValidGuestPtr(src_mc)) {
    const u32 cloned_mc = CloneFireMovieClip(ctx, base, src_mc, cloned_fe);
    if (IsValidGuestPtr(cloned_mc)) {
      Wr32(base, cloned_fe + 940u, cloned_mc);
      Wr32(base, cloned_fe + 944u, cloned_mc);
      btn.default_mc = cloned_mc;
    }
  }

  const u32 ecnt = Rd32(base, cloned_fe + 960u) >> 3;
  const u32 eptr = Rd32(base, cloned_fe + 968u);
  int tf_idx = 0;
  if (IsValidGuestPtr(eptr) && ecnt > 0u && ecnt <= 16u) {
    for (u32 i = 0; i < ecnt; ++i) {
      const u32 orig_el = Rd32(base, eptr + i * 24u + 12u);
      if (!IsValidGuestPtr(orig_el)) continue;
      const u32 vt = Rd32(base, orig_el);
      if (vt == kVtFireTextField) {
        const u32 new_tf = CloneFireTextField(ctx, base, orig_el, cloned_fe);
        if (IsValidGuestPtr(new_tf)) {
          Wr32(base, eptr + i * 24u + 12u, new_tf);
          if (tf_idx == 0) {
            btn.title_tf = new_tf;
          } else if (tf_idx == 1) {
            btn.desc_tf = new_tf;
          }
          ++tf_idx;
        }
      } else if (vt == kVtFireMovieClip) {
        const u32 new_mc = CloneFireMovieClip(ctx, base, orig_el, cloned_fe);
        if (IsValidGuestPtr(new_mc)) {
          Wr32(base, eptr + i * 24u + 12u, new_mc);
          if (btn.anim_mc == 0u) btn.anim_mc = new_mc;
        }
      }
    }
  }

  if (IsValidGuestPtr(btn.title_tf) && !btn.title.empty()) {
    SetFireTextFieldText(ctx, base, btn.title_tf, btn.title);
  }
  if (IsValidGuestPtr(btn.desc_tf)) {
    SetFireTextFieldText(ctx, base, btn.desc_tf, btn.subtitle);
  }

  btn.fe_addr = cloned_fe;

  {
    ScopedPpcFrame frame(ctx, base);
    ctx.r3.u64 = cloned_fe;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    __imp__sub_82DCCB50(ctx, base);
  }
  btn.activated = true;

  REXLOG_INFO(
      "Shape360MenuMod: spawned NATIVE FireEntity '{}' @ {:#x} (src={:#x}, mc={:#x}, "
      "title_tf={:#x} '{}', desc_tf={:#x} '{}', anim_mc={:#x})",
      btn.id, cloned_fe, src_fe, btn.default_mc, btn.title_tf, btn.title, btn.desc_tf,
      btn.subtitle, btn.anim_mc);
  return true;
}

void ApplyWorldMatrix(PPCContext& ctx, u8* base, u32 fe_addr, u32 template_fe, float x, float y,
                      float z, float scale_xy) {
  if (!IsValidGuestPtr(fe_addr)) return;
  ScopedPpcFrame frame(ctx, base);
  const u32 mat_addr = frame.scratch_addr;
  if (IsValidGuestPtr(template_fe)) {
    std::memcpy(base + mat_addr, base + template_fe + 388u, 64u);
  } else {
    std::memset(base + mat_addr, 0, 64u);
    WrF32(base, mat_addr + 0u, 1.0f);
    WrF32(base, mat_addr + 20u, 1.0f);
    WrF32(base, mat_addr + 40u, 1.0f);
    WrF32(base, mat_addr + 60u, 1.0f);
  }
  WrF32(base, mat_addr + 48u, x);
  WrF32(base, mat_addr + 52u, y);
  WrF32(base, mat_addr + 56u, z);

  ctx.r3.u64 = fe_addr;
  ctx.r4.u64 = mat_addr;
  ctx.r5.u64 = 1u;
  __imp__sub_82EF5D80(ctx, base);

  if (scale_xy > 0.05f) {
    WrF32(base, fe_addr + 324u + 0u, scale_xy);
    WrF32(base, fe_addr + 324u + 20u, scale_xy);
  }
}

void DeactivateAllSpawned(PPCContext& ctx, u8* base, EngineMenuState& st) {
  for (auto& btn : st.spawned) {
    if (btn.activated && IsValidGuestPtr(btn.fe_addr)) {
      ScopedPpcFrame frame(ctx, base);
      ctx.r3.u64 = btn.fe_addr;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = 0u;
      __imp__sub_82DCA9D0(ctx, base);
      REXLOG_INFO("Shape360MenuMod: deactivated native FireEntity '{}' @ {:#x}", btn.id,
                  btn.fe_addr);
    }
  }
  st.spawned.clear();
  st.active_cte = 0u;
  st.school_btn = {};
  st.tour_btn = {};
  st.coop_btn = {};
  st.update_ticks = 0;
  st.main_menu_last_tick_ms.store(0, std::memory_order_release);
  st.native_opciones_active.store(false, std::memory_order_release);
}

void ExecuteButtonAction(const std::string& action) {
  NativeOptionsCallbacks cbs{};
  {
    std::lock_guard<std::mutex> lk(State().mtx);
    cbs = State().callbacks;
  }
  if (action == "open_native_options") {
    if (cbs.open_native_options) {
      cbs.open_native_options();
    } else {
      applehead::nui::TriggerGuidePauseNow();
    }
    return;
  }
  if (action == "exit_game") {
    if (cbs.request_exit_game) {
      cbs.request_exit_game();
    }
    return;
  }
  if (action == "open_settings" || action == "open_mods" || action.empty()) {
    if (cbs.open_advanced_settings) {
      cbs.open_advanced_settings();
    } else {
      applehead::nui::OpenSettingsMenu();
    }
  }
}

std::string LocalizedOpcionesSubtitle(const std::string& lang_code) {
  if (lang_code == "es") return "Video, audio, controles y salir.";
  if (lang_code == "fr") return "Video, audio, controles et quitter.";
  if (lang_code == "de") return "Video, Audio, Steuerung & Beenden.";
  if (lang_code == "it") return "Video, audio, controlli ed esci.";
  if (lang_code == "pt") return "Video, audio, controles e sair.";
  return "Video, audio, controls & exit.";
}

bool IsConsoleOnlyOptionKey(const std::string& upper_key) {
  return upper_key.find("STORAGE") != std::string::npos ||
         upper_key.find("DEVICE") != std::string::npos ||
         upper_key.find("GUIDE") != std::string::npos ||
         upper_key.find("KINECT") != std::string::npos ||
         upper_key.find("PROFILE") != std::string::npos ||
         upper_key.find("SIGN") != std::string::npos ||
         upper_key.find("GAMER") != std::string::npos ||
         upper_key.find("PLAYER_CHANGE") != std::string::npos;
}

bool IsOptionsCarouselKey(const std::string& upper_key) {
  return IsConsoleOnlyOptionKey(upper_key) ||
         upper_key.find("MIC") != std::string::npos ||
         upper_key.find("PITCH") != std::string::npos ||
         upper_key.find("AUTOTUNE") != std::string::npos ||
         upper_key.find("SUBTITLE") != std::string::npos ||
         upper_key.find("CREDIT") != std::string::npos ||
         upper_key.find("LANGUAGE") != std::string::npos ||
         upper_key.find("LANG") != std::string::npos;
}

bool IsNavigationFirstOptionKey(const std::string& upper_key) {
  return upper_key.find("RETURN_MAIN") != std::string::npos ||
         upper_key.find("RESUME") != std::string::npos ||
         upper_key.find("CONTINUE") != std::string::npos ||
         upper_key.find("RESTART") != std::string::npos ||
         upper_key.find("RETRY") != std::string::npos;
}

bool EnsureOptionsCarousel(u8* base, u32 carousel_addr, EngineMenuState& st) {
  if (!IsValidGuestPtr(carousel_addr) || Rd32(base, carousel_addr) != kVtGenericCarouselData) {
    return false;
  }
  const u32 orig_count = Rd32(base, carousel_addr + 144u) >> 3;
  const u32 items_ptr = Rd32(base, carousel_addr + 152u);
  if (!IsValidGuestPtr(items_ptr) || orig_count < 4u || orig_count > 32u) {
    return false;
  }

  const bool from_main_menu = (st.active_cte != 0u);
  auto& oc = st.options_carousel;
  if (oc.carousel_addr == carousel_addr && oc.orig_count == orig_count &&
      oc.from_main_menu == from_main_menu && !oc.entries.empty()) {
    return true;
  }

  std::vector<std::string> keys;
  keys.reserve(orig_count);
  int console_matches = 0;
  int option_matches = 0;
  for (u32 i = 0; i < orig_count; ++i) {
    const u32 item = Rd32(base, items_ptr + i * 24u + 12u);
    std::string k = IsValidGuestPtr(item) ? ReadMenuItemStringProp(base, item + 64u) : "";
    const std::string up = ToUpperAscii(k);
    if (IsConsoleOnlyOptionKey(up)) ++console_matches;
    if (IsOptionsCarouselKey(up)) ++option_matches;
    keys.push_back(std::move(k));
  }

  if (console_matches < 2 && option_matches < 4) {
    return false;
  }

  oc.carousel_addr = carousel_addr;
  oc.orig_count = orig_count;
  oc.from_main_menu = from_main_menu;
  oc.entries.clear();
  oc.item_to_slot.clear();
  oc.slot_to_item.clear();
  oc.centered_slot = 0xFFFFFFFFu;

  if (!from_main_menu) {
    for (u32 i = 0; i < orig_count; ++i) {
      if (IsNavigationFirstOptionKey(ToUpperAscii(keys[i]))) {
        oc.entries.push_back({VirtualOptionKind::kNativeForward, i});
      }
    }
  }

  oc.entries.push_back({VirtualOptionKind::kPlayerName, 0u});
  oc.entries.push_back({VirtualOptionKind::kFullscreen, 0u});
  oc.entries.push_back({VirtualOptionKind::kResolution, 0u});
  oc.entries.push_back({VirtualOptionKind::kVsync, 0u});
  oc.entries.push_back({VirtualOptionKind::kUpscaler, 0u});
  oc.entries.push_back({VirtualOptionKind::kPostProcess, 0u});
  oc.entries.push_back({VirtualOptionKind::kParticles, 0u});
  oc.entries.push_back({VirtualOptionKind::kPhotoMode, 0u});
  oc.entries.push_back({VirtualOptionKind::kKinectTuner, 0u});
  oc.entries.push_back({VirtualOptionKind::kMicrophone, 0u});
  oc.entries.push_back({VirtualOptionKind::kAdvancedSettings, 0u});

  for (u32 i = 0; i < orig_count; ++i) {
    const std::string up = ToUpperAscii(keys[i]);
    if (IsConsoleOnlyOptionKey(up)) continue;
    if (!from_main_menu && IsNavigationFirstOptionKey(up)) continue;
    if (up.find("CREDIT") != std::string::npos) {
      oc.entries.push_back({VirtualOptionKind::kNativeCreditsIntercept, i});
    } else {
      oc.entries.push_back({VirtualOptionKind::kNativeForward, i});
    }
  }

  if (from_main_menu) {
    oc.entries.push_back({VirtualOptionKind::kExitGame, 0u});
  }

  std::string joined;
  for (size_t i = 0; i < keys.size(); ++i) {
    if (i > 0) joined += ", ";
    joined += keys[i];
  }
  REXLOG_INFO(
      "Shape360OptionsCarousel: bound @ {:#x} (orig={}, virtual={}, main_menu={}, keys=[{}])",
      carousel_addr, orig_count, oc.entries.size(), from_main_menu, joined);
  return true;
}

void BuildVirtualOptionText(const EngineMenuState& st, VirtualOptionKind kind,
                            std::string& out_title, std::string& out_desc) {
  std::string lang;
  NativeOptionsCallbacks cbs{};
  {
    std::lock_guard<std::mutex> lk(const_cast<std::mutex&>(st.mtx));
    lang = st.menu_lang_code;
    cbs = st.callbacks;
  }
  const bool es = (lang == "es");

  switch (kind) {
    case VirtualOptionKind::kPlayerName: {
      const std::string pn = cbs.get_player_name ? cbs.get_player_name() : "User";
      if (es) {
        out_title = "NOMBRE: " + (pn.empty() ? std::string("User") : pn);
        out_desc = "Cambiar tu nombre de jugador (gamertag) sin tocar partidas.";
      } else {
        out_title = "PLAYER NAME: " + (pn.empty() ? std::string("User") : pn);
        out_desc = "Change your player gamertag safely.";
      }
      break;
    }
    case VirtualOptionKind::kFullscreen: {
      const bool fs = cbs.get_fullscreen ? cbs.get_fullscreen() : false;
      if (es) {
        out_title = fs ? "PANTALLA: COMPLETA" : "PANTALLA: VENTANA";
        out_desc = "Alternar entre ventana y pantalla completa sin bordes.";
      } else {
        out_title = fs ? "DISPLAY: FULLSCREEN" : "DISPLAY: WINDOWED";
        out_desc = "Toggle between windowed and borderless fullscreen.";
      }
      break;
    }
    case VirtualOptionKind::kResolution: {
      const std::string res = cbs.get_resolution_label ? cbs.get_resolution_label() : "1280x720";
      if (es) {
        out_title = "RESOLUCION: " + res;
        out_desc = "Cambiar la resolucion de ventana al instante.";
      } else {
        out_title = "RESOLUTION: " + res;
        out_desc = "Cycle output resolution live.";
      }
      break;
    }
    case VirtualOptionKind::kVsync: {
      const bool vs = cbs.get_vsync ? cbs.get_vsync() : true;
      if (es) {
        out_title = vs ? "V-SYNC: ACTIVADO" : "V-SYNC: DESACTIVADO";
        out_desc = "Sincronizacion vertical (60 FPS estables).";
      } else {
        out_title = vs ? "V-SYNC: ON" : "V-SYNC: OFF";
        out_desc = "Vertical synchronization (smooth 60 FPS).";
      }
      break;
    }
    case VirtualOptionKind::kUpscaler: {
      const std::string up = cbs.get_upscaler_label ? cbs.get_upscaler_label() : "SMAA";
      if (es) {
        out_title = "ESCALADO / AA: " + up;
        out_desc = "Alternar SMAA, AMD FSR 3.1, NVIDIA DLSS / DLAA o FXAA.";
      } else {
        out_title = "UPSCALER / AA: " + up;
        out_desc = "Cycle SMAA, AMD FSR 3.1, NVIDIA DLSS / DLAA or FXAA.";
      }
      break;
    }
    case VirtualOptionKind::kPostProcess: {
      const std::string pp = cbs.get_postfx_label ? cbs.get_postfx_label() : "ORIGINAL";
      if (es) {
        out_title = "POST-PROCESADO: " + pp;
        out_desc = "Ajustar desenfoque, bloom y filtros del motor Yeti en vivo.";
      } else {
        out_title = "POST-PROCESSING: " + pp;
        out_desc = "Adjust Yeti engine blur, bloom and post-FX live.";
      }
      break;
    }
    case VirtualOptionKind::kParticles: {
      const std::string pt = cbs.get_particles_label ? cbs.get_particles_label() : "NORMAL";
      if (es) {
        out_title = "PARTICULAS: " + pt;
        out_desc = "Controlar densidad de particulas y efectos de escenario en vivo.";
      } else {
        out_title = "PARTICLES: " + pt;
        out_desc = "Control stage particle and VFX density live.";
      }
      break;
    }
    case VirtualOptionKind::kPhotoMode: {
      const bool pm = cbs.get_photo_mode ? cbs.get_photo_mode() : false;
      if (es) {
        out_title = pm ? "MODO FOTO: ACTIVADO" : "MODO FOTO: APAGADO";
        out_desc = "Camara libre 3D en escenario (atajo F8 o L3+R3).";
      } else {
        out_title = pm ? "PHOTO MODE: ON" : "PHOTO MODE: OFF";
        out_desc = "3D Free Camera on stage (shortcut F8 or L3+R3).";
      }
      break;
    }
    case VirtualOptionKind::kKinectTuner: {
      if (es) {
        out_title = "CONFIGURADOR DE KINECT";
        out_desc = "Vista previa de camara, espacio de juego y modo de sensor.";
      } else {
        out_title = "KINECT CONFIGURATOR";
        out_desc = "Live camera preview, play-space guide and sensor mode.";
      }
      break;
    }
    case VirtualOptionKind::kMicrophone: {
      const bool mic = cbs.get_mic_enabled ? cbs.get_mic_enabled() : true;
      if (es) {
        out_title = mic ? "MICROFONO PC: ACTIVO" : "MICROFONO PC: APAGADO";
        out_desc = "Activar o desactivar microfono (aplica al reiniciar).";
      } else {
        out_title = mic ? "PC MICROPHONE: ON" : "PC MICROPHONE: OFF";
        out_desc = "Enable or disable singing mic (applies next launch).";
      }
      break;
    }
    case VirtualOptionKind::kAdvancedSettings: {
      if (es) {
        out_title = "AJUSTES AVANZADOS";
        out_desc = "Abrir menu completo de PC (HDR, Frame Gen, audio y mods).";
      } else {
        out_title = "ADVANCED SETTINGS";
        out_desc = "Open full PC menu (HDR, Frame Gen, audio and mods).";
      }
      break;
    }
    case VirtualOptionKind::kExitGame: {
      if (es) {
        out_title = "SALIR DEL JUEGO";
        out_desc = "Cerrar Applehead Re-Experience de forma segura.";
      } else {
        out_title = "EXIT GAME";
        out_desc = "Close Applehead Re-Experience safely.";
      }
      break;
    }
    default:
      out_title.clear();
      out_desc.clear();
      break;
  }
}

void ExecuteVirtualOption(EngineMenuState& st, VirtualOptionKind kind) {
  NativeOptionsCallbacks cbs{};
  {
    std::lock_guard<std::mutex> lk(st.mtx);
    cbs = st.callbacks;
  }
  switch (kind) {
    case VirtualOptionKind::kPlayerName:
      if (cbs.edit_player_name) {
        cbs.edit_player_name();
      }
      break;
    case VirtualOptionKind::kFullscreen:
      if (cbs.get_fullscreen && cbs.set_fullscreen) {
        const bool next = !cbs.get_fullscreen();
        cbs.set_fullscreen(next);
        REXLOG_INFO("Shape360OptionsCarousel: toggled fullscreen -> {}", next);
      }
      break;
    case VirtualOptionKind::kResolution:
      if (cbs.step_resolution) {
        cbs.step_resolution(1);
        REXLOG_INFO("Shape360OptionsCarousel: cycled resolution -> {}",
                    cbs.get_resolution_label ? cbs.get_resolution_label() : "?");
      }
      break;
    case VirtualOptionKind::kVsync:
      if (cbs.get_vsync && cbs.set_vsync) {
        const bool next = !cbs.get_vsync();
        cbs.set_vsync(next);
        REXLOG_INFO("Shape360OptionsCarousel: toggled vsync -> {}", next);
      }
      break;
    case VirtualOptionKind::kUpscaler:
      if (cbs.step_upscaler) {
        cbs.step_upscaler(1);
      }
      break;
    case VirtualOptionKind::kPostProcess:
      if (cbs.step_postfx) {
        cbs.step_postfx(1);
      }
      break;
    case VirtualOptionKind::kParticles:
      if (cbs.step_particles) {
        cbs.step_particles(1);
      }
      break;
    case VirtualOptionKind::kPhotoMode:
      if (cbs.get_photo_mode && cbs.set_photo_mode) {
        cbs.set_photo_mode(!cbs.get_photo_mode());
      }
      break;
    case VirtualOptionKind::kKinectTuner:
      if (cbs.open_kinect_tuner) {
        cbs.open_kinect_tuner();
      } else {
        applehead::nui::OpenKinectTuner();
      }
      break;
    case VirtualOptionKind::kMicrophone:
      if (cbs.get_mic_enabled && cbs.set_mic_enabled) {
        const bool next = !cbs.get_mic_enabled();
        cbs.set_mic_enabled(next);
        REXLOG_INFO("Shape360OptionsCarousel: toggled mic -> {}", next);
      }
      break;
    case VirtualOptionKind::kAdvancedSettings:
      REXLOG_INFO("Shape360OptionsCarousel: opening full PC Settings menu");
      if (cbs.open_advanced_settings) {
        cbs.open_advanced_settings();
      } else {
        applehead::nui::OpenSettingsMenu();
      }
      break;
    case VirtualOptionKind::kExitGame:
      REXLOG_INFO("Shape360OptionsCarousel: requesting clean game exit from Main Menu");
      if (cbs.request_exit_game) {
        cbs.request_exit_game();
      }
      break;
    default:
      break;
  }
}

void RefreshVirtualCarouselSlot(PPCContext& ctx, u8* base, u32 carousel_addr, u32 slot_idx,
                                u32 item_idx) {
  auto& st = State();
  const auto& entries = st.options_carousel.entries;
  if (item_idx >= entries.size()) return;
  const auto& e = entries[item_idx];
  if (e.kind == VirtualOptionKind::kNativeForward ||
      e.kind == VirtualOptionKind::kNativeCreditsIntercept) {
    return;
  }

  BuildVirtualOptionText(st, e.kind, tl_carousel_title, tl_carousel_desc);
  tl_carousel_loc_override_stage = 1;
  {
    ScopedPpcFrame frame(ctx, base);
    ctx.r3.u64 = carousel_addr;
    ctx.r4.u64 = slot_idx;
    ctx.r5.u64 = 0u;
    __imp__sub_82E62948(ctx, base);
  }
  tl_carousel_loc_override_stage = 0;
}

}

void SetNativeOptionsCallbacks(NativeOptionsCallbacks callbacks) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  st.callbacks = std::move(callbacks);
}

void SetMenuLanguageCode(const std::string& lang_code) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  st.menu_lang_code = lang_code.empty() ? "en" : lang_code;
}

void LoadMenuPatches(const std::filesystem::path& exe_dir,
                     const std::filesystem::path& data_dir) {
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  st.text_overrides.clear();
  st.button_transforms.clear();
  st.custom_buttons.clear();

  std::error_code ec;
  const auto cfg_patch = exe_dir / "config" / "menu_patches.toml";
  if (std::filesystem::exists(cfg_patch, ec)) {
    ParseMenuPatchesToml(cfg_patch, st);
  }

  if (!data_dir.empty() && data_dir != exe_dir) {
    const auto data_cfg_patch = data_dir / "config" / "menu_patches.toml";
    if (std::filesystem::exists(data_cfg_patch, ec)) {
      ParseMenuPatchesToml(data_cfg_patch, st);
    }
  }

  const auto& mod_root = data_dir.empty() ? exe_dir : data_dir;
  const auto mods = applehead::mods::ScanMods(mod_root);
  for (const auto& m : mods) {
    if (!m.enabled) continue;
    const auto mp = m.root_path / "menu_patches.toml";
    if (std::filesystem::exists(mp, ec)) {
      ParseMenuPatchesToml(mp, st);
    }
  }
  st.has_button_transforms.store(!st.button_transforms.empty(), std::memory_order_release);

  REXLOG_INFO(
      "Shape360MenuMod: active patches -> {} text_overrides, {} button_transforms, {} custom_buttons",
      st.text_overrides.size(), st.button_transforms.size(), st.custom_buttons.size());
}

void OnCircularTriggerUpdatePre(PPCContext& ctx, u8* base, u32 cte_addr, u32  ) {
  (void)ctx;
  (void)base;
  (void)cte_addr;
}

void OnCircularTriggerUpdatePost(PPCContext& ctx, u8* base, u32 cte_addr, u32 dt) {
  if (!IsValidGuestPtr(cte_addr)) return;
  auto& st = State();

  if (st.active_cte != cte_addr) {
    EngineMenuState probe{};
    const u32 zcnt = Rd32(base, cte_addr + 872u) >> 3;
    const u32 zptr = Rd32(base, cte_addr + 880u);
    if (IsValidGuestPtr(zptr) && zcnt > 0u && zcnt <= 16u) {
      for (u32 i = 0; i < zcnt; ++i) {
        CollectZonesRecursive(base, Rd32(base, zptr + i * 24u + 12u), probe, 0);
      }
    }
    if (probe.school_btn.fe_addr != 0u && probe.tour_btn.fe_addr != 0u &&
        probe.coop_btn.fe_addr != 0u) {
      if (st.active_cte != 0u && !st.spawned.empty()) {
        DeactivateAllSpawned(ctx, base, st);
      }
      st.active_cte = cte_addr;
      st.school_btn = probe.school_btn;
      st.tour_btn = probe.tour_btn;
      st.coop_btn = probe.coop_btn;
      st.update_ticks = 0;

      REXLOG_INFO(
          "Shape360MenuMod: Main Menu detected (cte={:#x}, school={:#x} ({:.1f},{:.1f},{:.1f}), "
          "tour={:#x} ({:.1f},{:.1f},{:.1f}), coop={:#x} ({:.1f},{:.1f},{:.1f}))",
          cte_addr, st.school_btn.fe_addr, st.school_btn.pos_x, st.school_btn.pos_y,
          st.school_btn.pos_z, st.tour_btn.fe_addr, st.tour_btn.pos_x, st.tour_btn.pos_y,
          st.tour_btn.pos_z, st.coop_btn.fe_addr, st.coop_btn.pos_x, st.coop_btn.pos_y,
          st.coop_btn.pos_z);

      ClonedFireButton opciones{};
      opciones.id = "applehead_opciones";
      opciones.action = "open_native_options";
      opciones.template_side = "left";
      opciones.title = "@CTRL_OPTIONS";
      {
        std::lock_guard<std::mutex> lk(st.mtx);
        opciones.subtitle = LocalizedOpcionesSubtitle(st.menu_lang_code);
        for (const auto& bt : st.button_transforms) {
          if (bt.match == "@CTRL_OPTIONS") {
            if (!bt.title.empty()) opciones.title = bt.title;
            if (!bt.subtitle.empty()) opciones.subtitle = bt.subtitle;
            opciones.offset_x += bt.offset_x;
            opciones.offset_y += bt.offset_y;
            opciones.offset_z += bt.offset_z;
            if (bt.scale > 0.05f) opciones.base_scale = bt.scale;
          }
        }
      }
      opciones.base_scale = (opciones.base_scale > 0.05f) ? opciones.base_scale : 4.0f;

      if (SpawnClonedFireButton(ctx, base, st.school_btn.fe_addr, opciones)) {
        st.spawned.push_back(std::move(opciones));
        st.native_opciones_active.store(true, std::memory_order_release);
      }

      std::vector<CustomButtonPatch> custom_copy;
      {
        std::lock_guard<std::mutex> lk(st.mtx);
        custom_copy = st.custom_buttons;
      }
      for (const auto& cb : custom_copy) {
        ClonedFireButton nb{};
        nb.id = cb.id.empty() ? "mod_button" : cb.id;
        nb.action = cb.action;
        nb.template_side = cb.template_side;
        nb.title = cb.title.empty() ? "MOD" : cb.title;
        nb.subtitle = cb.subtitle;
        nb.has_explicit_pos = cb.has_explicit_pos;
        nb.pos_x = cb.pos_x;
        nb.pos_y = cb.pos_y;
        nb.pos_z = cb.pos_z;
        nb.offset_x = cb.offset_x;
        nb.offset_y = cb.offset_y;
        nb.offset_z = cb.offset_z;
        nb.base_scale = (cb.scale > 0.05f) ? cb.scale : 4.0f;
        const u32 tpl = (cb.template_side == "right") ? st.coop_btn.fe_addr : st.school_btn.fe_addr;
        if (SpawnClonedFireButton(ctx, base, tpl, nb)) {
          st.spawned.push_back(std::move(nb));
        }
      }
    }
  }

  if (st.active_cte != cte_addr) return;
  ++st.update_ticks;
  if (!st.spawned.empty()) {
    st.main_menu_last_tick_ms.store(SteadyNowMs(), std::memory_order_release);
  }

  auto read_pos = [base](NativeButtonInfo& b) {
    if (IsValidGuestPtr(b.fe_addr)) {
      b.pos_x = RdF32(base, b.fe_addr + 324u + 48u);
      b.pos_y = RdF32(base, b.fe_addr + 324u + 52u);
      b.pos_z = RdF32(base, b.fe_addr + 324u + 56u);
    }
  };
  read_pos(st.school_btn);
  read_pos(st.tour_btn);
  read_pos(st.coop_btn);

  if (st.has_button_transforms.load(std::memory_order_relaxed)) {
    std::vector<ButtonTransformPatch> transforms_copy;
    {
      std::lock_guard<std::mutex> lk(st.mtx);
      transforms_copy = st.button_transforms;
    }
    for (const auto& bt : transforms_copy) {
      NativeButtonInfo* target = nullptr;
      if (bt.match == "@MAIN_CTRL_MJSCHOOL") target = &st.school_btn;
      else if (bt.match == "@MAIN_CTRL_TOUR") target = &st.tour_btn;
      else if (bt.match == "@MAIN_CTRL_COOP") target = &st.coop_btn;
      if (!target || !IsValidGuestPtr(target->fe_addr)) continue;

      if (!target->patched_text) {
        if (!bt.title.empty() && IsValidGuestPtr(target->title_tf)) {
          SetFireTextFieldText(ctx, base, target->title_tf, bt.title);
        }
        if (!bt.subtitle.empty() && IsValidGuestPtr(target->desc_tf)) {
          SetFireTextFieldText(ctx, base, target->desc_tf, bt.subtitle);
        }
        target->patched_text = true;
      }
      if (bt.hidden) {
        Wr32(base, target->fe_addr + 984u, 0u);
      }
      if (bt.offset_x != 0.0f || bt.offset_y != 0.0f || bt.offset_z != 0.0f || bt.scale > 0.05f) {
        ApplyWorldMatrix(ctx, base, target->fe_addr, target->fe_addr,
                         target->pos_x + bt.offset_x, target->pos_y + bt.offset_y,
                         target->pos_z + bt.offset_z, bt.scale);
      }
    }
  }

  const bool ext_hov = st.ext_opciones_hovered.load(std::memory_order_relaxed);
  const float ext_prog = st.ext_opciones_progress.load(std::memory_order_relaxed);

  for (auto& btn : st.spawned) {
    if (!IsValidGuestPtr(btn.fe_addr)) continue;
    const u32 tpl_fe =
        (btn.template_side == "right") ? st.coop_btn.fe_addr : st.school_btn.fe_addr;

    float tx = btn.pos_x;
    float ty = btn.pos_y;
    float tz = btn.pos_z;
    if (btn.id == "applehead_opciones") {
      const float mirror_x = -st.coop_btn.pos_x - 220.0f;
      tx = mirror_x + btn.offset_x;
      ty = st.coop_btn.pos_y + btn.offset_y;
      tz = st.school_btn.pos_z + btn.offset_z;
      btn.hovered = ext_hov;
      btn.dwell_progress = ext_prog;
      float pnx = 0.0f;
      float pny = 0.0f;
      if (applehead::gfx::ProjectWorldPointToScreen(tx, ty, tz, pnx, pny) && pnx >= 0.18f &&
          pnx <= 0.48f && pny >= 0.44f && pny <= 0.68f) {
        const float adj_x = std::clamp(pnx + 0.045f, 0.28f, 0.36f);
        const float adj_y = std::clamp(pny + 0.055f, 0.52f, 0.60f);
        st.opciones_norm_x.store(adj_x, std::memory_order_relaxed);
        st.opciones_norm_y.store(adj_y, std::memory_order_relaxed);
        if (!st.logged_opciones_proj.exchange(true, std::memory_order_relaxed)) {
          REXLOG_INFO("Shape360MenuMod: projected OPCIONES screen center=({:.3f}, {:.3f})", adj_x,
                      adj_y);
        }
      } else {
        st.opciones_norm_x.store(0.342f, std::memory_order_relaxed);
        st.opciones_norm_y.store(0.555f, std::memory_order_relaxed);
      }
    } else if (!btn.has_explicit_pos) {
      const auto& anchor = (btn.template_side == "right") ? st.coop_btn : st.school_btn;
      tx = anchor.pos_x + btn.offset_x;
      ty = anchor.pos_y + btn.offset_y;
      tz = anchor.pos_z + btn.offset_z;
    } else {
      tx = btn.pos_x + btn.offset_x;
      ty = btn.pos_y + btn.offset_y;
      tz = btn.pos_z + btn.offset_z;
    }

    const float hover_boost = btn.hovered ? (1.04f + 0.04f * btn.dwell_progress) : 1.0f;
    ApplyWorldMatrix(ctx, base, btn.fe_addr, tpl_fe, tx, ty, tz, btn.base_scale * hover_boost);

    if (!btn.text_pushed && IsValidGuestPtr(btn.title_tf) && Rd32(base, btn.title_tf + 488u) != 0u) {
      SetFireTextFieldText(ctx, base, btn.title_tf, btn.title);
      if (IsValidGuestPtr(btn.desc_tf)) {
        SetFireTextFieldText(ctx, base, btn.desc_tf, btn.subtitle);
      }
      btn.text_pushed = true;
      REXLOG_INFO(
          "Shape360MenuMod: native Flash handles bound for '{}' (title_fh={:#x}, desc_fh={:#x}, "
          "mc_fh={:#x}) pos=({:.1f},{:.1f},{:.1f})",
          btn.id, Rd32(base, btn.title_tf + 488u),
          IsValidGuestPtr(btn.desc_tf) ? Rd32(base, btn.desc_tf + 488u) : 0u,
          IsValidGuestPtr(btn.default_mc) ? Rd32(base, btn.default_mc + 488u) : 0u, tx, ty, tz);
    }

    if (IsValidGuestPtr(btn.default_mc) && Rd32(base, btn.default_mc + 488u) != 0u) {
      if (!btn.flash_state_initialized) {
        btn.flash_state_initialized = true;
        btn.was_hovered = btn.hovered;
        PlayFireMovieClipLabel(ctx, base, btn.default_mc, btn.hovered ? "Hover" : "Idle");
        if (IsValidGuestPtr(btn.anim_mc) && Rd32(base, btn.anim_mc + 488u) != 0u) {
          PlayFireMovieClipLabel(ctx, base, btn.anim_mc, "Idle");
        }
      } else if (btn.hovered != btn.was_hovered) {
        btn.was_hovered = btn.hovered;
        const char* lbl = btn.hovered ? "Hover" : "Idle";
        PlayFireMovieClipLabel(ctx, base, btn.default_mc, lbl);
        static std::atomic<int> hover_logs{0};
        if (applehead::nui::GetLogMenuButtons() ||
            hover_logs.fetch_add(1, std::memory_order_relaxed) < 4) {
          REXLOG_INFO("Shape360MenuMod: native Flash '{}' -> label '{}' (mc={:#x}, fh={:#x})",
                      btn.id, lbl, btn.default_mc, Rd32(base, btn.default_mc + 488u));
        }
      }
    }

    {
      ScopedPpcFrame frame(ctx, base);
      const u32 t176 = Rd32(base, btn.fe_addr + 176u);
      Wr32(base, btn.fe_addr + 176u, t176 + dt);
      ctx.r3.u64 = btn.fe_addr;
      ctx.r4.u64 = dt;
      __imp__sub_82DC88C8(ctx, base);
    }
  }
}

void OnCircularTriggerRenderPost(PPCContext& ctx, u8* base, u32 cte_addr, u32 render_pass) {
  auto& st = State();
  if (st.active_cte != cte_addr || st.spawned.empty()) return;

  for (const auto& btn : st.spawned) {
    if (!btn.activated || !IsValidGuestPtr(btn.fe_addr)) continue;
    ScopedPpcFrame frame(ctx, base);
    ctx.r3.u64 = btn.fe_addr;
    ctx.r4.u64 = render_pass;
    __imp__sub_82EF2C40(ctx, base);
  }
}

void OnCircularTriggerDeactivatePre(PPCContext& ctx, u8* base, u32 cte_addr) {
  auto& st = State();
  if (st.active_cte == cte_addr && !st.spawned.empty()) {
    DeactivateAllSpawned(ctx, base, st);
  }
}

bool TryApplyLocalizationOverride(PPCContext& ctx, u8* base, u32 out_gear_str,
                                  const std::string& loc_key) {
  if (tl_carousel_loc_override_stage == 1) {
    tl_carousel_loc_override_stage = 2;
    WriteGearStringCStr(ctx, base, out_gear_str, tl_carousel_title);
    return true;
  }
  if (tl_carousel_loc_override_stage == 2) {
    tl_carousel_loc_override_stage = 0;
    WriteGearStringCStr(ctx, base, out_gear_str, tl_carousel_desc);
    return true;
  }

  if (loc_key.empty()) return false;
  auto& st = State();
  std::string replacement;
  {
    std::lock_guard<std::mutex> lk(st.mtx);
    if (st.text_overrides.empty()) return false;
    auto it = st.text_overrides.find(loc_key);
    if (it == st.text_overrides.end()) return false;
    replacement = it->second;
  }

  WriteGearStringCStr(ctx, base, out_gear_str, replacement);
  return true;
}

std::string RewriteDynamicPromptText(std::string_view raw_text) {
  if (raw_text.empty()) return {};
  std::string lo;
  lo.reserve(raw_text.size());
  for (unsigned char c : raw_text) {
    if (c < 0x80u) {
      lo.push_back(static_cast<char>(std::tolower(c)));
    } else {
      lo.push_back('?');
    }
  }

  const bool has_hand_es =
      lo.find("mueve") != std::string::npos || lo.find("mano") != std::string::npos ||
      lo.find("saluda") != std::string::npos || lo.find("agita") != std::string::npos;
  const bool has_hand_en =
      lo.find("wave") != std::string::npos || lo.find("move") != std::string::npos ||
      lo.find("hand") != std::string::npos;

  const auto fam = applehead::nui::GetControllerGlyphFamily();
  if (has_hand_es && lo.find("empezar") != std::string::npos) {
    if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
      return "Pulsa X o mueve la mano\npara EMPEZAR.";
    }
    if (fam == applehead::nui::ControllerGlyphFamily::kXbox ||
        fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
      return "Pulsa A o mueve la mano\npara EMPEZAR.";
    }
    return "Pulsa ENTER o mueve la mano\npara EMPEZAR.";
  }
  if (has_hand_en && lo.find("start") != std::string::npos) {
    if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
      return "Press X or wave your hand\nto START.";
    }
    if (fam == applehead::nui::ControllerGlyphFamily::kXbox ||
        fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
      return "Press A or wave your hand\nto START.";
    }
    return "Press ENTER or wave your hand\nto START.";
  }
  if (has_hand_es && (lo.find("salt") != std::string::npos ||
                      lo.find("omitir") != std::string::npos ||
                      lo.find("pasar") != std::string::npos)) {
    if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
      return "Pulsa X o mueve la mano\npara SALTAR.";
    }
    if (fam == applehead::nui::ControllerGlyphFamily::kXbox ||
        fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
      return "Pulsa A o mueve la mano\npara SALTAR.";
    }
    return "Pulsa ENTER o mueve la mano\npara SALTAR.";
  }
  if (has_hand_en && lo.find("skip") != std::string::npos) {
    if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
      return "Press X or wave your hand\nto SKIP.";
    }
    if (fam == applehead::nui::ControllerGlyphFamily::kXbox ||
        fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
      return "Press A or wave your hand\nto SKIP.";
    }
    return "Press ENTER or wave your hand\nto SKIP.";
  }
  if (lo.find("configurador") != std::string::npos && lo.find("kinect") != std::string::npos &&
      fam != applehead::nui::ControllerGlyphFamily::kXbox) {
    if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
      return "CONFIGURADOR DE KINECT [TRIANGULO]";
    }
    if (fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
      return "CONFIGURADOR DE KINECT [X / Y]";
    }
    return "CONFIGURADOR DE KINECT [TECLA Y]";
  }
  if (lo.find("kinect") != std::string::npos && lo.find("tuner") != std::string::npos &&
      fam != applehead::nui::ControllerGlyphFamily::kXbox) {
    if (fam == applehead::nui::ControllerGlyphFamily::kPlayStation) {
      return "LAUNCH KINECT TUNER [TRIANGLE]";
    }
    if (fam == applehead::nui::ControllerGlyphFamily::kNintendo) {
      return "LAUNCH KINECT TUNER [X / Y]";
    }
    return "LAUNCH KINECT TUNER [Y KEY]";
  }
  return {};
}

void PostProcessLocalizedString(PPCContext& ctx, u8* base, u32 out_gear_str) {
  if (!IsValidGuestPtr(out_gear_str)) return;
  const std::string s = ReadGearString(base, out_gear_str);
  if (s.empty()) return;

  if (applehead::nui::GetLogMenuButtons()) {
    static std::mutex mtx;
    static std::set<std::string> seen;
    if (seen.size() < 160u) {
      std::lock_guard<std::mutex> lk(mtx);
      if (seen.insert(s).second) {
        REXLOG_INFO("SHAPE360_LOC_STR: '{}'", s);
      }
    }
  }

  const std::string replacement = RewriteDynamicPromptText(s);
  if (!replacement.empty()) {
    {
      ScopedPpcFrame frame(ctx, base);
      ctx.r3.u64 = out_gear_str + 4u;
      __imp__sub_822ABF10(ctx, base);
    }
    WriteGearStringCStr(ctx, base, out_gear_str, replacement);
  }
}

bool RunGearStringToFireWStringHook(PPCContext& ctx, u8* base, u32 out_wstr, u32 in_gear_str) {
  if (!IsValidGuestPtr(in_gear_str)) return false;
  const std::string s = ReadGearString(base, in_gear_str);
  if (s.empty()) return false;

  if (applehead::nui::GetLogMenuButtons()) {
    static std::mutex mtx;
    static std::set<std::string> seen;
    if (seen.size() < 160u) {
      std::lock_guard<std::mutex> lk(mtx);
      if (seen.insert(s).second) {
        REXLOG_INFO("SHAPE360_GEAR_TO_WSTR: '{}'", s);
      }
    }
  }

  const std::string replacement = RewriteDynamicPromptText(s);
  if (replacement.empty()) return false;

  PPCContext saved = ctx;
  const u32 old_sp = ctx.r1.u32;
  const u32 new_sp = (old_sp - 512u) & ~15u;
  Wr32(base, new_sp, old_sp);
  ctx.r1.u32 = new_sp;
  const u32 gs_addr = new_sp + 128u;
  const u32 cstr_addr = new_sp + 160u;
  const size_t n = std::min<size_t>(replacement.size(), 240u);
  std::memcpy(base + cstr_addr, replacement.data(), n);
  base[cstr_addr + n] = '\0';
  Wr32(base, gs_addr + 0u, 0u);
  Wr32(base, gs_addr + 4u, 0u);
  Wr32(base, gs_addr + 8u, 0u);

  ctx.r3.u64 = gs_addr;
  ctx.r4.u64 = cstr_addr;
  __imp__sub_83003388(ctx, base);

  ctx.r3.u64 = out_wstr;
  ctx.r4.u64 = gs_addr;
  __imp__sub_82556D70(ctx, base);
  const rex::u64 res_r3 = ctx.r3.u64;

  ctx.r3.u64 = gs_addr + 4u;
  __imp__sub_822ABF10(ctx, base);

  ctx = saved;
  ctx.r3.u64 = res_r3;
  return true;
}

bool TryHandleCarouselGetCount(u8* base, u32 carousel_addr, u32& out_count) {
  auto& st = State();
  if (!EnsureOptionsCarousel(base, carousel_addr, st)) return false;
  out_count = static_cast<u32>(st.options_carousel.entries.size());
  return true;
}

bool TryHandleCarouselPopulateSlot(PPCContext& ctx, u8* base, u32 carousel_addr, u32 slot_idx,
                                   u32 item_idx) {
  auto& st = State();
  if (!EnsureOptionsCarousel(base, carousel_addr, st)) return false;
  auto& oc = st.options_carousel;
  if (item_idx >= oc.entries.size()) return false;

  oc.item_to_slot[item_idx] = slot_idx;
  oc.slot_to_item[slot_idx] = item_idx;
  const auto& e = oc.entries[item_idx];
  if (e.kind == VirtualOptionKind::kNativeForward ||
      e.kind == VirtualOptionKind::kNativeCreditsIntercept) {
    ctx.r5.u64 = e.native_idx;
    __imp__sub_82E62948(ctx, base);
    return true;
  }

  BuildVirtualOptionText(st, e.kind, tl_carousel_title, tl_carousel_desc);
  tl_carousel_loc_override_stage = 1;
  ctx.r5.u64 = 0u;
  __imp__sub_82E62948(ctx, base);
  tl_carousel_loc_override_stage = 0;
  return true;
}

bool TryHandleCarouselProcessSelection(PPCContext& ctx, u8* base, u32 carousel_addr) {
  auto& st = State();
  if (!EnsureOptionsCarousel(base, carousel_addr, st)) return false;

  st.carousel_last_tick_ms.store(SteadyNowMs(), std::memory_order_release);

  auto& oc = st.options_carousel;
  if (st.pending_original_credits.exchange(false, std::memory_order_acq_rel)) {
    for (size_t idx = 0; idx < oc.entries.size(); ++idx) {
      if (oc.entries[idx].kind == VirtualOptionKind::kNativeCreditsIntercept) {
        const u32 cur_flags = Rd32(base, carousel_addr + 96u);
        const u32 saved_idx = Rd32(base, carousel_addr + 88u);
        Wr32(base, carousel_addr + 88u, oc.entries[idx].native_idx);
        Wr32(base, carousel_addr + 96u, cur_flags | 0x40000000u);
        __imp__sub_82E5C6D0(ctx, base);
        Wr32(base, carousel_addr + 88u, saved_idx);
        return true;
      }
    }
  }

  const u32 flags = Rd32(base, carousel_addr + 96u);
  const bool native_confirm = ((flags & 0x40000000u) != 0u);
  const bool mouse_confirm = st.pending_carousel_confirm.exchange(false, std::memory_order_acq_rel);
  if (!native_confirm && !mouse_confirm) return false;

  u32 selected_idx = Rd32(base, carousel_addr + 88u);
  if (selected_idx >= oc.entries.size() && oc.centered_slot != 0xFFFFFFFFu) {
    auto sit = oc.slot_to_item.find(oc.centered_slot);
    if (sit != oc.slot_to_item.end()) {
      selected_idx = sit->second;
    }
  }
  if (selected_idx >= oc.entries.size()) return false;

  const auto& e = oc.entries[selected_idx];
  if (e.kind == VirtualOptionKind::kNativeCreditsIntercept) {
    Wr32(base, carousel_addr + 96u, flags & ~0x40000000u);
    NativeOptionsCallbacks cbs{};
    {
      std::lock_guard<std::mutex> lk(st.mtx);
      cbs = st.callbacks;
    }
    if (cbs.open_recomp_credits) {
      cbs.open_recomp_credits();
    } else {
      st.pending_original_credits.store(true, std::memory_order_release);
    }
    return true;
  }
  if (e.kind == VirtualOptionKind::kNativeForward) {
    Wr32(base, carousel_addr + 88u, e.native_idx);
    if (!native_confirm) {
      Wr32(base, carousel_addr + 96u, flags | 0x40000000u);
    }
    __imp__sub_82E5C6D0(ctx, base);
    Wr32(base, carousel_addr + 88u, selected_idx);
    return true;
  }

  Wr32(base, carousel_addr + 96u, flags & ~0x40000000u);
  ExecuteVirtualOption(st, e.kind);

  auto it = oc.item_to_slot.find(selected_idx);
  if (it != oc.item_to_slot.end()) {
    RefreshVirtualCarouselSlot(ctx, base, carousel_addr, it->second, selected_idx);
  }
  return true;
}

void OnCarouselSetCenteredSlot(u32 carousel_addr, u32 slot_idx) {
  auto& st = State();
  if (st.options_carousel.carousel_addr == carousel_addr) {
    st.options_carousel.centered_slot = slot_idx;
  }
}

bool IsOptionsCarouselActive() {
  const int64_t last = State().carousel_last_tick_ms.load(std::memory_order_acquire);
  return last > 0 && (SteadyNowMs() - last) < 250;
}

void RequestOptionsCarouselConfirm() {
  State().pending_carousel_confirm.store(true, std::memory_order_release);
}

void RequestOriginalCreditsContinue() {
  State().pending_original_credits.store(true, std::memory_order_release);
}

void OnFlashGotoAndPlayLabel(u8* base, u32 fh_ptr, u32 cstr_addr) {
  if (!applehead::nui::GetLogMenuButtons()) return;
  if (!IsValidGuestPtr(cstr_addr)) return;
  const char* s = rex::memory::GuestPtr<const char*>(base, cstr_addr);
  std::string lbl;
  for (int i = 0; i < 64 && s[i] != '\0'; ++i) {
    if (static_cast<unsigned char>(s[i]) >= 32 && static_cast<unsigned char>(s[i]) < 127) {
      lbl.push_back(s[i]);
    }
  }
  if (lbl.empty()) return;
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.mtx);
  char key[128];
  std::snprintf(key, sizeof(key), "FL:%#x|%s", fh_ptr, lbl.c_str());
  if (st.logged_labels.size() < 96u && st.logged_labels.insert(key).second) {
    REXLOG_INFO("Shape360_FlashGotoLabel: fh={:#x} label='{}'", fh_ptr, lbl);
  }
}

bool IsNativeOpcionesButtonActive() {
  return State().native_opciones_active.load(std::memory_order_acquire);
}

void SetNativeOpcionesInteraction(bool hovered, float dwell_progress) {
  auto& st = State();
  st.ext_opciones_hovered.store(hovered, std::memory_order_relaxed);
  st.ext_opciones_progress.store(std::clamp(dwell_progress, 0.0f, 1.0f),
                                 std::memory_order_relaxed);
}

void GetNativeOpcionesScreenCenter(float& out_nx, float& out_ny) {
  auto& st = State();
  out_nx = st.opciones_norm_x.load(std::memory_order_relaxed);
  out_ny = st.opciones_norm_y.load(std::memory_order_relaxed);
}

bool IsPointOverNativeOpciones(float cursor_nx, float cursor_ny) {
  auto& st = State();
  if (!IsMainMenuCurrentlyTicking(st, SteadyNowMs())) return false;
  const float cx = st.opciones_norm_x.load(std::memory_order_relaxed);
  const float cy = st.opciones_norm_y.load(std::memory_order_relaxed);
  return std::fabs(cursor_nx - cx) <= 0.165f && std::fabs(cursor_ny - cy) <= 0.085f;
}

bool TryClickNativeMainMenuButton(float cursor_nx, float cursor_ny) {
  if (!IsPointOverNativeOpciones(cursor_nx, cursor_ny)) return false;
  ExecuteButtonAction("open_native_options");
  return true;
}

namespace {

constexpr u32 kSentinelOpciones = 0xFFFFFF01u;

void ComputeZoneAnglesAndSide(float a_in, float b_in, bool has_fe, float fe_x, bool& out_is_right,
                              float& out_elev_deg, float& out_half_span_deg) {
  auto norm360 = [](float v) {
    while (v < 0.0f) v += 360.0f;
    while (v >= 360.0f) v -= 360.0f;
    return v;
  };
  float a = norm360(a_in);
  float b = norm360(b_in);
  if (std::fabs(b - a) > 180.0f) {
    if (a < b) a += 360.0f;
    else b += 360.0f;
  }
  const float mid360 = norm360(0.5f * (a + b));
  if (mid360 > 95.0f && mid360 < 265.0f) {
    out_is_right = false;
  } else if (mid360 < 85.0f || mid360 > 275.0f) {
    out_is_right = true;
  } else {
    out_is_right = has_fe ? (fe_x >= 0.0f) : true;
  }

  if (!out_is_right) {
    float elev = mid360 - 180.0f;
    while (elev > 180.0f) elev -= 360.0f;
    while (elev <= -180.0f) elev += 360.0f;
    out_elev_deg = elev;
  } else {
    float ang = mid360;
    if (ang >= 180.0f) ang -= 360.0f;
    out_elev_deg = -ang;
  }
  out_half_span_deg = 0.5f * std::fabs(b - a);
}

void PruneTrackedZonesLocked(EngineMenuState& st, int64_t now_ms) {
  st.tracked_zones.erase(
      std::remove_if(st.tracked_zones.begin(), st.tracked_zones.end(),
                     [now_ms](const EngineMenuState::TrackedZone& z) {
                       return (now_ms - z.last_seen_ms) > 250;
                     }),
      st.tracked_zones.end());

  if (st.pending_confirm_zone != 0u) {
    bool alive = false;
    for (const auto& z : st.tracked_zones) {
      if (z.zone_addr == st.pending_confirm_zone) {
        alive = true;
        break;
      }
    }
    if (now_ms >= st.pending_confirm_until_ms ||
        (!alive && (now_ms - st.pending_confirm_start_ms) > 120)) {
      st.pending_confirm_zone = 0u;
    }
  }
  if (st.pending_back_zone != 0u) {
    bool alive = false;
    for (const auto& z : st.tracked_zones) {
      if (z.zone_addr == st.pending_back_zone) {
        alive = true;
        break;
      }
    }
    if (now_ms >= st.pending_back_until_ms ||
        (!alive && (now_ms - st.pending_back_start_ms) > 120)) {
      st.pending_back_zone = 0u;
    }
  }
  if (st.pending_scroll_dir != 0 && now_ms >= st.pending_scroll_until_ms) {
    st.pending_scroll_dir = 0;
  }
}

void ReclassifyTrackedZonesLocked(EngineMenuState& st, int64_t now_ms) {
  const bool carousel_alive =
      (st.last_any_carousel_ms > 0 && (now_ms - st.last_any_carousel_ms) < 260) ||
      IsOptionsCarouselActive();
  if (carousel_alive) {
    if (st.carousel_first_seen_ms == 0) {
      st.carousel_first_seen_ms = now_ms;
    }
  } else {
    st.carousel_first_seen_ms = 0;
  }

  for (auto& z : st.tracked_zones) {
    z.is_child_zone = false;
  }
  for (const auto& p : st.tracked_zones) {
    for (u32 i = 0u; i < p.child_count; ++i) {
      for (auto& c : st.tracked_zones) {
        if (c.zone_addr == p.child_zones[i]) {
          c.is_child_zone = true;
        }
      }
    }
  }

  const bool main_menu = IsMainMenuCurrentlyTicking(st, now_ms);

  int left_normals = 0;
  int right_normals = 0;
  for (auto& z : st.tracked_zones) {
    z.is_scroll_zone =
        (z.half_span_deg > 16.0f) ||
        (carousel_alive && z.is_right && std::fabs(z.elev_deg) > 34.0f);
    if (!z.state5 && !z.hidden && !z.is_scroll_zone && !z.is_child_zone) {
      if (z.is_right) ++right_normals;
      else ++left_normals;
    }
  }

  bool any_back = false;
  for (auto& z : st.tracked_zones) {
    z.is_back_zone = false;
    if (z.state5 || z.hidden || z.is_scroll_zone || z.is_child_zone) continue;
    const std::string up = ToUpperAscii(z.loc_key);
    const bool explicit_back = up.find("BACK") != std::string::npos ||
                               up.find("RETURN") != std::string::npos ||
                               up.find("CANCEL") != std::string::npos ||
                               up.find("PREV") != std::string::npos;
    if (explicit_back) {
      z.is_back_zone = true;
    } else if (!main_menu && !z.is_right && left_normals == 1 &&
               (right_normals >= 1 || carousel_alive)) {
      z.is_back_zone = true;
    }
    if (z.is_back_zone) any_back = true;
  }
  st.atomic_has_back_zone.store(any_back, std::memory_order_release);
}

bool ComputeDirectNavActiveLocked(const EngineMenuState& st, int64_t now_ms) {
  if (st.direct_nav_ui_suppressed) return false;
  if (applehead::nui::IsUsingVirtualKinect()) return true;
  return st.last_direct_input_ms > 0 && (now_ms - st.last_direct_input_ms) < 8000;
}

u32 FindScrollZoneLocked(const EngineMenuState& st, int dir) {
  u32 best = 0u;
  float best_score = -1e9f;
  for (const auto& z : st.tracked_zones) {
    if (z.state5 || z.hidden) continue;
    const float score = (dir < 0) ? z.elev_deg : -z.elev_deg;
    if (z.is_scroll_zone) {
      if ((dir < 0 && z.elev_deg > 10.0f) || (dir > 0 && z.elev_deg < -10.0f)) {
        if (score + 100.0f > best_score) {
          best_score = score + 100.0f;
          best = z.zone_addr;
        }
      }
    }
  }
  if (best != 0u) return best;
  for (const auto& z : st.tracked_zones) {
    if (z.state5 || z.hidden || !z.is_right) continue;
    const float score = (dir < 0) ? z.elev_deg : -z.elev_deg;
    if (score > best_score) {
      best_score = score;
      best = z.zone_addr;
    }
  }
  return best;
}

struct FocusCandidate {
  u32 id = 0u;
  bool is_right = false;
  bool is_back = false;
  float nx = 0.5f;
  float ny = 0.5f;
};

std::vector<FocusCandidate> BuildFocusCandidatesLocked(const EngineMenuState& st,
                                                       int64_t now_ms) {
  std::vector<FocusCandidate> out;
  for (const auto& z : st.tracked_zones) {
    if (z.state5 || z.hidden || z.is_scroll_zone || z.is_child_zone) continue;
    out.push_back({z.zone_addr, z.is_right, z.is_back_zone, z.screen_nx, z.screen_ny});
  }
  if (IsMainMenuCurrentlyTicking(st, now_ms)) {
    const float ox = st.opciones_norm_x.load(std::memory_order_relaxed);
    const float oy = st.opciones_norm_y.load(std::memory_order_relaxed);
    out.push_back({kSentinelOpciones, false, false, ox, oy});
  }
  std::sort(out.begin(), out.end(), [](const FocusCandidate& a, const FocusCandidate& b) {
    if (a.is_right != b.is_right) return !a.is_right;
    if (std::fabs(a.ny - b.ny) > 0.03f) return a.ny < b.ny;
    return a.id < b.id;
  });
  return out;
}

bool IsZoneOrChildOfLocked(const EngineMenuState& st, u32 target_zone,
                           const EngineMenuState::TrackedZone& z) {
  if (target_zone == 0u) return false;
  if (z.zone_addr == target_zone) return true;
  for (const auto& p : st.tracked_zones) {
    if (p.zone_addr == target_zone) {
      for (u32 i = 0u; i < p.child_count; ++i) {
        if (p.child_zones[i] == z.zone_addr) return true;
      }
      break;
    }
  }
  return false;
}

bool WantZoneActiveLocked(const EngineMenuState& st, const EngineMenuState::TrackedZone& z,
                          int64_t now_ms) {
  if (st.pending_scroll_dir != 0 && now_ms < st.pending_scroll_until_ms) {
    const u32 sz = FindScrollZoneLocked(st, st.pending_scroll_dir);
    return sz != 0u && z.zone_addr == sz;
  }
  if (st.pending_confirm_zone != 0u && now_ms < st.pending_confirm_until_ms) {
    return IsZoneOrChildOfLocked(st, st.pending_confirm_zone, z);
  }
  if (st.pending_back_zone != 0u && now_ms < st.pending_back_until_ms) {
    return IsZoneOrChildOfLocked(st, st.pending_back_zone, z);
  }
  return false;
}

void TriggerZoneConfirmLocked(EngineMenuState& st, u32 zone_addr, int64_t now_ms) {
  bool side = false;
  for (const auto& z : st.tracked_zones) {
    if (z.zone_addr == zone_addr) {
      side = z.is_right;
      break;
    }
  }
  st.pending_back_zone = 0u;
  st.pending_confirm_zone = zone_addr;
  st.pending_confirm_side = side;
  st.pending_confirm_start_ms = now_ms;
  st.pending_confirm_until_ms = now_ms + 950;
}

void TriggerZoneBackLocked(EngineMenuState& st, u32 zone_addr, int64_t now_ms) {
  bool side = false;
  for (const auto& z : st.tracked_zones) {
    if (z.zone_addr == zone_addr) {
      side = z.is_right;
      break;
    }
  }
  st.pending_confirm_zone = 0u;
  st.pending_back_zone = zone_addr;
  st.pending_back_side = side;
  st.pending_back_start_ms = now_ms;
  st.pending_back_until_ms = now_ms + 950;
}

}

void OnCircularTriggerZoneEvalPost(PPCContext& ctx, u8* base, u32 zone_addr) {
  if (!IsValidGuestPtr(zone_addr)) return;
  const float start_ang = RdF32(base, zone_addr + 896u);
  const float end_ang = RdF32(base, zone_addr + 900u);
  const float min_r = RdF32(base, zone_addr + 904u);
  const float max_r = RdF32(base, zone_addr + 908u);
  if (!std::isfinite(start_ang) || !std::isfinite(end_ang) || !std::isfinite(min_r) ||
      !std::isfinite(max_r) || min_r < 100.0f || max_r <= min_r) {
    return;
  }

  const u32 st_obj = Rd32(base, zone_addr + 436u);
  const u32 fe_addr = Rd32(base, zone_addr + 388u);
  const u32 orig_res = ctx.r3.u32;
  const bool state5 =
      ((orig_res & 0x40u) != 0u) || (IsValidGuestPtr(st_obj) && Rd32(base, st_obj + 72u) == 5u);
  const bool has_fe = IsValidGuestPtr(fe_addr) && Rd32(base, fe_addr) == kVtFireEntity;
  const bool hidden = has_fe && (Rd32(base, fe_addr + 984u) == 0u);

  float fe_x = 0.0f;
  float fe_y = 0.0f;
  float fe_z = 0.0f;
  float mat_x = 0.0f;
  float mat_y = 0.0f;
  float mat_z = 0.0f;
  u32 resolved_mc = 0u;
  std::string loc_key;
  if (has_fe) {
    NativeButtonInfo info{};
    InspectFireEntity(base, fe_addr, info);
    fe_x = info.pos_x;
    fe_y = info.pos_y;
    fe_z = info.pos_z;
    mat_x = RdF32(base, fe_addr + 388u + 48u);
    mat_y = RdF32(base, fe_addr + 388u + 52u);
    mat_z = RdF32(base, fe_addr + 388u + 56u);
    loc_key = std::move(info.loc_key);
    const u32 mc944 = Rd32(base, fe_addr + 944u);
    if (IsValidGuestPtr(mc944) && Rd32(base, mc944) == kVtFireMovieClip &&
        Rd32(base, mc944 + 488u) != 0u) {
      resolved_mc = mc944;
    } else if (IsValidGuestPtr(info.anim_mc) && Rd32(base, info.anim_mc) == kVtFireMovieClip &&
               Rd32(base, info.anim_mc + 488u) != 0u) {
      resolved_mc = info.anim_mc;
    }
  }

  bool is_right = false;
  float elev_deg = 0.0f;
  float half_span_deg = 0.0f;
  ComputeZoneAnglesAndSide(start_ang, end_ang, has_fe, fe_x, is_right, elev_deg, half_span_deg);

  float pnx = 0.0f;
  float pny = 0.0f;
  bool projected = false;
  if (has_fe) {
    if (std::isfinite(mat_x) && std::isfinite(mat_y) && std::isfinite(mat_z) &&
        (std::fabs(mat_x) > 0.01f || std::fabs(mat_y) > 0.01f || std::fabs(mat_z) > 0.01f) &&
        applehead::gfx::ProjectWorldPointToScreen(mat_x, mat_y, mat_z, pnx, pny) &&
        pnx >= 0.04f && pnx <= 0.96f && pny >= 0.10f && pny <= 0.90f) {
      projected = true;
    } else if (applehead::gfx::ProjectWorldPointToScreen(fe_x, fe_y, fe_z, pnx, pny) &&
               pnx >= 0.04f && pnx <= 0.96f && pny >= 0.10f && pny <= 0.90f) {
      projected = true;
    }
  }
  if (!projected) {
    pnx = is_right ? 0.70f : 0.30f;
    pny = std::clamp(0.50f - elev_deg / 160.0f, 0.18f, 0.84f);
  }

  const int64_t now_ms = SteadyNowMs();
  auto& st = State();
  bool direct_nav = false;
  bool active = false;
  u32 flash_mc = 0u;
  bool flash_want_hover = false;
  bool flash_transition = false;
  {
    std::lock_guard<std::mutex> lk(st.dm_mtx);
    EngineMenuState::TrackedZone* slot = nullptr;
    for (auto& z : st.tracked_zones) {
      if (z.zone_addr == zone_addr) {
        slot = &z;
        break;
      }
    }
    if (!slot) {
      st.tracked_zones.emplace_back();
      slot = &st.tracked_zones.back();
    }
    slot->zone_addr = zone_addr;
    slot->st_obj = st_obj;
    slot->fe_addr = fe_addr;
    if (resolved_mc != 0u) slot->default_mc = resolved_mc;
    else if (!has_fe) slot->default_mc = 0u;
    if (!loc_key.empty()) slot->loc_key = std::move(loc_key);
    slot->state5 = state5;
    slot->is_right = is_right;
    slot->hidden = hidden;
    slot->child_count = 0u;
    const u32 subc = Rd32(base, zone_addr + 336u) >> 3;
    const u32 subp = Rd32(base, zone_addr + 344u);
    if (IsValidGuestPtr(subp) && subc > 0u && subc <= 16u) {
      for (u32 i = 0u; i < subc && slot->child_count < 4u; ++i) {
        const u32 child = Rd32(base, subp + i * 24u + 12u);
        if (IsValidGuestPtr(child)) {
          slot->child_zones[slot->child_count++] = child;
        }
      }
    }
    slot->elev_deg = elev_deg;
    slot->half_span_deg = half_span_deg;
    slot->screen_nx = pnx;
    slot->screen_ny = pny;
    slot->last_seen_ms = now_ms;

    PruneTrackedZonesLocked(st, now_ms);
    ReclassifyTrackedZonesLocked(st, now_ms);

    direct_nav = ComputeDirectNavActiveLocked(st, now_ms);
    st.atomic_direct_nav_active.store(direct_nav, std::memory_order_release);
    if (direct_nav) {
      active = WantZoneActiveLocked(st, *slot, now_ms);
    }

    const u32 cur_mc = slot->default_mc;
    if (IsValidGuestPtr(cur_mc) && Rd32(base, cur_mc) == kVtFireMovieClip &&
        Rd32(base, cur_mc + 488u) != 0u) {
      const bool want_hover =
          direct_nav && !slot->state5 && !slot->hidden && !slot->is_scroll_zone &&
          (st.focused_zone == zone_addr || IsZoneOrChildOfLocked(st, st.focused_zone, *slot));
      if (want_hover != slot->native_flash_hovered) {
        slot->native_flash_hovered = want_hover;
        flash_mc = cur_mc;
        flash_want_hover = want_hover;
        flash_transition = true;
      }
    }
  }

  if (flash_transition) {
    PlayFireMovieClipLabel(ctx, base, flash_mc, flash_want_hover ? "Hover" : "Idle");
  }

  if (!direct_nav) {
    return;
  }

  if (state5) {
    ctx.r3.u64 = 0x40u;
  } else {
    ctx.r3.u64 = active ? 1u : 0u;
  }
}

void OnCircularTriggerStateStepPre(PPCContext& ctx, u8* base, u32 st_obj_addr) {
  (void)base;
  if (!IsValidGuestPtr(st_obj_addr)) return;
  const int64_t now_ms = SteadyNowMs();
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.dm_mtx);
  if (!ComputeDirectNavActiveLocked(st, now_ms)) {
    return;
  }
  for (const auto& z : st.tracked_zones) {
    if (z.st_obj == st_obj_addr && WantZoneActiveLocked(st, z, now_ms)) {
      ctx.r4.u64 = std::max<u32>(ctx.r4.u32 * 14u, 280u);
      return;
    }
  }
}

void OnAnyCarouselTick(u8* base, u32 carousel_addr) {
  if (!IsValidGuestPtr(carousel_addr)) return;
  const int64_t now_ms = SteadyNowMs();
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.dm_mtx);
  st.last_any_carousel_addr = carousel_addr;
  st.last_any_carousel_ms = now_ms;
  if (now_ms < st.pending_any_carousel_confirm_until_ms) {
    const u32 flags = Rd32(base, carousel_addr + 96u);
    Wr32(base, carousel_addr + 96u, flags | 0x40000000u);
    st.pending_any_carousel_confirm_until_ms = 0;
  }
}

DirectMenuInputFeedback UpdateDirectMenuInput(const DirectMenuInputFrame& in) {
  DirectMenuInputFeedback fb{};
  const int64_t now_ms = SteadyNowMs();
  auto& st = State();

  bool trigger_opciones = false;
  bool trigger_quit_prompt = false;
  bool trigger_guide_pause = false;

  {
    std::lock_guard<std::mutex> lk(st.dm_mtx);
    PruneTrackedZonesLocked(st, now_ms);
    ReclassifyTrackedZonesLocked(st, now_ms);

    st.direct_nav_ui_suppressed = in.overlay_open || in.freecam_active;
    if (in.overlay_open || in.freecam_active) {
      st.atomic_direct_nav_active.store(false, std::memory_order_release);
      return fb;
    }

    if (in.move_up || in.move_down || in.move_left || in.move_right || in.confirm ||
        in.back || in.page_prev || in.page_next || in.mouse_moved || in.mouse_click ||
        std::fabs(in.mouse_wheel) > 0.05f) {
      st.last_direct_input_ms = now_ms;
    }

    const bool direct_nav = ComputeDirectNavActiveLocked(st, now_ms);
    st.atomic_direct_nav_active.store(direct_nav, std::memory_order_release);

    const auto cands = BuildFocusCandidatesLocked(st, now_ms);
    const bool carousel_open =
        IsOptionsCarouselActive() ||
        (st.last_any_carousel_ms > 0 && (now_ms - st.last_any_carousel_ms) < 260);
    const bool main_menu_now = IsMainMenuCurrentlyTicking(st, now_ms);
    const bool has_menus = !cands.empty() || carousel_open;

    if (main_menu_now && !carousel_open) {
      if (st.main_menu_stable_since_ms == 0) {
        st.main_menu_stable_since_ms = now_ms;
      }
    } else {
      st.main_menu_stable_since_ms = 0;
    }
    if (has_menus || main_menu_now) {
      st.last_any_menu_seen_ms = now_ms;
    }

    if (!cands.empty()) {
      bool found = false;
      for (const auto& c : cands) {
        if (c.id == st.focused_zone) {
          found = true;
          break;
        }
      }
      if (!found) {
        st.focused_zone = cands.front().id;
        for (const auto& c : cands) {
          if (carousel_open && c.is_right) {
            st.focused_zone = c.id;
            break;
          }
          if (!c.is_back) {
            st.focused_zone = c.id;
            break;
          }
        }
      }
    } else {
      st.focused_zone = 0u;
    }

    u32 mouse_hit_id = 0u;
    if ((in.mouse_moved || (in.mouse_click && !in.pointer_captured)) && has_menus) {
      st.focus_from_mouse = true;
      if (IsPointOverNativeOpciones(in.mouse_nx, in.mouse_ny)) {
        st.focused_zone = kSentinelOpciones;
        mouse_hit_id = kSentinelOpciones;
      } else {
        float best_d2 = 1e9f;
        u32 best_id = 0u;
        for (const auto& c : cands) {
          if (c.id == kSentinelOpciones) continue;
          const float dx = in.mouse_nx - c.nx;
          const float dy = in.mouse_ny - c.ny;
          if (std::fabs(dx) <= 0.22f && std::fabs(dy) <= 0.085f) {
            const float d2 = dx * dx + dy * dy;
            if (d2 < best_d2) {
              best_d2 = d2;
              best_id = c.id;
            }
          }
        }
        if (best_id != 0u) {
          st.focused_zone = best_id;
          mouse_hit_id = best_id;
        }
      }
    }

    bool focused_is_back = false;
    bool focused_is_right = false;
    float focused_nx = 0.5f;
    float focused_ny = 0.5f;
    int right_cnt = 0;
    for (const auto& c : cands) {
      if (c.is_right) ++right_cnt;
      if (c.id == st.focused_zone) {
        focused_is_back = c.is_back;
        focused_is_right = c.is_right;
        focused_nx = c.nx;
        focused_ny = c.ny;
      }
    }
    const bool use_carousel_scroll = carousel_open && (right_cnt <= 1) && !focused_is_back;
    const u32 prev_focused = st.focused_zone;

    if ((in.page_prev || in.page_next) && carousel_open) {
      st.pending_scroll_dir = in.page_prev ? -1 : 1;
      st.pending_scroll_until_ms = now_ms + 240;
      fb.scrolled = true;
    } else if (std::fabs(in.mouse_wheel) > 0.05f && carousel_open) {
      st.pending_scroll_dir = (in.mouse_wheel > 0.0f) ? -1 : 1;
      st.pending_scroll_until_ms = now_ms + 160;
      fb.scrolled = true;
    }

    if (in.move_up || in.move_down || in.move_left || in.move_right) {
      st.focus_from_mouse = false;
      if (use_carousel_scroll && (in.move_up || in.move_down)) {
        st.pending_scroll_dir = in.move_up ? -1 : 1;
        st.pending_scroll_until_ms = now_ms + 160;
        fb.scrolled = true;
      } else if (!cands.empty()) {
        const float vx = in.move_right ? 1.0f : (in.move_left ? -1.0f : 0.0f);
        const float vy = in.move_down ? 1.0f : (in.move_up ? -1.0f : 0.0f);
        u32 best_id = 0u;
        float best_score = 1e9f;
        for (const auto& c : cands) {
          if (c.id == st.focused_zone) continue;
          const float dx = c.nx - focused_nx;
          const float dy = c.ny - focused_ny;
          const float dist = std::hypot(dx, dy);
          if (dist < 0.005f) continue;
          const float proj = dx * vx + dy * vy;
          const float perp = std::fabs(dx * vy - dy * vx);
          if (proj > 0.015f && proj >= 0.36f * dist) {
            const float score = proj + 2.35f * perp;
            if (score < best_score) {
              best_score = score;
              best_id = c.id;
            }
          }
        }
        if (best_id == 0u && (in.move_up || in.move_down)) {
          if (carousel_open) {
            st.pending_scroll_dir = in.move_up ? -1 : 1;
            st.pending_scroll_until_ms = now_ms + 160;
            fb.scrolled = true;
          } else {
            float wrap_best = 1e9f;
            for (const auto& c : cands) {
              if (c.id == st.focused_zone) continue;
              if (c.is_right != focused_is_right && std::fabs(c.nx - focused_nx) > 0.25f) continue;
              const float edge_y = in.move_up ? -c.ny : c.ny;
              const float score = edge_y + 1.8f * std::fabs(c.nx - focused_nx);
              if (score < wrap_best) {
                wrap_best = score;
                best_id = c.id;
              }
            }
          }
        }
        if (best_id != 0u) {
          st.focused_zone = best_id;
        }
      }
    }
    if (st.focused_zone != prev_focused && st.focused_zone != 0u) {
      fb.focus_moved = true;
    }

    if (in.confirm) {
      if (IsOptionsCarouselActive()) {
        RequestOptionsCarouselConfirm();
        fb.confirmed = true;
      } else if (st.focused_zone == kSentinelOpciones) {
        trigger_opciones = true;
        fb.confirmed = true;
      } else if (st.focused_zone != 0u) {
        TriggerZoneConfirmLocked(st, st.focused_zone, now_ms);
        fb.confirmed = true;
        if (carousel_open && focused_is_right) {
          st.pending_any_carousel_confirm_until_ms = now_ms + 250;
        }
      } else if (carousel_open) {
        st.pending_any_carousel_confirm_until_ms = now_ms + 250;
        fb.confirmed = true;
      }
    }

    if (in.mouse_click && !in.pointer_captured && has_menus) {
      if (mouse_hit_id == kSentinelOpciones) {
        trigger_opciones = true;
        fb.confirmed = true;
      } else if (mouse_hit_id != 0u) {
        TriggerZoneConfirmLocked(st, mouse_hit_id, now_ms);
        fb.confirmed = true;
        if (carousel_open) {
          st.pending_any_carousel_confirm_until_ms = now_ms + 250;
        }
      } else if (IsOptionsCarouselActive() && in.mouse_nx >= 0.45f && in.mouse_nx <= 0.98f &&
                 in.mouse_ny >= 0.22f && in.mouse_ny <= 0.78f) {
        RequestOptionsCarouselConfirm();
        fb.confirmed = true;
      } else if (carousel_open && in.mouse_nx >= 0.45f && in.mouse_nx <= 0.98f &&
                 in.mouse_ny >= 0.28f && in.mouse_ny <= 0.68f) {
        st.pending_any_carousel_confirm_until_ms = now_ms + 250;
        fb.confirmed = true;
      }
    }

    if (in.back) {
      if (st.pending_back_zone == 0u && (now_ms - st.last_back_action_ms) >= 650) {
        u32 back_id = 0u;
        for (const auto& c : cands) {
          if (c.is_back) {
            back_id = c.id;
            break;
          }
        }
        if (back_id == 0u && carousel_open) {
          for (const auto& c : cands) {
            if (!c.is_right && c.id != kSentinelOpciones) {
              back_id = c.id;
              break;
            }
          }
        }
        if (back_id != 0u) {
          st.last_back_action_ms = now_ms;
          TriggerZoneBackLocked(st, back_id, now_ms);
          fb.backed = true;
        } else if (main_menu_now && !carousel_open) {
          if (st.main_menu_stable_since_ms > 0 &&
              (now_ms - st.main_menu_stable_since_ms) >= 900) {
            st.last_back_action_ms = now_ms;
            trigger_quit_prompt = true;
            fb.backed = true;
          }
        } else if (cands.empty() && !carousel_open &&
                   (st.last_any_menu_seen_ms == 0 ||
                    (now_ms - st.last_any_menu_seen_ms) >= 2500)) {
          st.last_back_action_ms = now_ms;
          trigger_guide_pause = true;
          fb.backed = true;
        }
      }
    }

    const bool hover_opciones = (st.focused_zone == kSentinelOpciones) && main_menu_now;
    const bool confirm_opciones =
        trigger_opciones || (st.pending_confirm_zone == kSentinelOpciones);
    if (main_menu_now) {
      SetNativeOpcionesInteraction(hover_opciones, confirm_opciones ? 1.0f : 0.0f);
    } else if (st.native_opciones_active.load(std::memory_order_acquire)) {
      SetNativeOpcionesInteraction(false, 0.0f);
    }
  }

  if (trigger_opciones) {
    ExecuteButtonAction("open_native_options");
  } else if (trigger_quit_prompt) {
    NativeOptionsCallbacks cbs{};
    {
      std::lock_guard<std::mutex> lk(st.mtx);
      cbs = st.callbacks;
    }
    if (cbs.request_quit_prompt) {
      cbs.request_quit_prompt();
    } else if (cbs.request_exit_game) {
      cbs.request_exit_game();
    }
  } else if (trigger_guide_pause) {
    applehead::nui::TriggerGuidePauseNow();
  }
  return fb;
}

bool IsDirectMenuNavActive() {
  return State().atomic_direct_nav_active.load(std::memory_order_acquire);
}

bool HasActiveDirectMenuBackZone() {
  return State().atomic_has_back_zone.load(std::memory_order_acquire);
}

void RequestNativeBackNavigation() {
  const int64_t now_ms = SteadyNowMs();
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.dm_mtx);
  PruneTrackedZonesLocked(st, now_ms);
  ReclassifyTrackedZonesLocked(st, now_ms);
  if (st.pending_back_zone != 0u || (now_ms - st.last_back_action_ms) < 650) {
    return;
  }
  const auto cands = BuildFocusCandidatesLocked(st, now_ms);
  for (const auto& c : cands) {
    if (c.is_back) {
      st.last_back_action_ms = now_ms;
      TriggerZoneBackLocked(st, c.id, now_ms);
      return;
    }
  }
  for (const auto& c : cands) {
    if (!c.is_right && c.id != kSentinelOpciones) {
      st.last_back_action_ms = now_ms;
      TriggerZoneBackLocked(st, c.id, now_ms);
      return;
    }
  }
}

DirectMenuFocusVisual GetDirectMenuFocusVisual() {
  DirectMenuFocusVisual vis{};
  const int64_t now_ms = SteadyNowMs();
  auto& st = State();
  std::lock_guard<std::mutex> lk(st.dm_mtx);
  PruneTrackedZonesLocked(st, now_ms);
  if (st.direct_nav_ui_suppressed ||
      !st.atomic_direct_nav_active.load(std::memory_order_acquire)) {
    return vis;
  }
  const auto cands = BuildFocusCandidatesLocked(st, now_ms);
  vis.zone_count = static_cast<int>(cands.size());
  vis.is_carousel = IsOptionsCarouselActive() ||
                    (st.last_any_carousel_ms > 0 && (now_ms - st.last_any_carousel_ms) < 260);
  if (vis.is_carousel) {
    for (const auto& c : cands) {
      if (c.id == st.focused_zone && c.is_back) {
        vis.visible = true;
        vis.nx = c.nx;
        vis.ny = c.ny;
        vis.is_back = true;
        return vis;
      }
    }
    vis.visible = true;
    vis.nx = 0.80f;
    vis.ny = 0.54f;
    vis.is_back = false;
    return vis;
  }
  if (cands.empty() || st.focused_zone == 0u) {
    return vis;
  }
  for (const auto& c : cands) {
    if (c.id == st.focused_zone) {
      vis.visible = true;
      vis.nx = c.nx;
      vis.ny = c.ny;
      vis.is_options_btn = (c.id == kSentinelOpciones);
      vis.is_back = c.is_back;
      if (vis.is_options_btn) {
        vis.has_native_glow = IsNativeOpcionesButtonActive();
      } else {
        for (const auto& z : st.tracked_zones) {
          if (z.zone_addr == c.id) {
            vis.has_native_glow = z.native_flash_hovered;
            break;
          }
        }
      }
      return vis;
    }
  }
  return vis;
}

}
