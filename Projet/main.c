#include "sys/clock.h"
#include <libopencm3/cm3/scb.h>
#include <libopencm3/cm3/systick.h>
#include <libopencm3/stm32/exti.h>
#include <libopencm3/stm32/gpio.h>
#include <libopencm3/stm32/rcc.h>
#include <libopencm3/stm32/syscfg.h>
#include <libopencm3/stm32/usart.h>
#include <libopencmsis/core_cm3.h>
#include <libopencm3/stm32/timer.h>
#include <libopencm3/stm32/adc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct note{
    char lettre;
    uint32_t temps;
}note_t;

note_t melody[] = {

    { 't', 200 }, { 't', 200 }, { 't', 200 },
    { ' ', 200 },

    { 't', 200 }, { 't', 200 }, { 't', 200 },
    { ' ', 200 },

    { 't', 200 },
    { 'i', 200 },
    { 'a', 200 },
    { 'e', 200 },
    { 't', 400 }
};

note_t vide [] = {{' ', 10}};

volatile uint32_t frequence = 1000;

volatile uint32_t pause = 0;

volatile uint32_t musique = 1;

volatile uint32_t volume = 30;

volatile int offset = 0;

volatile uint32_t supp = 0;

volatile uint32_t cpt = 100;

volatile note_t carac;

#ifndef USE_RAW_REGISTER
#define USE_RAW_REGISTER 1
#endif

void init_LD2(void) {
#if USE_RAW_REGISTER
    /* on positionne ce qu'il faut dans les différents
       registres concernés */
    RCC_AHB1ENR |= 0x01;
    GPIOA_MODER = (GPIOA_MODER & 0xFFFFF3FF) | 0x00000400;
    GPIOA_OTYPER &= ~(0x1 << 5);
    GPIOA_OSPEEDR |= 0x03 << 10;
    GPIOA_PUPDR &= 0xFFFFF3FF;
#else
    rcc_periph_clock_enable(RCC_GPIOA);
    gpio_mode_setup(GPIOA, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, GPIO5);
#endif
}

void init_BP(void) { 
    RCC_AHB1ENR |= 0x02;
    GPIOB_MODER = (GPIOB_MODER & ~GPIO_MODE_MASK(8)) | GPIO_MODE(8, GPIO_MODE_INPUT);
    GPIOB_PUPDR &= 0xFFFFFFF1;
}

void configuration_potentiometre(void) {
    RCC_AHB1ENR |= (1 << 1);
    RCC_APB2ENR |= (1 << 8);
    GPIOB_MODER |= (3 << 0);

    ADC1_CR2 |= (1 << 0);
    ADC1_CR1 &= ~(3 << 24);
    ADC1_SMPR2 |= (7 << 24);
    ADC1_SQR1 = 0;
    ADC2_SQR2 = 0;
    ADC1_SQR3 = (8 << 0);
}

uint32_t mesure_potentiometre(void) {
    ADC1_CR2 |= (1 << 30);
    while (!(ADC1_SR & (1 << 1)))
        ;
    return ADC1_DR;
}

void init_buzzer(void) {

    rcc_periph_clock_enable(RCC_GPIOB);
    gpio_mode_setup(GPIOB, GPIO_MODE_AF, GPIO_PUPD_NONE, GPIO9);
    gpio_set_af(GPIOB, GPIO_AF2, GPIO9);

    rcc_periph_clock_enable(RCC_TIM4);
    timer_set_prescaler(TIM4, 84 - 1);
    timer_set_mode(TIM4, TIM_CR1_CKD_CK_INT, TIM_CR1_CMS_EDGE, TIM_CR1_DIR_UP);
    timer_enable_preload(TIM4);
    timer_continuous_mode(TIM4);
    timer_set_oc_mode(TIM4, TIM_OC4, TIM_OCM_PWM1);
    timer_enable_oc_preload(TIM4, TIM_OC4);
    timer_set_oc_polarity_high(TIM4,TIM_OC4);
    timer_enable_oc_output(TIM4, TIM_OC4);
    timer_enable_counter(TIM4);
}

void toggle_buzzer(void) { 
    TIM4_CR1 ^= 0x1;  
}

