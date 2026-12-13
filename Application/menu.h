/**
 * @file menu.h
 * @brief Menu header.
 * @author Eve marceau
 */
#ifndef MENU_H
#define MENU_H

typedef enum {
  CURRENT_CLAMP,
  VOLTAGE_CLAMP
} Clamp;

typedef enum {
  ELECTRICAL,
  SYNAPTIC,
  MECHANICAL
} Stimulus;

typedef enum {
  SHOW_SELECTION,
  SELECT_CLAMP,
  SELECT_STIMULUS,
  CONFIRM_SELECTION
} ScreenState;

typedef struct {
  Clamp clamp;
  Stimulus stimulus;
} Modes;

typedef struct {
  Modes running_modes;
  Modes selected_modes;
  Modes highlighted_modes;
  ScreenState screen;
} MenuState;

void menu_init(MenuState *menu);
void menu_enter(MenuState *menu);
void menu_up(MenuState *menu);
void menu_down(MenuState *menu);
void menu_print(const MenuState *menu);

#endif
