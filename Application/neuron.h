/**
 * @file neuron.h
 * @brief Neuron header.
 * @author Eve marceau
 */
#ifndef NEURON_H
#define NEURON_H

typedef struct {
  float V_m; // Membrane voltage in mV
  float n;   // potassium Activation Gate
  float m;   // Sodium Activation Gate
  float h;   // Sodium Inactivation Gate
} NeuronState;

void neuron_init(NeuronState *neuron);
void neuron_update_gates(NeuronState *state, float Tc, float dt_ms);
float neuron_g_na(const NeuronState *state);
float neuron_g_k(const NeuronState *state);
float neuron_j_na(const NeuronState *state);
float neuron_j_k(const NeuronState *state);
float neuron_j_l(const NeuronState *state);

void neuron_step_current_clamp(NeuronState *state, float J_cmd, float J_syn, float Tc, float dt_ms);
void neuron_hold_voltage(NeuronState *state, float V_cmd, float Tc, float dt_ms);
float neuron_clamp_current(const NeuronState *state, float dV_cmd_dt, float J_syn);
#endif