void button_irqPC13_init(void) {
#if USE_RAW_REGISTER
    RCC_APB2ENR |= 1 << 14;
    /* set PC13 as EXTI13 input */
    SYSCFG_EXTICR4 = (SYSCFG_EXTICR4 & ~(0xf << 4)) | (0x2 << 4);
    /* Setup interrupt for EXTI13, falling edge */
    EXTI_IMR |= (1 << 13);
    EXTI_RTSR &= ~(1 << 13);
    EXTI_FTSR |= (1 << 13);
    EXTI_PR |= (1 << 13);
    /* enable EXTI15-10 IRQ PC13 */
    NVIC_ISER(40 / 32) = (1 << (40 % 32));
#else
    rcc_periph_clock_enable(RCC_SYSCFG);

    exti_select_source(EXTI13, GPIOC);

    exti_enable_request(EXTI13);
    exti_set_trigger(EXTI13, EXTI_TRIGGER_FALLING);
    exti_reset_request(EXTI13);

    nvic_enable_irq(NVIC_EXTI15_10_IRQ);
    nvic_set_priority(NVIC_EXTI15_10_IRQ, 200);
#endif
}

/* Ne pas optimiser cette fonction : on dépend du nombre
 * approximatif d'instructions qu'elle exécute
 */
__attribute__((optimize("O0"))) void tempo_500ms(void) {
    volatile uint32_t duree;
    /* estimation, suppose que le compilateur n'optimise pas trop... */
    for (duree = 0; duree < 5600000; duree++) {
        ;
    }
}

/* fonction agissant comme une barrière pour les accès mémoires */
inline static void barriere(void) { __asm__ volatile("" ::: "memory"); }

void init_USART(void) {
#if USE_RAW_REGISTER
    RCC_AHB1ENR |= 0x01;
    GPIOA_MODER = (GPIOA_MODER & 0xFFFFFF0F) | 0x000000A0;
    GPIOA_AFRL = (GPIOA_AFRL & 0xFFFF00FF) | 0x00007700;
    USART2_BRR = get_APB1CLK() / 9600;
    USART2_CR3 = 0;
    USART2_CR2 = 0;
    USART2_CR1 = (1 << 2) | (1 << 3) | (1 << 13);
#else
    rcc_periph_clock_enable(RCC_GPIOA);
    rcc_periph_clock_enable(RCC_USART2);
    gpio_mode_setup(GPIOA, GPIO_MODE_AF, GPIO_PUPD_NONE, GPIO2 | GPIO3);
    gpio_set_af(GPIOA, GPIO_AF7, GPIO2 | GPIO3);

    usart_set_baudrate(USART2, 9600);
    usart_set_databits(USART2, 8);
    usart_set_stopbits(USART2, USART_STOPBITS_1);
    usart_set_mode(USART2, USART_MODE_TX);
    usart_set_parity(USART2, USART_PARITY_NONE);
    usart_set_flow_control(USART2, USART_FLOWCONTROL_NONE);

    usart_enable(USART2);
#endif
}

/* Initialisation du timer système (systick) */
/* La fréquence en entrée est en Hz.
 * Elle doit être >= 11Hz du fait de la taille du registre LOAD */
void systick_init(uint32_t freq) {
#if USE_RAW_REGISTER
    /* ATTENTION: la valeur calculée doit tenir dans le registre sur 24 bits */
    uint32_t p = get_SYSCLK() / freq;
    STK_RVR = (p - 1) & 0x00FFFFFF;
    STK_CVR = 0;
    STK_CSR |= STK_CSR_CLKSOURCE | STK_CSR_TICKINT | STK_CSR_ENABLE;
#else
    /* De manière équivalente, mais en passant par l'API

       Note: l'API gère la configuration où la fréquence de l'horloge
       source divisé par 8, on peut alors descendre jusqu'à une
       fréquence de 2Hz (au lieu de 11Hz).
     */
    systick_set_frequency(freq, get_SYSCLK());
    systick_counter_enable();
    /* activation des interruptions en dernier */
    systick_interrupt_enable();
#endif
}

void chg_freq(uint32_t freq){

    if(freq == 0){
        timer_disable_oc_output(TIM4, TIM_OC4);
        timer_disable_counter(TIM4);
        return;
    }

    timer_enable_counter(TIM4);

    uint32_t period = 1000000 / freq;
    timer_set_period(TIM4, period);
    timer_set_oc_value(TIM4, TIM_OC4, volume);
    timer_enable_oc_output(TIM4, TIM_OC4);
}

