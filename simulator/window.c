// Keep SDL event union and platform-specific layouts out of Rust.
#include <SDL.h>
static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static int width;
int screen(int w, const unsigned char *pixels) {
  int h = w == 480 ? 272 : 480;
  if (!window) {
    if (SDL_Init(SDL_INIT_VIDEO))
      goto error;
    window = SDL_CreateWindow(
        "Shuniu | arrows: pages  R: rotate  T: theme  S: settings  F: feed",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w * 2, h * 2,
        SDL_WINDOW_RESIZABLE);
    if (!window || !(renderer = SDL_CreateRenderer(window, -1, 0)))
      goto error;
  }
  if (width != w) {
    if (texture)
      SDL_DestroyTexture(texture);
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB24,
                                SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!texture || SDL_RenderSetLogicalSize(renderer, w, h))
      goto error;
    SDL_SetWindowSize(window, w * 2, h * 2);
    width = w;
  }
  if (SDL_UpdateTexture(texture, NULL, pixels, w * 3) ||
      SDL_RenderClear(renderer) ||
      SDL_RenderCopy(renderer, texture, NULL, NULL))
    goto error;
  SDL_RenderPresent(renderer);
  return 0;
error:
  fprintf(stderr, "SDL: %s\n", SDL_GetError());
  return -1;
}
int event(int *x, int *y) {
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    switch (e.type) {
    case SDL_QUIT:
      return 27;
    case SDL_KEYDOWN: {
      int k = e.key.keysym.sym;
      if (k == SDLK_RIGHT)
        return '>';
      if (k == SDLK_LEFT)
        return '<';
      if (k >= 27 && k <= 126)
        return k;
      break;
    }
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
      *x = e.button.x;
      *y = e.button.y;
      return e.type == SDL_MOUSEBUTTONDOWN ? 0 : 2;
    case SDL_MOUSEMOTION:
      if (e.motion.state & SDL_BUTTON_LMASK) {
        *x = e.motion.x;
        *y = e.motion.y;
        return 1;
      }
      break;
    }
  }
  return -1;
}
void close_window(void) {
  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
}
