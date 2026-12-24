#pragma once
#include "Misc/Paths.h"

// The packaged application reads only the selected rig and motion data
// from the cooked archive. User preferences and thumbnails stay writable.
inline FString CompanionDataDir() {
#if WITH_EDITOR
    return FPaths::ProjectSavedDir();
#else
    return FPaths::ProjectContentDir()/TEXT("CompanionData");
#endif
}
