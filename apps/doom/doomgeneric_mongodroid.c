/* Adaptador do DoomGeneric do Mongodroid para hello:process (GPL-2.0-or-later). */
#include "doomgeneric.h"
#include "doomkeys.h"
#include <errno.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

static const unsigned char keys[] = {
  KEY_LEFTARROW, KEY_RIGHTARROW, KEY_UPARROW, KEY_DOWNARROW,
  KEY_FIRE, KEY_USE, KEY_ESCAPE, KEY_ENTER,
};
static uint32_t *surface;
static uint32_t delivered_keys, current_keys, ticks;

void DG_Init(void) {}
void DG_SetWindowTitle(const char *title) { (void)title; }
uint32_t DG_GetTicksMs(void) { return ticks; }
void DG_SleepMs(uint32_t ms) { ticks += ms; }

void DG_DrawFrame(void) {
  /* O Doom entrega RGB em inteiros; a ponte espera bytes RGBA. */
  for (size_t i = 0; i < DOOMGENERIC_RESX * DOOMGENERIC_RESY; i++) {
    uint32_t rgb = DG_ScreenBuffer[i];
    surface[i] = 0xff000000u | (rgb & 0xff00u) | ((rgb >> 16) & 0xffu) | ((rgb & 0xffu) << 16);
  }
}

int DG_GetKey(int *pressed, unsigned char *key) {
  /* Compare com o que o motor realmente leu: nem todo quadro lê o teclado. */
  for (unsigned index = 0; index < sizeof(keys); index++) {
    uint32_t bit = 1u << index;
    if (!((delivered_keys ^ current_keys) & bit)) continue;
    delivered_keys ^= bit;
    *pressed = !!(current_keys & bit);
    *key = keys[index];
    return 1;
  }
  return 0;
}

int main(void) {
  surface = mmap(NULL, DOOMGENERIC_RESX * DOOMGENERIC_RESY * sizeof(*surface),
                 PROT_READ | PROT_WRITE, MAP_SHARED, 4, 0);
  if (surface == MAP_FAILED || access("/home/doom1.wad", R_OK) != 0) return 1;
  close(4);
  char *args[] = {"doom", "-iwad", "/home/doom1.wad", "-nosound", NULL};
  doomgeneric_Create(4, args);

  /* O JS mantém o controle da cadência e só pede quadros em primeiro plano. */
  for (;;) {
    uint32_t mask;
    ssize_t count;
    do { count = recv(3, &mask, sizeof(mask), MSG_TRUNC); } while (count < 0 && errno == EINTR);
    if (count != sizeof(mask)) break;
    current_keys = mask;
    ticks += 29;
    doomgeneric_Tick();
    unsigned char ready = 1;
    if (send(3, &ready, sizeof(ready), MSG_NOSIGNAL) != sizeof(ready)) break;
  }
  return 0;
}
