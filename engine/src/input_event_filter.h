#ifndef FALLOUT_INPUT_EVENT_FILTER_H_
#define FALLOUT_INPUT_EVENT_FILTER_H_

#include <SDL.h>

namespace fallout {

// Only key/mouse/touch/text events are discarded on input queue reset.
// Controller button-up / axis-zero / device events, window events and SDL_QUIT
// stay in the SDL queue so the main pump processes them in order.
inline bool inputEventShouldDrainOnReset(Uint32 type)
{
    switch (type) {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
    case SDL_TEXTEDITING:
    case SDL_TEXTINPUT:
    case SDL_MOUSEMOTION:
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    case SDL_MOUSEWHEEL:
    case SDL_FINGERDOWN:
    case SDL_FINGERMOTION:
    case SDL_FINGERUP:
        return true;
    default:
        return false;
    }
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
