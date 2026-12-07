/* Desktop development backend: an SDL2 window showing the CardputerZero LCD. */
#include "cp0_io.h"
#include "cp0_keyboard_io.h"
#include <furi.h>

#ifdef POCKETRF_HAVE_SDL
#include <SDL.h>
#include <stdlib.h>

static struct {
    SDL_Window* window;
    SDL_Renderer* renderer;
    SDL_Texture* texture;
} sdl;

static bool sdl_init(void) {
    if(SDL_Init(SDL_INIT_VIDEO) != 0) return false;
    const char* zoom_env = getenv("POCKETRF_ZOOM");
    int zoom = zoom_env ? atoi(zoom_env) : 3;
    if(zoom < 1) zoom = 1;
    sdl.window = SDL_CreateWindow(
        "PocketRF (CardputerZero)",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        CP0_LCD_WIDTH * zoom,
        CP0_LCD_HEIGHT * zoom,
        0);
    if(!sdl.window) return false;
    sdl.renderer = SDL_CreateRenderer(sdl.window, -1, SDL_RENDERER_SOFTWARE);
    if(!sdl.renderer) return false;
    SDL_RenderSetLogicalSize(sdl.renderer, CP0_LCD_WIDTH, CP0_LCD_HEIGHT);
    sdl.texture = SDL_CreateTexture(
        sdl.renderer,
        SDL_PIXELFORMAT_RGB565,
        SDL_TEXTUREACCESS_STREAMING,
        CP0_LCD_WIDTH,
        CP0_LCD_HEIGHT);
    SDL_StartTextInput();
    return sdl.texture != NULL;
}

static void sdl_deinit(void) {
    if(sdl.texture) SDL_DestroyTexture(sdl.texture);
    if(sdl.renderer) SDL_DestroyRenderer(sdl.renderer);
    if(sdl.window) SDL_DestroyWindow(sdl.window);
    SDL_Quit();
}

static void sdl_present(const uint16_t* rgb565) {
    SDL_UpdateTexture(sdl.texture, NULL, rgb565, CP0_LCD_WIDTH * sizeof(uint16_t));
    SDL_RenderClear(sdl.renderer);
    SDL_RenderCopy(sdl.renderer, sdl.texture, NULL, NULL);
    SDL_RenderPresent(sdl.renderer);
}

static Cp0Key sdl_key(SDL_Keycode key) {
    switch(key) {
    case SDLK_UP:
        return Cp0KeyUp;
    case SDLK_DOWN:
        return Cp0KeyDown;
    case SDLK_LEFT:
        return Cp0KeyLeft;
    case SDLK_RIGHT:
        return Cp0KeyRight;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return Cp0KeyOk;
    case SDLK_ESCAPE:
    case SDLK_BACKSPACE:
        return Cp0KeyBack;
    default:
        return Cp0KeyNone;
    }
}

static void sdl_poll(void) {
    SDL_Event e;
    while(SDL_PollEvent(&e)) {
        if(e.type == SDL_QUIT) {
            cp0_io_key(Cp0KeyQuit, true);
        } else if((e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) && !e.key.repeat) {
            if(e.key.keysym.sym == SDLK_q && (e.key.keysym.mod & KMOD_CTRL)) {
                cp0_io_key(Cp0KeyQuit, e.type == SDL_KEYDOWN);
                continue;
            }
            Cp0Key key = sdl_key(e.key.keysym.sym);
            if(key != Cp0KeyNone) cp0_io_key(key, e.type == SDL_KEYDOWN);
            if(e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_BACKSPACE) cp0_kbd_type_char((char)'\b');
        } else if(e.type == SDL_TEXTINPUT) {
            for(const char* p = e.text.text; *p; p++) {
                if((unsigned char)*p < 0x80) cp0_kbd_type_char((char)(unsigned char)*p);
            }
        }
    }
}

const Cp0IoBackend cp0_io_backend_sdl = {
    .name = "sdl",
    .init = sdl_init,
    .deinit = sdl_deinit,
    .present = sdl_present,
    .poll = sdl_poll,
};
#else
static bool sdl_init(void) {
    return false;
}
static void sdl_nop(void) {
}
static void sdl_present(const uint16_t* rgb565) {
    UNUSED(rgb565);
}
const Cp0IoBackend cp0_io_backend_sdl = {
    .name = "sdl",
    .init = sdl_init,
    .deinit = sdl_nop,
    .present = sdl_present,
    .poll = sdl_nop,
};
#endif
