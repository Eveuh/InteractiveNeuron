/**
 * @file menu.c
 * @brief experiment selection + boxed uart menu
 * @author Eve Marceau
 */

#include "menu.h"
#include "potentiometer.h"
#include <math.h>
#include <stdio.h>

// default config (current clamp + current pulse)
void menu_init(MenuState *menu) {
  menu->running_modes.clamp = CURRENT_CLAMP;
  menu->running_modes.stimulus = ELECTRICAL;
  menu->selected_modes.clamp = CURRENT_CLAMP;
  menu->selected_modes.stimulus = ELECTRICAL;
  menu->highlighted_modes.clamp = CURRENT_CLAMP;
  menu->highlighted_modes.stimulus = ELECTRICAL;
  menu->screen = SHOW_SELECTION;
  menu->potentiometer_raw = 0U;
  menu->potentiometer_valid = false;
}

// accept the choice + move to the next screen
void menu_enter(MenuState *menu) {
  switch (menu->screen) {
    case SHOW_SELECTION:
      // edit a copy of the running config
      menu->selected_modes = menu->running_modes;
      menu->highlighted_modes = menu->running_modes;
      menu->screen = SELECT_CLAMP;
      break;
    case SELECT_CLAMP:
      // accept clamp (not applied yet)
      menu->selected_modes.clamp = menu->highlighted_modes.clamp;
      menu->screen = SELECT_STIMULUS;
      break;
    case SELECT_STIMULUS:
      // accept stimulus (not applied yet)
      menu->selected_modes.stimulus = menu->highlighted_modes.stimulus;
      menu->screen = CONFIRM_SELECTION;
      break;
    case CONFIRM_SELECTION:
      // final confirmation (apply both choices)
      menu->running_modes = menu->selected_modes;
      menu->screen = SHOW_SELECTION;
      break;
  };
}

// previous option (wrap at the first one)
void menu_up(MenuState *menu) {
  switch (menu->screen) {
    case SHOW_SELECTION:
      break;
    case SELECT_CLAMP:
      if (menu->highlighted_modes.clamp == CURRENT_CLAMP) {
        menu->highlighted_modes.clamp = VOLTAGE_CLAMP;
      } else if (menu->highlighted_modes.clamp == VOLTAGE_CLAMP) {
        menu->highlighted_modes.clamp = CURRENT_CLAMP;
      }
      break;
    case SELECT_STIMULUS:
      if (menu->highlighted_modes.stimulus == ELECTRICAL) {
        menu->highlighted_modes.stimulus = SYNAPTIC_LIVE;
      } else if (menu->highlighted_modes.stimulus == SYNAPTIC) {
        menu->highlighted_modes.stimulus = ELECTRICAL;
      } else if (menu->highlighted_modes.stimulus == SYNAPTIC_LIVE) {
        menu->highlighted_modes.stimulus = SYNAPTIC;
      }
      break;
    case CONFIRM_SELECTION:
      break;
  };
}

// next option (wrap at the last one)
void menu_down(MenuState *menu) {
  switch (menu->screen) {
    case SHOW_SELECTION:
      break;
    case SELECT_CLAMP:
      if (menu->highlighted_modes.clamp == CURRENT_CLAMP) {
        menu->highlighted_modes.clamp = VOLTAGE_CLAMP;
      } else if (menu->highlighted_modes.clamp == VOLTAGE_CLAMP) {
        menu->highlighted_modes.clamp = CURRENT_CLAMP;
      }
      break;
    case SELECT_STIMULUS:
      if (menu->highlighted_modes.stimulus == ELECTRICAL) {
        menu->highlighted_modes.stimulus = SYNAPTIC;
      } else if (menu->highlighted_modes.stimulus == SYNAPTIC) {
        menu->highlighted_modes.stimulus = SYNAPTIC_LIVE;
      } else if (menu->highlighted_modes.stimulus == SYNAPTIC_LIVE) {
        menu->highlighted_modes.stimulus = ELECTRICAL;
      }
      break;
    case CONFIRM_SELECTION:
      break;
  };
}

// clamp value to display text
static const char *clamp_name(Clamp clamp) {
  switch (clamp) {
    case CURRENT_CLAMP:
      return "Current clamp";
    case VOLTAGE_CLAMP:
      return "Voltage clamp";
    default:
      return "Unknown clamp";
  }
}

// experiment name (depends on clamp + stimulus)
static const char *stimulus_name(Stimulus stimulus, Clamp clamp) {
  switch (stimulus) {
    case ELECTRICAL:
      return clamp == CURRENT_CLAMP ? "Current pulse" : "Voltage step";

    case SYNAPTIC:
      return "Synaptic inputs";

    case SYNAPTIC_LIVE:
      return "Continuous synaptic inputs";

    default:
      return "Unknown stimulus";
  }
}

// Each row has 46 content characters, with one space on each side.
// horizontal border of the uart box
static void menu_border(void) { printf("+------------------------------------------------+\r\n"); }

// one text row (padded or cut to fit)
static void menu_line(const char *text) { printf("| %-46.46s |\r\n", text); }

// label + value in aligned columns
static void menu_field(const char *label, const char *value) { printf("| %-12.12s%-34.34s |\r\n", label, value); }

// one option + selection marker
static void menu_option(char marker, const char *text) { printf("| %c %-44.44s |\r\n", marker, text); }

