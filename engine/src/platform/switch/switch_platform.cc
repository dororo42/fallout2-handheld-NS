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
    // Never call fsdevUnmountDevice("sdmc") at atexit on Switch: all observed runs
    // deadlocked inside it after clean exit, leaving an eternal black screen.
    // libnx __appExit unmounts fsdev devices automatically on process exit.
    return;
}

void switchBootTracef(const char* fmt, ...)
{
    static bool inited = false;
    static unsigned long long seq = 0;
    static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;

    pthread_mutex_lock(&mtx);
    const char* path = "sdmc:/switch/fallout2-handheld/logs/switch_boot.log";
    if (!inited) {
        inited = true;
        // libnx __appInit already mounts sdmc: before main(); calling fsdevMountSdmc()
        // again inside NSP-forwarder processes can hang. Rely on existing mount.
        mkdir("sdmc:/switch", 0777);
        mkdir("sdmc:/switch/fallout2-handheld", 0777);
        mkdir("sdmc:/switch/fallout2-handheld/logs", 0777);
        const char* prevPath = "sdmc:/switch/fallout2-handheld/logs/switch_boot.prev.log";
        remove(prevPath);
        rename(path, prevPath);
    }

    FILE* fp = fopen(path, "ab");
    if (fp != nullptr) {
        if (seq == 0) {
            fprintf(fp, "=== switch_boot.log live trace ===\n");
        }
        char buf[768];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);

        struct timeval tv;
        gettimeofday(&tv, nullptr);
        unsigned long long ms = static_cast<unsigned long long>(tv.tv_sec) * 1000ULL + static_cast<unsigned long long>(tv.tv_usec) / 1000ULL;
        fprintf(fp, "[%llu #%llu] %s\n", ms, seq++, buf);
        // Close immediately: on libnx fsdev only close commits the FAT directory
        // entry size so external readers see bytes while process is still running.
        fclose(fp);
    }
    pthread_mutex_unlock(&mtx);
}


void switchBootHeartbeat(const char* tag)
{
    static unsigned long long lastMs = 0;
    static unsigned long long counter = 0;
    static pthread_mutex_t hbMtx = PTHREAD_MUTEX_INITIALIZER;

    struct timeval tv;
    gettimeofday(&tv, nullptr);
    unsigned long long nowMs = static_cast<unsigned long long>(tv.tv_sec) * 1000ULL + static_cast<unsigned long long>(tv.tv_usec) / 1000ULL;

    pthread_mutex_lock(&hbMtx);
    if (lastMs == 0 || nowMs - lastMs >= 40 || nowMs < lastMs) {
        lastMs = nowMs;
        FILE* fp = fopen("sdmc:/switch/fallout2-handheld/logs/switch_phase.txt", "wb");
        if (fp != nullptr) {
            fprintf(fp, "%llu %s\n", ++counter, tag);
            fclose(fp);
        }
    }
    pthread_mutex_unlock(&hbMtx);
}

} // namespace fallout

#endif // __SWITCH__
