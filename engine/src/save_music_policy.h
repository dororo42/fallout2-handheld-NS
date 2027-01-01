#ifndef SAVE_MUSIC_POLICY_H_
#define SAVE_MUSIC_POLICY_H_

namespace fallout {

// Whether a save operation should pause background music for its duration.
// TDD placeholder matching old behavior (always pauses); updated in fix commit.
constexpr bool saveShouldPauseMusic(bool keepMusicPlaying)
{
    (void)keepMusicPlaying;
    return true;
}

} // namespace fallout

#endif // SAVE_MUSIC_POLICY_H_
