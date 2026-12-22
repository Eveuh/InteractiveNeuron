/**
 * @file synapse.c
 * @brief excitatory/inhibitory conductance events + currents
 */

#include "synapse.h"

// synaptic current (positive inward, reversal set by input)
float synapse_current(float conductance, SynapseInput synapse, float V_m) {
  float E_syn;
  // reversal: excitation at zero, inhibition at -80 millivolts
  if (synapse == SYNAPSE_E1 || synapse == SYNAPSE_E2) {
    E_syn = 0.0f;
  } else if (synapse == SYNAPSE_I) {
    E_syn = -80.0f;
  } else {
    return 0.0f;
  }
  return conductance * (E_syn - V_m);
}

// clear conductance + drive before a run
void synapse_init(SynapseState *state) {
  state->drive = 0.0f;
  state->g = 0.0f;
}

// add an event to drive (not directly to voltage)
void synapse_trigger(SynapseState *state, float strength) { state->drive += strength; }

// one euler step for drive + conductance (times in ms)
void synapse_step(SynapseState *state, float tau_ms, float dt_ms) {
  // save old values (drive decays while conductance follows it)
  float old_g = state->g;
  float old_drive = state->drive;
  float dg_dt = (old_drive - old_g) / tau_ms;
  float ddrive_dt = -old_drive / tau_ms;
  state->g = old_g + dt_ms * dg_dt;
  state->drive = old_drive + dt_ms * ddrive_dt;
}
