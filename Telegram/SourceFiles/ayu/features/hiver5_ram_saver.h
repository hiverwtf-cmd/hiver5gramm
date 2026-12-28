// Hiver5Gramm low-RAM optimization engine.
// Based on AyuGram Desktop (Copyright @Radolyn, 2026).
#pragma once

namespace Hiver5RamSaver {

void Initialize();
void TrimMemory(bool aggressive = false);
void OnWindowHiddenOrMinimized();
[[nodiscard]] int CurrentMemoryUsageMb();

} // namespace Hiver5RamSaver
