#pragma once

namespace rex::kernel {
class TitleRuntime;
}

namespace rex::ui {
class IUISystem;
}

namespace applehead::achievements {

void InitForTitle(rex::kernel::TitleRuntime& title, rex::ui::IUISystem* ui);
void TickFrame(rex::ui::IUISystem* ui);
void Shutdown();

}
