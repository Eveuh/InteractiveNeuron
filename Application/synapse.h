/**
 * @file synapse.h
 * @brief excitatory/inhibitory conductance events + currents
 */

#ifndef SYNAPSE_H
#define SYNAPSE_H

typedef enum {
  SYNAPSE_E1,
  SYNAPSE_E2,
  SYNAPSE_I
} SynapseInput;

// conductance + drive (same conductance-density units)
typedef struct {
  float g;
  float drive;
} SynapseState;

// synaptic current (positive inward, reversal set by input)
float synapse_current(float conductance, SynapseInput synapse, float V_m);
// clear conductance + drive before a run
void synapse_init(SynapseState *state);
// add an event to drive (not directly to voltage)
void synapse_trigger(SynapseState *state, float strength);
// one euler step for drive + conductance (times in ms)
void synapse_step(SynapseState *state, float tau_ms, float dt_ms);

#endif