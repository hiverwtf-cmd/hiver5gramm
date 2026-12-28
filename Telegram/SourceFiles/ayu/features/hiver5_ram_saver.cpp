// Hiver5Gramm low-RAM optimization engine.
// Based on AyuGram Desktop (Copyright @Radolyn, 2026).
#include "ayu/features/hiver5_ram_saver.h"

#include "ayu/ayu_settings.h"
#include "ayu/data/ayu_database.h"
#include "base/timer.h"
#include "core/application.h"
#include "data/data_session.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"

#include <QtGui/QPixmapCache>

#include <algorithm>

#ifdef Q_OS_WIN
#include <malloc.h>
#include <windows.h>
#include <psapi.h>
#elif defined(Q_OS_LINUX)
#include <malloc.h>
#endif

namespace Hiver5RamSaver {
namespace {

constexpr auto kLowRamPixmapCacheKb = 4096;
constexpr auto kDefaultPixmapCacheKb = 10240;
constexpr auto kMinimizeTrimDelayMs = crl::time(2000);
constexpr auto kMinTrimIntervalSec = 15;

base::Timer &PeriodicTimer() {
	static auto timer = base::Timer([] {
		if (!AyuSettings::getInstance().hiver5LowRamMode()) {
			return;
		}
		TrimMemory(false);
	});
	return timer;
}

base::Timer &MinimizeTrimTimer() {
	static auto timer = base::Timer([] {
		if (!AyuSettings::getInstance().hiver5LowRamMode()
			|| !AyuSettings::getInstance().hiver5TrimOnMinimize()) {
			return;
		}
		TrimMemory(true);
	});
	return timer;
}

void ApplyPixmapCacheLimit() {
	const auto limit = AyuSettings::getInstance().hiver5LowRamMode()
		? kLowRamPixmapCacheKb
		: kDefaultPixmapCacheKb;
	QPixmapCache::setCacheLimit(limit);
}

void ReleaseOsMemory() {
#ifdef Q_OS_WIN
	_heapmin();
	const auto process = GetCurrentProcess();
	SetProcessWorkingSetSizeEx(
		process,
		static_cast<SIZE_T>(-1),
		static_cast<SIZE_T>(-1),
		0);

	using EmptyWorkingSetFn = BOOL (WINAPI *)(HANDLE);
	static const auto emptyWorkingSet = []() -> EmptyWorkingSetFn {
		if (const auto kernel32 = GetModuleHandleW(L"kernel32.dll")) {
			if (const auto fn = reinterpret_cast<EmptyWorkingSetFn>(
					GetProcAddress(kernel32, "K32EmptyWorkingSet"))) {
				return fn;
			}
		}
		if (const auto psapi = LoadLibraryW(L"psapi.dll")) {
			return reinterpret_cast<EmptyWorkingSetFn>(
				GetProcAddress(psapi, "EmptyWorkingSet"));
		}
		return nullptr;
	}();
	if (emptyWorkingSet) {
		emptyWorkingSet(process);
	}
#elif defined(Q_OS_LINUX)
	malloc_trim(0);
#endif
}

} // namespace

void Initialize() {
	ApplyPixmapCacheLimit();

	const auto &settings = AyuSettings::getInstance();
	const auto intervalSec = std::max(
		kMinTrimIntervalSec,
		settings.hiver5TrimIntervalSeconds());
	PeriodicTimer().cancel();
	if (settings.hiver5LowRamMode()) {
		PeriodicTimer().callEach(crl::time(intervalSec) * 1000);
	}
}

void TrimMemory(bool aggressive) {
	if (!Core::IsAppLaunched()
		|| !Core::App().domain().started()
		|| Core::Quitting()) {
		return;
	}

	ApplyPixmapCacheLimit();
	QPixmapCache::clear();

	const auto &settings = AyuSettings::getInstance();
	if (aggressive || settings.hiver5UnloadInactiveChats()) {
		for (const auto &[index, account] : Core::App().domain().accounts()) {
			if (!account) {
				continue;
			}
			if (const auto session = account->maybeSession()) {
				session->data().unloadAllHeavyViewParts();
			}
		}
	}

	AyuDatabase::shrinkMemory();
	ReleaseOsMemory();
}

void OnWindowHiddenOrMinimized() {
	const auto &settings = AyuSettings::getInstance();
	if (!settings.hiver5LowRamMode() || !settings.hiver5TrimOnMinimize()) {
		return;
	}
	MinimizeTrimTimer().callOnce(kMinimizeTrimDelayMs);
}

int CurrentMemoryUsageMb() {
#ifdef Q_OS_WIN
	using GetProcessMemoryInfoFn = BOOL (WINAPI *)(
		HANDLE,
		PPROCESS_MEMORY_COUNTERS,
		DWORD);
	static const auto getMemInfo = []() -> GetProcessMemoryInfoFn {
		if (const auto kernel32 = GetModuleHandleW(L"kernel32.dll")) {
			if (const auto fn = reinterpret_cast<GetProcessMemoryInfoFn>(
					GetProcAddress(kernel32, "K32GetProcessMemoryInfo"))) {
				return fn;
			}
		}
		if (const auto psapi = LoadLibraryW(L"psapi.dll")) {
			return reinterpret_cast<GetProcessMemoryInfoFn>(
				GetProcAddress(psapi, "GetProcessMemoryInfo"));
		}
		return nullptr;
	}();
	if (!getMemInfo) {
		return 0;
	}
	PROCESS_MEMORY_COUNTERS pmc = {};
	pmc.cb = sizeof(pmc);
	if (getMemInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
		return static_cast<int>(pmc.WorkingSetSize / (1024ULL * 1024ULL));
	}
#endif
	return 0;
}

} // namespace Hiver5RamSaver
