#include "platform/switch/switch_platform.h"

#ifdef __SWITCH__

#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <pthread.h>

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

void switchBootTracef(const char* fmt, ...)
{
    static FILE* fp = nullptr;
    static bool inited = false;
    static unsigned long long seq = 0;
    static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;

    pthread_mutex_lock(&mtx);
    if (!inited) {
        inited = true;
        fsdevMountSdmc();
        mkdir("sdmc:/switch", 0777);
        mkdir("sdmc:/switch/fallout2-handheld", 0777);
        mkdir("sdmc:/switch/fallout2-handheld/logs", 0777);
        // Preserve previous run's trace for comparison; start fresh for this launch.
        rename("sdmc:/switch/fallout2-handheld/logs/switch_boot.log",
            "sdmc:/switch/fallout2-handheld/logs/switch_boot.prev.log");
        fp = fopen("sdmc:/switch/fallout2-handheld/logs/switch_boot.log", "wb");
        if (fp != nullptr) {
            fprintf(fp, "=== switch_boot.log trace start ===\n");
            fflush(fp);
        }
    }
    if (fp != nullptr) {
        char buf[768];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);

        struct timeval tv;
        gettimeofday(&tv, nullptr);
        unsigned long long ms = static_cast<unsigned long long>(tv.tv_sec) * 1000ULL + static_cast<unsigned long long>(tv.tv_usec) / 1000ULL;
        fprintf(fp, "[%llu #%llu] %s\n", ms, seq++, buf);
        fflush(fp);
        // Best-effort flush to FatFs so directory entry size updates even on hard hang.
        fsync(fileno(fp));
    }
    pthread_mutex_unlock(&mtx);
}

} // namespace fallout

#endif // __SWITCH__
