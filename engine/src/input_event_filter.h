#ifndef FALLOUT_INPUT_EVENT_FILTER_H_
#define FALLOUT_INPUT_EVENT_FILTER_H_

#include <SDL.h>

namespace fallout {

// Baseline behavior before fix: drains every SDL event type (losing controller
// button-up / axis-zero / device removal / window / quit events).
inline bool inputEventShouldDrainOnReset(Uint32 type)
{
    (void)type;
    return true;
}

inline int inputResetEventFilter(void* userdata, SDL_Event* event)
{
    (void)userdata;
    if (event == nullptr) {
        return 1;
    }
    return inputEventShouldDrainOnReset(event->type) ? 0 : 1;
}

inline void filterInputEventQueueOnReset()
{
    SDL_FilterEvents(inputResetEventFilter, nullptr);
}

} // namespace fallout

#endif /* FALLOUT_INPUT_EVENT_FILTER_H_ */
