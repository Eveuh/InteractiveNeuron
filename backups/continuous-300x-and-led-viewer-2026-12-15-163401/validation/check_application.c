#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "hardware_map.h"
static int checked_printf(const char *format,...);
#define printf checked_printf
#include APPLICATION_SOURCE
#undef printf
ADC_HandleTypeDef hadc1;
static unsigned scenario, batch, delay_calls, flash_count, long_delays, adc_reads;
static TickType_t fake_tick, initial_tick, on_tick, off_tick;
static bool capture, late_once, adc_failure;
static bool replay, voltage_mode, continuous_mode, uart_enabled, tx_pending;
static uint32_t tx_started;
static const uint8_t *tx_data;
static uint16_t tx_length;
UART_HandleTypeDef huart2;
static void complete_tx(void);
static unsigned replay_steps;
static uint32_t mock_raw=2048;
static bool knob_moves;
static uint32_t gpio_levels, clocks;
static uint16_t shifted, outputs;
static int checked_printf(const char *format,...) {
  assert(!capture);
  char buffer[2048];
  va_list args;va_start(args,format);int result=vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);
  if(strstr(buffer,"LED replay:")){replay=true;replay_steps=0;}
  if(strstr(buffer,"LIVE BEGIN:")){
    continuous_mode=true;
    voltage_mode=strstr(buffer,"voltage clamp")!=NULL;
  }
  if(strstr(buffer,"Preparing interactive voltage clamp") || strstr(buffer,"Voltage clamp:"))voltage_mode=true;
  if(strstr(buffer,"Preparing interactive current clamp") || strstr(buffer,"Current clamp:"))voltage_mode=false;
  fputs(buffer,stdout);return result;
}
static unsigned pads(void) {
  if(continuous_mode){
    if(scenario==9)return 3;
    if(scenario==8)return ((batch>=300&&batch<320)||(batch>=900&&batch<920))?3:0;
    return (batch>=300&&batch<320)?scenario:0;
  }
  if(scenario==9)return 3;
  if(scenario==8)return ((batch>=100&&batch<120)||(batch>=350&&batch<370))?3:0;
  if(scenario==10)return (batch>=450&&batch<470)?3:0;
  if(scenario==11)return ((batch>=100&&batch<120)?1:0)|((batch>=105&&batch<125)?2:0);
  if(scenario==12)return ((batch>=100&&batch<120)?3:0)|((batch>=95&&batch<115)?4:0);
  return (batch>=100&&batch<120)?scenario:0;
}
void fake_gpio_clock(void) {}
void HAL_GPIO_Init(int port,GPIO_InitTypeDef *gpio) {(void)gpio;assert(port==GPIOA);}
void HAL_GPIO_WritePin(int port,uint32_t pins,GPIO_PinState value) {
  assert(port==GPIOA);
  uint32_t next=value==GPIO_PIN_SET?gpio_levels|pins:gpio_levels&~pins;
  if(!(gpio_levels&HW_CLOCK_PIN)&&(next&HW_CLOCK_PIN)) {
    shifted=(uint16_t)((shifted<<1)|((next&HW_DATA_PIN)?1:0));clocks++;
  }
  if(!(gpio_levels&HW_LATCH_PIN)&&(next&HW_LATCH_PIN)) {
    assert(clocks==16);clocks=0;
    assert(!(shifted & HW_UNUSED_LED_MASK));
    if(voltage_mode)assert(!(shifted & (UINT16_C(0x3E80))));
    if((shifted & 0x2000) && !(outputs & 0x2000)){on_tick=fake_tick;flash_count++;}
    if(!(shifted & 0x2000) && (outputs & 0x2000)){off_tick=fake_tick;assert((TickType_t)(off_tick-on_tick)>=100U);}
    outputs=shifted;
  }
  gpio_levels=next;
}
GPIO_PinState HAL_GPIO_ReadPin(int port,uint32_t pin) {
  if(continuous_mode && port==BTN_R_GPIO_Port && pin==BTN_R_Pin){
    uint32_t elapsed=fake_tick-initial_tick;
    return elapsed<50U || elapsed>=15000U ? GPIO_PIN_RESET : GPIO_PIN_SET;
  }
  if(port!=GPIOA)return GPIO_PIN_SET;
  unsigned mask=pin==HW_TOUCH_E1_PIN?1:pin==HW_TOUCH_E2_PIN?2:4;
  return pads()&mask?GPIO_PIN_SET:GPIO_PIN_RESET;
}
HAL_StatusTypeDef HAL_ADC_PollForConversion(ADC_HandleTypeDef *adc,uint32_t timeout) {(void)adc;(void)timeout;return adc_failure?HAL_ERROR:HAL_OK;}
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *adc) {(void)adc;adc_reads++;return knob_moves && adc_reads>1 ? 4095U : mock_raw;}
void tband_freertos_scheduler_started(void) {}
void tband_gather_system_metadata(void) {}
int tband_trigger_snapshot(void) {return 0;}
TaskHandle_t xTaskCreateStatic(void (*entry)(void *),const char *name,uint32_t size,void *args,uint32_t priority,StackType_t *stack,StaticTask_t *tcb) {
  (void)entry;(void)name;(void)size;(void)args;(void)priority;(void)stack;(void)tcb;return (void *)1;
}
void vTaskStartScheduler(void) {}
TickType_t xTaskGetTickCount(void) {return fake_tick;}
void vTaskDelay(TickType_t ticks) {
  assert(!capture || continuous_mode);fake_tick+=ticks;long_delays++;complete_tx();
}
BaseType_t xTaskDelayUntil(TickType_t *wake,TickType_t period) {
  if(continuous_mode){
    assert(period==10U);*wake+=period;fake_tick=*wake;
    batch++;delay_calls++;complete_tx();return pdTRUE;
  }
  if(replay){
    assert(period==10U && !capture);*wake+=period;fake_tick=*wake;
    if(++replay_steps==500U)replay=false;
    return pdTRUE;
  }
  assert(period==10U && batch<500);
  *wake+=period;
  BaseType_t delayed=pdTRUE;
  if(late_once && batch==200) {fake_tick=*wake+5U;delayed=pdFALSE;}
  else fake_tick=*wake;
  batch++;delay_calls++;
  capture=batch<500;
  return delayed;
}
static void reset(unsigned input,TickType_t start,bool late) {
  assert(outputs==0);scenario=input;batch=0;delay_calls=0;flash_count=0;long_delays=0;
  fake_tick=start;initial_tick=start;capture=false;replay=false;voltage_mode=false;continuous_mode=false;uart_enabled=false;tx_pending=false;huart2.gState=HAL_UART_STATE_READY;late_once=late;adc_failure=false;adc_reads=0;
}
static unsigned trace_spikes(void) {
  unsigned count=0;
  for(unsigned i=1;i<=5000;i++) {
    assert(isfinite(voltage_trace[i]));
    if(voltage_trace[i-1]<0&&voltage_trace[i]>=0)count++;
  }
  return count;
}
static void verify_trace(unsigned expected_spikes,unsigned e1,unsigned e2,unsigned inh,unsigned elapsed) {
  assert(batch==500 && delay_calls==500 && outputs==0);
  assert(synaptic_trace[500].wall_ms==elapsed && synaptic_trace[500].presses==0);
  unsigned counts[3]={0,0,0};
  for(unsigned i=0;i<=500;i++) {
    counts[0]+=(synaptic_trace[i].presses&TOUCH_E1_MASK)!=0;
    counts[1]+=(synaptic_trace[i].presses&TOUCH_E2_MASK)!=0;
    counts[2]+=(synaptic_trace[i].presses&TOUCH_I_MASK)!=0;
    assert(isfinite(synaptic_trace[i].e1_current)&&isfinite(synaptic_trace[i].e2_current)&&isfinite(synaptic_trace[i].i_current));
    if(i>0)assert(synaptic_trace[i].wall_ms>=synaptic_trace[i-1].wall_ms);
  }
  assert(counts[0]==e1 && counts[1]==e2 && counts[2]==inh);
  assert(trace_spikes()==expected_spikes && flash_count==expected_spikes);
}
static void verify_voltage(float command,unsigned input) {
  NeuronState neuron;neuron_init(&neuron);
  for(unsigned i=0;i<20000;i++)neuron_hold_voltage(&neuron,command,6.3f,0.01f);
  float baseline=neuron_clamp_current(&neuron,0,0);
  reset(input,0,false);run_synaptic_interactive(VOLTAGE_CLAMP,command);
  verify_trace(0,!!(input&1),!!(input&2),!!(input&4),5000);
  assert(long_delays==0);
  for(unsigned i=0;i<=5000;i++)assert(voltage_trace[i]==command);
  for(unsigned i=0;i<=500;i++) {
    const SynapticSample *sample=&synaptic_trace[i];
    float syn=sample->e1_current+sample->e2_current+sample->i_current;
    assert(isfinite(sample->clamp_current));
    assert(fabsf(sample->clamp_current+syn-baseline)<0.01f);
    if(command==0)assert(sample->e1_current==0 && sample->e2_current==0);
    if(command==-80)assert(sample->i_current==0);
  }
}
void HAL_NVIC_ClearPendingIRQ(int irq){assert(irq==USART2_IRQn);}
void HAL_NVIC_SetPriority(int irq,uint32_t priority,uint32_t subpriority){assert(irq==USART2_IRQn && priority==5U && subpriority==0U);}
void HAL_NVIC_EnableIRQ(int irq){assert(irq==USART2_IRQn);uart_enabled=true;}
void HAL_NVIC_DisableIRQ(int irq){assert(irq==USART2_IRQn);uart_enabled=false;capture=false;}
HAL_StatusTypeDef HAL_UART_Transmit_IT(UART_HandleTypeDef *uart,const uint8_t *data,uint16_t length){
  assert(uart==&huart2 && uart_enabled && length>0 && length<=256);
  assert(uart->gState==HAL_UART_STATE_READY);
  tx_data=data;tx_length=length;tx_started=fake_tick;tx_pending=true;
  uart->gState=HAL_UART_STATE_BUSY_TX;
  capture=continuous_mode;
  return HAL_OK;
}
HAL_StatusTypeDef HAL_UART_AbortTransmit(UART_HandleTypeDef *uart){
  assert(uart==&huart2);uart->gState=HAL_UART_STATE_READY;tx_pending=false;return HAL_OK;
}
static void complete_tx(void){
#ifdef STALL_UART
  if(continuous_mode)return;
#endif
  if(tx_pending && (uint32_t)(fake_tick-tx_started)>=2U){
    fwrite(tx_data,1,tx_length,stdout);
    tx_pending=false;huart2.gState=HAL_UART_STATE_READY;
  }
}
int main(void) {
  leds_init();
  MenuState navigation;menu_init(&navigation);navigation.screen=SELECT_STIMULUS;
  for(unsigned i=0;i<4;i++)menu_down(&navigation);
  assert(navigation.highlighted_modes.stimulus==ELECTRICAL);
  menu_up(&navigation);assert(navigation.highlighted_modes.stimulus==SYNAPTIC_LIVE);
  menu_enter(&navigation);menu_enter(&navigation);
  assert(navigation.running_modes.stimulus==SYNAPTIC_LIVE);
  reset(0,0,false);run_current_pulse(0.0f);assert(flash_count==0U && outputs==0U);
  reset(0,0,false);run_current_pulse(20.0f);assert(flash_count==trace_spikes() && flash_count>0 && outputs==0U);
  const float steps[]={-80.0f,-20.0f,40.0f};
  for(unsigned i=0;i<3;i++){
    reset(0,0,false);run_voltage_step(steps[i]);assert(flash_count==0U && outputs==0U);
  }
  const unsigned masks[]={0,1,2,3,4,7};
  const unsigned expected[]={0,0,0,1,0,0};
  float reference[5001];
  for(unsigned j=0;j<6;j++) {
    run_synaptic_test((uint8_t)masks[j]);memcpy(reference,voltage_trace,sizeof(reference));
    reset(masks[j],0,false);run_synaptic_interactive(CURRENT_CLAMP, 0.0f);
    verify_trace(expected[j],!!(masks[j]&1),!!(masks[j]&2),!!(masks[j]&4),5000);
    for(unsigned i=0;i<=5000;i++)assert(fabsf(voltage_trace[i]-reference[i])<0.00001f);
  }
  reset(8,0,false);run_synaptic_interactive(CURRENT_CLAMP, 0.0f);verify_trace(2,2,2,0,5000);
  reset(9,0,false);run_synaptic_interactive(CURRENT_CLAMP, 0.0f);verify_trace(0,0,0,0,5000);
  reset(10,0,false);run_synaptic_interactive(CURRENT_CLAMP, 0.0f);verify_trace(1,1,1,0,5000);
  reset(11,0,false);run_synaptic_interactive(CURRENT_CLAMP, 0.0f);verify_trace(1,1,1,0,5000);
  reset(12,0,false);run_synaptic_interactive(CURRENT_CLAMP, 0.0f);verify_trace(0,1,1,1,5000);
  reset(3,UINT32_MAX-2500U,false);run_synaptic_interactive(CURRENT_CLAMP, 0.0f);verify_trace(1,1,1,0,5000);
  reset(3,0,true);run_synaptic_interactive(CURRENT_CLAMP, 0.0f);verify_trace(1,1,1,0,5005);
  MenuState menu;menu_init(&menu);menu.running_modes.stimulus=SYNAPTIC;
  reset(3,0,false);adc_failure=true;run_selected_experiment(&menu);
  verify_trace(1,1,1,0,5000);assert(adc_reads==0);
  float commands[]={-80,-65,-20,0,40};
  for(unsigned c=0;c<5;c++)for(unsigned m=0;m<6;m++)verify_voltage(commands[c],masks[m]);
  menu.running_modes.clamp=VOLTAGE_CLAMP;
  reset(3,0,false);mock_raw=0;knob_moves=true;run_selected_experiment(&menu);
  verify_trace(0,1,1,0,5000);assert(adc_reads==1 && menu.potentiometer_raw==0);
  for(unsigned i=0;i<=5000;i++)assert(voltage_trace[i]==-80);
  knob_moves=false;mock_raw=2048;
  reset(3,0,false);adc_failure=true;voltage_trace[0]=1234;
  run_selected_experiment(&menu);assert(batch==0 && !menu.potentiometer_valid && voltage_trace[0]==1234);
  menu.potentiometer_valid=true;menu.potentiometer_raw=2048;
  puts("MENU_VC_BEGIN");menu_print(&menu);puts("MENU_VC_END");
  menu.running_modes.clamp=CURRENT_CLAMP;menu.potentiometer_valid=false;
  puts("MENU_CC_BEGIN");menu_print(&menu);puts("MENU_CC_END");
  const unsigned live_inputs[]={0,1,3,7,8,9};
  const unsigned live_spikes[]={0,0,1,0,2,0};
  for(unsigned i=0;i<6;i++){
    reset(live_inputs[i],0,false);run_synaptic_continuous(CURRENT_CLAMP,0.0f);
    assert(batch==1503U && flash_count==live_spikes[i] && outputs==0U && !uart_enabled);
  }
  float live_commands[]={-65.0f,40.0f};
  for(unsigned i=0;i<2;i++){
    reset(3,0,false);run_synaptic_continuous(VOLTAGE_CLAMP,live_commands[i]);
    assert(batch==1503U && flash_count==0U && outputs==0U && !uart_enabled);
  }
  fprintf(stderr,"PASS: live trials match automatic-model traces; single/held/repeated/simultaneous/delayed touches; inhibition; five-second timing; timer wrap; late-batch accounting; complete soma flashes; no UART or blocking flash during capture; mode dispatch.\n");
  return 0;
}
