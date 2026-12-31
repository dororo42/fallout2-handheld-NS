#include "platform/switch/switch_platform.h"

#ifdef __SWITCH__

#include <sys/stat.h>
#include <unistd.h>

#include <switch.h>
#include <switch/runtime/devices/fs_dev.h>

#include <SDL.h>

namespace fallout {

bool switchMountAndEnterGameFolder(const char* gameFolder)
{
    // The default libnx __appInit has already initialised fs; mounting the
    // SD card here keeps the dependency on libnx local to this file.
    if (!fsdevMountSdmc()) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Switch: failed to mount the SD card");
    }

    mkdir("sdmc:/switch", 0777);
    mkdir(gameFolder, 0777);

    if (chdir(gameFolder) != 0) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Switch: failed to chdir to '%s'", gameFolder);
        return false;
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Switch: game folder is '%s'", gameFolder);
    return true;
}

void switchUnmountSd()
{
    fsdevUnmountDevice("sdmc");
}

} // namespace fallout

#endif // __SWITCH__