char _getc(void) {
    if((USART2_SR & USART_SR_RXNE) == 0){
       return '\n';
    }
    return USART2_DR & 0xFF;
}

void sys_tick_handler() {

        switch (carac.lettre) {
            case 'a': frequence = 262 + offset; break; // Do ou Si
            case 'z': frequence = 294 + offset; break; // Re
            case 'e': frequence = 330 + offset; break; // Mi
            case 'r': frequence = 349 + offset; break; // Fa
            case 't': frequence = 392 + offset; break; // Sol
            case 'y': frequence = 440 + offset; break; // La
            case 'u': frequence = 494 + offset; break; // Si
            case 'i': frequence = 523 + offset; break; // Do ou Si
            case 'o': frequence = 587 + offset; break; // Re
            case 'p': frequence = 659 + offset; break; // Mi
            case 'q': frequence = 698 + offset; break; // Fa
            case 's': frequence = 784 + offset; break; // Sol
            case 'd': frequence = 880 + offset; break; // La
            case 'f': frequence = 988 + offset; break; // Si
            case ' ': frequence = 0; break;
            case '!': supp = !supp; break;
            case '+': offset += 1; break;
            case '-': offset -= 1; break;
            case '*': musique = !musique; break;

            default: break;
        }

    volume = mesure_potentiometre() / 50;

    if(offset > 1500 || offset < -245){
        offset = 0;
    }

    if(cpt >= 100){

        carac.lettre = ' ';
        
        chg_freq(frequence);
        
        GPIOB_ODR ^= GPIO9;
        cpt = 0; 
    }
    cpt++;
    pause++;
}

void afficher(char c){
    if(c != ' '){
        printf("%c", c);
    }
}

void _putc(const char c) {
    while ((USART2_SR & 0x80) == 0)
        ;
    USART2_DR = c;
}

void _puts(const char *c) {
    int len = strlen(c);
    for (int i = 0; i < len; i++) {
        _putc(c[i]);
    }
}

static volatile uint32_t mode = 0;

void exti15_10_isr() {
#if USE_RAW_REGISTER
    EXTI_PR |= (1 << 13); /* Clear pending register EXTIPR[13] */
#else
    exti_reset_request(EXTI13);
#endif
    mode = mode ^ 1; /* switch the mode value 0 <-> 1 */
}

void music(note_t* partition, int len){
    char getc;

    for(int i = 0; i < len; i++){
        if(pause >= carac.temps) {
            if(musique){
                carac.lettre = partition[i].lettre;
                carac.temps = partition[i].temps;
            }
            getc = _getc();
            if(getc != '\n'){
                if(!supp){
                    i--;
                }
                carac.lettre = getc;
                carac.temps = 150;
            }
            afficher(carac.lettre);
            pause = 0;
        }
        else {
            i--;
        }
    }
    if(musique)
        tempo_500ms();
}

int main(void) {
    printf("\e[2J\e[1;1H\r\n");
    printf("\e[01;32m*** Welcome to Nucleo F446 ! ***\e[00m\r\n");

    printf("\e[01;31m\t%08lx-%08lx-%08lx\e[00m\r\n", DESIG_UNIQUE_ID0,
           DESIG_UNIQUE_ID1, DESIG_UNIQUE_ID2);
    printf("SYSCLK = %9lu Hz\r\n", get_SYSCLK());
    printf("AHBCLK = %9lu Hz\r\n", get_AHBCLK());
    printf("APB1CLK= %9lu Hz\r\n", get_APB1CLK());
    printf("APB2CLK= %9lu Hz\r\n", get_APB2CLK());
    printf("\r\n");

    rcc_clock_setup_pll(&rcc_hsi_configs[RCC_CLOCK_3V3_84MHZ]);

    init_LD2();
    init_USART();
    init_BP();
    button_irqPC13_init();

    systick_init(1000);

    rcc_periph_clock_enable(RCC_GPIOB);
    rcc_periph_clock_enable(RCC_TIM4);
    init_buzzer();

    configuration_potentiometre();

    printf("Petit rappel des touches disponibles : - azertyuiopqsdf permettent de jouer des notes\n\r- + et - permettent de modifier la fréquence des notes\n\r- Et * pour stopper/activer la musique de fond\n\rEnfin le potentiomètre gère le volume !\n\r");
    
    while(1){
        music(melody, sizeof(melody)/sizeof(note_t));
    }


    return 0;
}
