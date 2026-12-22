#pragma once
#include <psp2/touch.h>
#include <stdint.h>

enum { CTX_NONE, CTX_FIGHT, CTX_CLASH, CTX_EXPLORE, CTX_CINE, CTX_MENU, CTX_MAGIC };
extern volatile int ib1_context;
extern volatile int ib1_arrow; // the game's fast-forward arrow is on screen and works
enum { SCENE_OTHER, SCENE_PAUSE, SCENE_OPTIONS, SCENE_RESULTS };
extern volatile int ib1_scene; // which menu is on top, written by the game thread
extern volatile unsigned ib1_test_buttons; // test player only: pressed as well

// What can be set, for the "Controls" menu (keymenu.c).
enum { B_TRIANGLE, B_CIRCLE, B_CROSS, B_SQUARE, B_UP, B_RIGHT, B_DOWN, B_LEFT, B_L, B_R, B_SELECT, B_START, B_LSTICK, B_RSTICK, N_BUTTONS };
enum { A_NONE, A_LEFT, A_RIGHT, A_UP, A_DOWN, A_UP_LEFT, A_UP_RIGHT, A_DOWN_LEFT, A_DOWN_RIGHT, A_DODGE_LEFT, A_DODGE_RIGHT,
       A_SHIELD, A_SUPER, A_MAGIC, A_INFO, A_PAUSE, A_SKIP, A_LOOK_LEFT, A_LOOK_RIGHT, A_LOOK_UP, A_LOOK_DOWN, A_STRIKES, A_CAMERA, N_ACTIONS };
enum { SET_FIGHT, SET_WORLD, N_SETS }; // in a fight, or walking and watching
extern unsigned char ib1_keys[N_SETS][N_BUTTONS];
extern int ib1_buttons_on;
extern const unsigned ib1_masks[N_BUTTONS]; // of the console's buttons; 0 for a stick
int controls_allowed(int set, int button, int action);
void controls_defaults(void);
void controls_save(void);

void controls_init(void);
void bot_finger(SceTouchData *d);

// keymenu.c
int keymenu_touch(SceTouchData *d, int fresh); // 1 while the menu is open: nothing goes to the game
void keymenu_frame(uint32_t *fb);              // on the display thread, before the picture is shown