// print the cached pot setting + units + protocol
static void menu_command(const MenuState *menu) {
  if (!menu->potentiometer_valid) {
    menu_line("Potentiometer: ADC unavailable");
    return;
  }
  char text[35];
  bool current = menu->running_modes.clamp == CURRENT_CLAMP;
  float command =
      current ? potentiometer_current(menu->potentiometer_raw) : potentiometer_voltage(menu->potentiometer_raw);
  // three decimal places using integers (no float printf)
  long milli = (long)lroundf(command * 1000.0f);
  long magnitude = milli < 0 ? -milli : milli;
  snprintf(text, sizeof(text), "%s%ld.%03ld %s", milli < 0 ? "-" : "", magnitude / 1000L, magnitude % 1000L,
           current ? "uA/cm2" : "mV");
  if (menu->running_modes.stimulus == SYNAPTIC || menu->running_modes.stimulus == SYNAPTIC_LIVE) {
    menu_field("Holding:", text);
    menu_field("Protocol:", "Constant-voltage touch input");
  } else {
    menu_field("Command:", text);
    menu_field("Protocol:", current ? "1 ms pulse at 10 ms" : "0.1 ms ramp at 10 ms");
    if (!current) menu_field("Holding:", "-65 mV");
  }
}

// print the current screen + available controls
void menu_print(const MenuState *menu) {
  printf("\r\n");
  menu_border();

  switch (menu->screen) {
    case SHOW_SELECTION:
      menu_line("Current configuration");
      menu_border();
      menu_line("");
      menu_field("Clamp:", clamp_name(menu->running_modes.clamp));
      menu_field("Experiment:", stimulus_name(menu->running_modes.stimulus, menu->running_modes.clamp));
      if (menu->running_modes.stimulus == ELECTRICAL) {
        menu_command(menu);
      } else if (menu->running_modes.stimulus == SYNAPTIC || menu->running_modes.stimulus == SYNAPTIC_LIVE) {
        // synaptic current clamp uses no electrode current
        if (menu->running_modes.clamp == CURRENT_CLAMP) menu_field("Electrode:", "0 uA/cm2");
        else menu_command(menu);
        if (menu->running_modes.stimulus == SYNAPTIC_LIVE) {
          menu_field("Live run:", "Until RIGHT is pressed again");
          menu_field("Time scale:", "300x slower; live UART plots");
        } else {
          menu_field("Live run:", "5 s real = 50 ms simulated");
          menu_field("Time scale:", "100x slower");
        }
        menu_line("Release pads before starting");
      }

      menu_line("");
      menu_border();
      // show pot instructions only when it sets a command
      if (menu->running_modes.stimulus == ELECTRICAL) {
        menu_line(menu->running_modes.clamp == CURRENT_CLAMP
                      ? "POTI: Choose the current-pulse amplitude"
                      : "POTI: Choose the step voltage");
      } else if (menu->running_modes.clamp == VOLTAGE_CLAMP &&
                 (menu->running_modes.stimulus == SYNAPTIC || menu->running_modes.stimulus == SYNAPTIC_LIVE)) {
        menu_line("POTI: Choose the voltage to hold");
      }
      menu_line("ENTER: Change selection");
      if (menu->running_modes.stimulus == SYNAPTIC || menu->running_modes.stimulus == SYNAPTIC_LIVE) {
        if (menu->running_modes.clamp == VOLTAGE_CLAMP && !menu->potentiometer_valid) {
          menu_line("RIGHT: ADC unavailable");
        } else {
          menu_line(menu->running_modes.stimulus == SYNAPTIC_LIVE
                      ? "RIGHT: Start / stop continuous run"
                      : "RIGHT: Start 5 s touch experiment");
        }
        if (menu->running_modes.clamp == CURRENT_CLAMP && menu->running_modes.stimulus == SYNAPTIC)
          menu_line("LEFT: Run 3 automatic tests");
      } else if (menu->running_modes.stimulus != ELECTRICAL) {
        menu_line("RIGHT: Experiment not available yet");
      } else if (!menu->potentiometer_valid) {
        menu_line("RIGHT: ADC unavailable");
      } else {
        menu_line("RIGHT: Run experiment");
      }

      break;

    case SELECT_CLAMP:
      menu_line("Choose clamp");
      menu_border();
      menu_line("");
      menu_option(menu->highlighted_modes.clamp == CURRENT_CLAMP ? '>' : ' ', "Current clamp");
      menu_option(menu->highlighted_modes.clamp == VOLTAGE_CLAMP ? '>' : ' ', "Voltage clamp");
      menu_line("");
      menu_border();
      menu_line("UP/DOWN: Browse    ENTER: Select");
      break;

    case SELECT_STIMULUS:
      menu_line("Choose experiment");
      menu_border();
      menu_field("Clamp:", clamp_name(menu->selected_modes.clamp));
      menu_line("");
      menu_option(menu->highlighted_modes.stimulus == ELECTRICAL ? '>' : ' ',
                  stimulus_name(ELECTRICAL, menu->selected_modes.clamp));
      menu_option(menu->highlighted_modes.stimulus == SYNAPTIC ? '>' : ' ',
                  stimulus_name(SYNAPTIC, menu->selected_modes.clamp));
      menu_option(menu->highlighted_modes.stimulus == SYNAPTIC_LIVE ? '>' : ' ',
                  stimulus_name(SYNAPTIC_LIVE, menu->selected_modes.clamp));
      menu_line("");
      menu_border();
      menu_line("UP/DOWN: Browse    ENTER: Select");
      break;

    case CONFIRM_SELECTION:
      menu_line("Apply these settings?");
      menu_border();
      menu_line("");
      menu_field("Clamp:", clamp_name(menu->selected_modes.clamp));
      menu_field("Experiment:", stimulus_name(menu->selected_modes.stimulus, menu->selected_modes.clamp));
      menu_line("");
      menu_border();
      menu_line("ENTER: Apply");
      break;

    default:
      menu_line("Unknown menu screen");
      break;
  }

  menu_border();
}
