#include "recomp_achievements_bridge.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <string>
#include <thread>

#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/title.h>
#include <rex/ui/ui_system.h>
#include <rex/xam/achievement_manager.h>
#include <rl_achievements.h>

#include "version.h"

namespace applehead::achievements {

namespace {

std::atomic<bool> g_initialized{false};
rex::ScopeGuard g_unlock_guard;
bool g_quiet_applied = false;

void ApplyQuietToastsIfRequested(rex::ui::IUISystem* ui) {
  if (!ui) {
    return;
  }
  if (rl_ach_quiet_toasts() != 0 && !g_quiet_applied) {
    g_quiet_applied = true;
    const auto res = ui->GetSettings().achievement_toasts.Set(false);
    if (res) {
      REXLOG_INFO("RecompAchievements: launcher quiet mode enabled (ui.achievement_toasts=false)");
    } else {
      REXLOG_INFO("RecompAchievements: launcher quiet mode acknowledged after settings freeze");
    }
  }
}

}

void InitForTitle(rex::kernel::TitleRuntime& title, rex::ui::IUISystem* ui) {
  Shutdown();

  const auto cache_res = title.WriteAchievementCache();
  if (cache_res) {
    REXLOG_INFO("RecompAchievements: WriteAchievementCache completed for title {:08X}",
                title.GetTitleID());
  } else {
    REXLOG_WARN("RecompAchievements: WriteAchievementCache warning: {}",
                cache_res.error().GetDescription());
  }

  rl_ach_set_info("applehead-re-experience", APPLEHEAD_VERSION_STR);

  auto& mgr = title.GetAchievementManager();
  const auto achs = mgr.ListAchievements();
  for (const auto& ach : achs) {
    const std::string& desc =
        !ach.description.empty() ? ach.description : ach.unachieved_description;
    rl_ach_native_define(ach.id, ach.label.c_str(), desc.c_str(), ach.gamerscore);
  }

  g_unlock_guard = mgr.RegisterUnlockCallback([](const rex::xam::AchievementEvent& ev) {
    if (!g_initialized.load(std::memory_order_acquire)) {
      return;
    }
    rl_ach_native(ev.achievement.id);
    REXLOG_INFO("RecompAchievements: native unlock id={} ({})", ev.achievement.id,
                ev.achievement.label);
  });

  const int connected = rl_ach_init("x360", nullptr, nullptr);
  g_initialized.store(true, std::memory_order_release);

  size_t earlier_count = 0;
  for (const auto& ach : achs) {
    if (mgr.IsUnlocked(ach.id)) {
      rl_ach_native_earlier(ach.id);
      ++earlier_count;
    }
  }

  if (connected != 0) {
    for (int i = 0; i < 6 && rl_ach_quiet_toasts() == 0; ++i) {
      rl_ach_frame();
      if (rl_ach_quiet_toasts() != 0) {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  } else {
    rl_ach_frame();
  }
  ApplyQuietToastsIfRequested(ui);

  REXLOG_INFO("RecompAchievements: initialized (defined={}, earlier={}, connected={})",
              achs.size(), earlier_count, connected != 0);
}

void TickFrame(rex::ui::IUISystem* ui) {
  if (!g_initialized.load(std::memory_order_acquire)) {
    return;
  }
  rl_ach_frame();
  ApplyQuietToastsIfRequested(ui);
}

void Shutdown() {
  g_unlock_guard = {};
  if (g_initialized.exchange(false, std::memory_order_acq_rel)) {
    rl_ach_shutdown();
  }
  g_quiet_applied = false;
}

}
