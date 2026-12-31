// Minimal on-screen + on-SD diagnostic probe for Switch black-screen triage.
// Built on GitHub Actions with devkitA64 + libnx (no local compilation).
#include <switch.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <SDL.h>

static void show(const char *line)
{
    printf("%s\n", line);
    consoleUpdate(NULL);
}

int main(int argc, char **argv)
{
    consoleInit(NULL);
    printf("\x1b[1;1H\x1b[2J");
    printf("\x1b[44;37m"); // blue background, white text (works with libnx console ANSI)
    printf("==============================================\n");
    show("[1/6] f2-probe main() ALIVE! (before FS mount)");

    Result rc = fsdevMountSdmc();
    if (R_FAILED(rc)) {
        char buf[160];
        snprintf(buf, sizeof(buf), "[2/6] fsdevMountSdmc FAILED rc=0x%X - will stop 15s", rc);
        show(buf);
        svcSleepThread(15ULL * 1000ULL * 1000ULL * 1000ULL);
        return 1;
    }
    show("[2/6] fsdevMountSdmc OK (SD mounted)");

    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/fallout2-handheld", 0777);
    mkdir("sdmc:/switch/fallout2-handheld/logs", 0777);
    FILE *fp = fopen("sdmc:/switch/fallout2-handheld/logs/f2_probe.txt", "w");
    if (fp) {
        fprintf(fp, "PROBE STARTED OK\n");
        fflush(fp);
        fsync(fileno(fp));
    }
    show("[3/6] SD mkdir + fopen write OK (f2_probe.txt)");
    svcSleepThread(1ULL * 1000ULL * 1000ULL * 1000ULL);

    // Big file read benchmark from game folder
    FILE *big = fopen("sdmc:/switch/fallout2-handheld/ce.dat/fonts/cjk/MiSans-Medium.ttf", "rb");
    unsigned long long readBytes = 0;
    int openOk = (big != NULL);
    if (big) {
        static char buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), big)) > 0) {
            readBytes += n;
        }
        fclose(big);
    }
    char msg[200];
    snprintf(msg, sizeof(msg), "[4/6] SD read MiSans ttf: open=%d bytes=%llu", openOk, readBytes);
    show(msg);
    if (fp) {
        fprintf(fp, "SD read ttf open=%d bytes=%llu\n", openOk, readBytes);
        fflush(fp);
        fsync(fileno(fp));
    }
    svcSleepThread(1ULL * 1000ULL * 1000ULL * 1000ULL);

    // Check SDL_Init video & gamepad
    int sdlRc = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS);
    snprintf(msg, sizeof(msg), "[5/6] SDL_Init(video|events) rc=%d %s", sdlRc, sdlRc != 0 ? SDL_GetError() : "OK");
    show(msg);
    if (fp) {
        fprintf(fp, "SDL_Init rc=%d err=%s\n", sdlRc, SDL_GetError());
        fflush(fp);
        fsync(fileno(fp));
    }
    svcSleepThread(1ULL * 1000ULL * 1000ULL * 1000ULL);

    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengles2");
    SDL_Window *w = SDL_CreateWindow("f2-probe", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1280, 720,
        SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN);
    snprintf(msg, sizeof(msg), "  SDL_CreateWindow=%p err=%s", (void*)w, SDL_GetError());
    show(msg);
    SDL_Renderer *r = NULL;
    if (w) {
        r = SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED);
        if (!r) r = SDL_CreateRenderer(w, -1, 0);
        const char *rname = "?";
        if (r) {
            SDL_RendererInfo ri;
            if (SDL_GetRendererInfo(r, &ri) == 0 && ri.name) rname = ri.name;
        }
        snprintf(msg, sizeof(msg), "  SDL_CreateRenderer=%p name=%s err=%s", (void*)r, rname, SDL_GetError());
        show(msg);
        if (r) {
            SDL_SetRenderDrawColor(r, 0, 90, 220, 255);
            SDL_RenderClear(r);
            SDL_RenderPresent(r);
        }
    }
    if (fp) {
        fprintf(fp, "SDL window=%p renderer=%p err=%s\n", (void*)w, (void*)r, SDL_GetError());
        fprintf(fp, "PROBE ALL DONE OK\n");
        fflush(fp);
        fsync(fileno(fp));
        fclose(fp);
    }

    show("PROBE COMPLETE! Hold this screen 6s, then auto-exit to HOME.");
    svcSleepThread(6ULL * 1000ULL * 1000ULL * 1000ULL);
    if (r) SDL_DestroyRenderer(r);
    if (w) SDL_DestroyWindow(w);
    SDL_Quit();
    return 0;
}
