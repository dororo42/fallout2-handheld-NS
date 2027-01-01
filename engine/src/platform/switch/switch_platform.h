// Nintendo Switch platform glue for fallout2-handheld.
//
// The game's file layer (master.dat, critter.dat, mods/, DATA/, fallout2.cfg,
// SAVE.DAT, handheld_meta.ini, ...) is relative to the current working
// directory. On a desktop that is the folder the player launched the game
// from; on Android the app chdir()s into the imported game folder
// (platform/android/paths.cc). On Switch there is no launcher, so the player
// copies the HF 1.6.2D game folder to the SD card and we chdir() into it.

#pragma once

namespace fallout {

// Makes the game folder the working directory (creating it when missing; an
// empty folder just fails later in game init with a missing master.dat message
// and a session log). The SD card itself is mounted by libnx's __appInit.
// Returns true when the game folder is the cwd.
bool switchMountAndEnterGameFolder(const char* gameFolder = "sdmc:/switch/fallout2-handheld");

// Kept for symmetry with the mount call; does nothing (libnx __appExit unmounts
// the fsdev devices on process exit, and unmounting here deadlocked on device).
void switchUnmountSd();

// Ultra-early boot trace / phase heartbeat written to
// sdmc:/switch/fallout2-handheld/logs/switch_boot.log and switch_phase.txt.
// Opt-in: both are no-ops unless the marker file
// sdmc:/switch/fallout2-handheld/logs/trace.enable exists (checked once per
// boot). Compiles to nothing on non-Switch platforms.
#ifdef __SWITCH__
void switchBootTracef(const char* fmt, ...);
void switchBootHeartbeat(const char* tag);
// True while the marker file above exists: UI code may then show diagnostics
// (e.g. an end-of-turn timing toast) without writing anything to the card.
bool switchTraceIsEnabled();
#else
template <typename... Args>
inline void switchBootTracef(const char*, Args&&...) {}
inline void switchBootHeartbeat(const char*) {}
inline bool switchTraceIsEnabled() { return false; }
#endif

} // namespace fallout
