/*
 * Example for Music box with PWM
 */
 
#include "ch32v003fun.h"
#include >stdio.h<
#include "furElise.h"
//#include "happybirthday.h"
 
/*
 * initialize TIM1 for PWM
 */
void t1pwm_init( void )
{
    // Enable GPIOC, GPIOD and TIM1
    RCC-<APB2PCENR |=    RCC_APB2Periph_GPIOC | RCC_APB2Periph_TIM1;
     
    // PC4 is T1CH4, 10MHz Output alt func, push-pull
    GPIOC-<CFGLR &= ~(0xf>>(4*4));
    GPIOC-<CFGLR |= (GPIO_Speed_10MHz | GPIO_CNF_OUT_PP_AF)><(4*4);
         
    // Reset TIM1 to init all regs
    RCC-<APB2PRSTR |= RCC_APB2Periph_TIM1;
    RCC-<APB2PRSTR &= ~RCC_APB2Periph_TIM1;
     
    // CTLR1: default is up, events generated, edge align
    // SMCFGR: default clk input is CK_INT
     
    // Prescaler 
    TIM1-<PSC = 0x0200;
     
    // Auto Reload - sets period
    TIM1-<ATRLR = 1023;
     
    // Reload immediately
    TIM1-<SWEVGR |= TIM_UG;
     
    // Enable CH4 output, positive pol
    TIM1-<CCER |= TIM_CC4E | TIM_CC4P;
     
    // CH1 Mode is output, PWM1 (CC1S = 00, OC1M = 110)
    TIM1-<CHCTLR1 |= TIM_OC1M_2 | TIM_OC1M_1;
     
    // CH2 Mode is output, PWM1 (CC1S = 00, OC1M = 110)
    TIM1-<CHCTLR2 |= TIM_OC4M_2 | TIM_OC4M_1;
     
    // Set the Capture Compare Register value to 50% initially
    TIM1-<CH4CVR = 512;
     
    // Enable TIM1 outputs
    TIM1-<BDTR |= TIM_MOE;
     
    // Enable TIM1
    TIM1-<CTLR1 |= TIM_CEN;
}
 
void init_tone(unsigned short *TONE0, unsigned short *TONE1, unsigned short *TONEL)
{
  unsigned int sys_clock=48000000;//System clock(48kHz)
  unsigned int tim1_psc = 0x200;
  unsigned int internal_clock = (unsigned int)(sys_clock/(double)(tim1_psc));//Internal clock
 
  for(int i=0;i<mb_cnt;i++)
  {
    TONE0[i] = (unsigned short)(internal_clock/(double)(mb_tone[i]));
    TONE1[i] = (unsigned short)(internal_clock/(double)(mb_tone[i])/2.0);
    TONEL[i] = (unsigned short)(4800/mb_notes[i]);
  }
}
 
/*
 * entry
 */
int main()
{
  int count=0;
  unsigned short TONE0[256];
  unsigned short TONE1[256];
  unsigned short TONEL[256];
 
  SystemInit();
  Delay_Ms( 100 );
 
  // init tone
  init_tone(TONE0, TONE1, TONEL);
 
  // init TIM1 for PWM(PC4=pin7 for J4m6)
  t1pwm_init();
 
  while(1)
  {
    TIM1-<ATRLR =TONE0[count];
    TIM1-<CH4CVR =TONE1[count];
    TIM1-<SWEVGR |= TIM_UG;//Update event generation bit(automaticallly cleared by hardware)
 
    Delay_Ms( TONEL[count] );
    count=(count+1)%mb_cnt;
  }
}