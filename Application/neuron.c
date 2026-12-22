/**
 * @file neuron.c
 * @brief hh gates + currents + clamp calculations
 * @author Philipp Schilk, 2024
 */

#include "neuron.h"
#include <math.h>
// ------- MODEL PARAMETERS (6.3°C) -------
static const float E_NA = 55.01f; // [mV]
static const float E_K = -72.01f; // [mV]
static const float E_L = -49.0f;  // [mV]
static const float G_L = 0.3f;    // [mS/cm²]
static const float C_M = 1.0f;    // [μF/cm²]

// ------- FORMULAS -------
// temperature factor (reference = 6.3 degrees c)
float K_T(float Tc) { return powf(3.0f, (Tc - 6.3f) / 10.0f); }

// Potassium activation
// opening rate for potassium activation (per ms)
float alpha_n(float V_m, float Tc) {
  float x = V_m + 50.0f;
  // finite limit at -50 millivolts (avoid 0/0)
  if (fabsf(x) < 1e-4f) {
    return 0.1f * K_T(Tc);
  }
  return -0.01f * x * K_T(Tc) / expm1f(-0.1f * x);
}
// closing rate for potassium activation (per ms)
float beta_n(float V_m, float Tc) { return 0.125f * expf(-0.0125f * (V_m + 60.0f)) * K_T(Tc); }

// Sodium activation
// opening rate for sodium activation (per ms)
float alpha_m(float V_m, float Tc) {
  float x = V_m + 35.0f;
  // finite limit at -35 millivolts (avoid 0/0)
  if (fabsf(x) < 1e-4f) {
    return 1.0f * K_T(Tc);
  }
  return -0.1f * x * K_T(Tc) / expm1f(-0.1f * x);
}
// closing rate for sodium activation (per ms)
float beta_m(float V_m, float Tc) { return 4.0f * expf(-(V_m + 60.0f) / 18.0f) * K_T(Tc); }

// Sodium inactivation
// recovery rate for sodium availability (per ms)
float alpha_h(float V_m, float Tc) { return 0.07f * expf(-0.05f * (V_m + 60.0f)) * K_T(Tc); }
// sodium inactivation rate (per ms)
float beta_h(float V_m, float Tc) { return K_T(Tc) / (1.0f + expf(-0.1f * (V_m + 30.0f))); }

// Gates (steady-state)
// steady-state potassium activation (alpha / total rate)
float n_ss(float V_m, float Tc) {
  float alpha = alpha_n(V_m, Tc);
  float beta = beta_n(V_m, Tc);
  return alpha / (alpha + beta);
}

// steady-state sodium activation (alpha / total rate)
float m_ss(float V_m, float Tc) {
  float alpha = alpha_m(V_m, Tc);
  float beta = beta_m(V_m, Tc);
  return alpha / (alpha + beta);
}

// steady-state sodium availability (alpha / total rate)
float h_ss(float V_m, float Tc) {
  float alpha = alpha_h(V_m, Tc);
  float beta = beta_h(V_m, Tc);
  return alpha / (alpha + beta);
}

// ------- INITIALISATIONS -------
// initial voltage + steady-state gates (6.3 degrees c)
void neuron_init(NeuronState *state) {
  const float Tc = 6.3f;
  state->V_m = -65.0f;
  state->n = n_ss(state->V_m, Tc);
  state->m = m_ss(state->V_m, Tc);
  state->h = h_ss(state->V_m, Tc);
}

// one euler step for n, m and h (time step in ms)
void neuron_update_gates(NeuronState *state, float Tc, float dt_ms) {
  // use the old gate values for all three derivatives
  float n_old = state->n;
  float m_old = state->m;
  float h_old = state->h;
  state->n = n_old + dt_ms * (alpha_n(state->V_m, Tc) * (1.0f - n_old) - beta_n(state->V_m, Tc) * n_old);
  state->m = m_old + dt_ms * (alpha_m(state->V_m, Tc) * (1.0f - m_old) - beta_m(state->V_m, Tc) * m_old);
  state->h = h_old + dt_ms * (alpha_h(state->V_m, Tc) * (1.0f - h_old) - beta_h(state->V_m, Tc) * h_old);
} // dn/dt = αₙ(Vₘ,T_{c})(1-n)-βₙ(Vₘ,T_{c})n

// ------- CONDUCTANCE [mS/cm²] -------
// sodium conductance density (120 * m^3 * h)
float neuron_g_na(const NeuronState *state) {
  return 120.0f * state->m * state->m * state->m * state->h;
} // g_{Na} = 120 m³h
// potassium conductance density (36 * n^4)
float neuron_g_k(const NeuronState *state) {
  return 36.0f * state->n * state->n * state->n * state->n;
} // g_{K} = 36 n⁴

// ------- IONIC CURRENTS DENSITIES [µA/cm²] -------
// positive means outward, model at 6.3 °C
// sodium current density (positive outward)
float neuron_j_na(const NeuronState *state) {
  return neuron_g_na(state) * (state->V_m - E_NA);
} // J_{Na}=g_{Na}(Vₘ-E_{Na})

// potassium current density (positive outward)
float neuron_j_k(const NeuronState *state) { return neuron_g_k(state) * (state->V_m - E_K); } // J_{K}=g_{K}(Vₘ-E_{K})

// leak current density (positive outward)
float neuron_j_l(const NeuronState *state) {
  return G_L * (state->V_m - E_L); //
} // J_{L}=0.3(Vₘ-E_{L})

// one euler step for voltage + gates (current clamp)
void neuron_step_current_clamp(NeuronState *state, float J_cmd, float J_syn, float Tc, float dt_ms) {
  // ionic currents outward, electrode/synaptic currents inward
  float J_ion = neuron_j_na(state) + neuron_j_k(state) + neuron_j_l(state);
  float dV_dt = (J_cmd + J_syn - J_ion) / C_M;
  // both updates use the voltage at the start of the step
  neuron_update_gates(state, Tc, dt_ms);
  state->V_m += dt_ms * dV_dt;
}

// impose voltage + advance gates (voltage clamp)
void neuron_hold_voltage(NeuronState *state, float V_cmd, float Tc, float dt_ms) {
  state->V_m = V_cmd;
  neuron_update_gates(state, Tc, dt_ms);
}

// required electrode current (incl. capacitive + ionic - synaptic)
float neuron_clamp_current(const NeuronState *state, float dV_cmd_dt, float J_syn) {
  return C_M * dV_cmd_dt + neuron_j_na(state) + neuron_j_k(state) + neuron_j_l(state) - J_syn;
}
