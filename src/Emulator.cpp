#include "Systems/Engine.h"

#ifdef R2MEGA_WINDOWS_GUI_SUBSYSTEM
#include <SDL3/SDL_main.h>
#endif

int main(int, char *[])
{
    R2MEGA::Systems::Engine engine;
    return engine.run();
}