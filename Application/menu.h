/**
 * @file menu.h
 * @brief experiment selection + boxed uart menu
 * @author Eve marceau
 */
#ifndef MENU_H
#define MENU_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
  CURRENT_CLAMP,
  VOLTAGE_CLAMP
} Clamp;

typedef enum {
  ELECTRICAL,
  SYNAPTIC,
  SYNAPTIC_LIVE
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
  // confirmed config used by the experiment
  Modes running_modes;
  // accepted choices (waiting for final apply)
  Modes selected_modes;
  // candidate currently shown while browsing
  Modes highlighted_modes;
  ScreenState screen;
  uint32_t potentiometer_raw;
  bool potentiometer_valid;
} MenuState;

// default config (current clamp + current pulse)
void menu_init(MenuState *menu);
// accept the choice + move to the next screen
void menu_enter(MenuState *menu);
// previous option (wrap at the first one)
void menu_up(MenuState *menu);
// next option (wrap at the last one)
void menu_down(MenuState *menu);
// print the current screen + available controls
void menu_print(const MenuState *menu);

#endif
