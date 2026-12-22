/**
 * @file neuron.h
 * @brief hh gates + currents + clamp calculations
 * @author Eve marceau
 */
#ifndef NEURON_H
#define NEURON_H

// single compartment (voltage + dimensionless gates)
typedef struct {
  float V_m; // Membrane voltage in mV
  float n;   // potassium Activation Gate
  float m;   // Sodium Activation Gate
  float h;   // Sodium Inactivation Gate
} NeuronState;

// initial voltage + steady-state gates (6.3 degrees c)
void neuron_init(NeuronState *neuron);
// one euler step for n, m and h (time step in ms)
void neuron_update_gates(NeuronState *state, float Tc, float dt_ms);
// sodium conductance density (120 * m^3 * h)
float neuron_g_na(const NeuronState *state);
// potassium conductance density (36 * n^4)
float neuron_g_k(const NeuronState *state);
// sodium current density (positive outward)
float neuron_j_na(const NeuronState *state);
// potassium current density (positive outward)
float neuron_j_k(const NeuronState *state);
// leak current density (positive outward)
float neuron_j_l(const NeuronState *state);

// one euler step for voltage + gates (current clamp)
void neuron_step_current_clamp(NeuronState *state, float J_cmd, float J_syn, float Tc, float dt_ms);
// impose voltage + advance gates (voltage clamp)
void neuron_hold_voltage(NeuronState *state, float V_cmd, float Tc, float dt_ms);
// required electrode current (incl. capacitive + ionic - synaptic)
float neuron_clamp_current(const NeuronState *state, float dV_cmd_dt, float J_syn);
#endif
