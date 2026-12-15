#ifndef SYNAPSE_H
#define SYNAPSE_H

typedef enum {
  SYNAPSE_E1,
  SYNAPSE_E2,
  SYNAPSE_I
} SynapseInput;

typedef struct {
  float g;
  float drive;
} SynapseState;

float synapse_current(float conductance, SynapseInput synapse, float V_m);
void synapse_init(SynapseState *state);
void synapse_trigger(SynapseState *state, float strength);
void synapse_step(SynapseState *state, float tau_ms, float dt_ms);

#endif