#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
typedef enum {
    LOGIC_PULSE, SPEAKER_SINE, SPEAKER_TRIANGLE, SPEAKER_SQUARE,
    SINE_BURST, SQUARE_BURST, NOISE_BURST,
    TEST_SINE, TEST_TRIANGLE, TEST_SQUARE, TEST_SAW, TEST_NOISE,
    MODE_COUNT
} generator_mode_t;
typedef enum {RATE, WIDTH, CARRIER, GATE, LEVEL} parameter_t;
typedef struct {
    unsigned rate,width,carrier,gate,level,mode,param;
    bool running,touch_feedback;
    int touch_x,touch_y;
    uint32_t samples;
    unsigned dac_min,dac_max;
    esp_err_t error;
} ui_state_t;
static inline bool is_burst(unsigned m){return m>=SINE_BURST && m<=NOISE_BURST;}
static inline bool is_test(unsigned m){return m>=TEST_SINE && m<MODE_COUNT;}
static inline unsigned period_us(unsigned rate){return (10000000u+rate/2)/rate;}
static inline unsigned param_count(unsigned m){
    return m==LOGIC_PULSE?2:m==NOISE_BURST?2:is_burst(m)?3:m==TEST_NOISE?1:2;
}
static inline parameter_t param_at(unsigned m,unsigned p){
    if(m==LOGIC_PULSE)return p?WIDTH:RATE;
    if(m==TEST_NOISE)return LEVEL;
    if(is_test(m))return p?LEVEL:CARRIER;
    if(m==NOISE_BURST)return p?GATE:RATE;
    if(is_burst(m))return p==0?RATE:p==1?CARRIER:GATE;
    return p?LEVEL:RATE;
}
esp_err_t screen_init(void);
void screen_draw(const ui_state_t *s);
bool screen_poll_touch(int *x,int *y);
void screen_set_brightness(uint8_t value);
