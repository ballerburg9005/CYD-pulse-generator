#include "screen.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "driver/dac_oneshot.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <math.h>
#include <stdlib.h>
#define OUT GPIO_NUM_23
static const char *TAG="pulse";
static ui_state_t ui={.rate=50,.width=1000,.carrier=1000,.gate=30,.level=50,
                     .mode=TEST_SINE};
static ui_state_t cfg;
static rmt_channel_handle_t ch;
static rmt_encoder_handle_t enc;
static rmt_symbol_word_t words[32];
static dac_oneshot_handle_t dac;
static esp_timer_handle_t timer;
static SemaphoreHandle_t lock;
static bool logic_on,audio_on;
static esp_err_t logic_init_error,audio_init_error,sample_error;
static uint32_t sample_count;
static unsigned sample_min,sample_max;
static int64_t t0;
static int8_t sine[256];
static uint32_t rng=0x1337;

static int noise(void){
    rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
    return (int)(rng&255u)-128;
}
static int triangle(unsigned p){return p<128?2*(int)p-127:383-2*(int)p;}
static void sample(void *arg){
    (void)arg;
    if(xSemaphoreTake(lock,0)!=pdTRUE)return;
    if(audio_on && sample_error==ESP_OK){
        uint64_t elapsed=(uint64_t)(esp_timer_get_time()-t0);
        unsigned p=period_us(cfg.rate);
        unsigned phase=(unsigned)((elapsed%p)*256u/p);
        unsigned tone=(unsigned)(((elapsed%1000000u)*cfg.carrier*256u/1000000u)&255u);
        int v=0;
        switch(cfg.mode){
            case SPEAKER_SINE:v=sine[phase];break;
            case SPEAKER_TRIANGLE:v=triangle(phase);break;
            case SPEAKER_SQUARE:v=phase<128?127:-127;break;
            case TEST_SINE:v=sine[tone];break;
            case TEST_TRIANGLE:v=triangle(tone);break;
            case TEST_SQUARE:v=tone<128?127:-127;break;
            case TEST_SAW:v=(int)tone-128;break;
            case TEST_NOISE:v=noise();break;
            default:
                if(elapsed%p<(uint64_t)p*cfg.gate/100u){
                    if(cfg.mode==SINE_BURST)v=sine[tone];
                    else if(cfg.mode==SQUARE_BURST)v=tone<128?127:-127;
                    else v=noise();
                }
                break;
        }
        int span=is_burst(cfg.mode)?16:(int)cfg.level*32/100;
        uint8_t code=(uint8_t)(128+v*span/128);
        sample_error=dac_oneshot_output_voltage(dac,code);
        if(sample_error==ESP_OK){
            sample_count++;
            if(code<sample_min)sample_min=code;
            if(code>sample_max)sample_max=code;
        }
    }
    xSemaphoreGive(lock);
}
static esp_err_t init_logic(void){
    esp_err_t e=gpio_reset_pin(OUT);if(e!=ESP_OK)return e;
    e=gpio_set_direction(OUT,GPIO_MODE_OUTPUT);if(e!=ESP_OK)return e;
    e=gpio_set_level(OUT,0);if(e!=ESP_OK)return e;
    rmt_tx_channel_config_t c={.gpio_num=OUT,.clk_src=RMT_CLK_SRC_DEFAULT,
        .resolution_hz=1000000,.mem_block_symbols=64,.trans_queue_depth=1};
    e=rmt_new_tx_channel(&c,&ch);if(e!=ESP_OK)return e;
    rmt_copy_encoder_config_t ec={0};
    return rmt_new_copy_encoder(&ec,&enc);
}
static esp_err_t init_audio(void){
    dac_oneshot_config_t dc={.chan_id=DAC_CHAN_1}; /* GPIO26 */
    esp_err_t e=dac_oneshot_new_channel(&dc,&dac);if(e!=ESP_OK)return e;
    e=dac_oneshot_output_voltage(dac,128);if(e!=ESP_OK)return e;
    for(int i=0;i<256;i++)sine[i]=(int8_t)lround(127*sin(6.283185307179586*i/256));
    esp_timer_create_args_t args={.callback=sample,.dispatch_method=ESP_TIMER_TASK,
        .name="audio_test",.skip_unhandled_events=true};
    return esp_timer_create(&args,&timer);
}
static void output_init(void){
    lock=xSemaphoreCreateMutex();if(!lock)abort();
    logic_init_error=init_logic();
    audio_init_error=init_audio();
    ESP_LOGI(TAG,"GPIO23 RMT init: %s; GPIO26 DAC init: %s",
             esp_err_to_name(logic_init_error),esp_err_to_name(audio_init_error));
}
static void report_error(esp_err_t e){
    if(e!=ESP_OK){ui.error=e;ESP_LOGE(TAG,"Output error: %s",esp_err_to_name(e));}
}
static void stop(void){
    if(logic_on){report_error(rmt_disable(ch));logic_on=false;}
    xSemaphoreTake(lock,portMAX_DELAY);
    if(audio_on){
        audio_on=false;
        report_error(esp_timer_stop(timer));
        report_error(dac_oneshot_output_voltage(dac,128));
    }
    xSemaphoreGive(lock);
    ui.running=false;
    ESP_LOGI(TAG,"Output stopped");
}
static void start(void){
    ui.error=ESP_OK;
    ui.samples=0;ui.dac_min=128;ui.dac_max=128;
    if(ui.mode!=LOGIC_PULSE){
        if(audio_init_error!=ESP_OK){report_error(audio_init_error);return;}
        xSemaphoreTake(lock,portMAX_DELAY);
        cfg=ui;t0=esp_timer_get_time();audio_on=true;
        sample_count=0;sample_min=255;sample_max=0;sample_error=ESP_OK;
        esp_err_t e=esp_timer_start_periodic(timer,100);
        if(e!=ESP_OK){audio_on=false;report_error(e);}
        xSemaphoreGive(lock);
        if(e!=ESP_OK)return;
    }else{
        if(logic_init_error!=ESP_OK){report_error(logic_init_error);return;}
        unsigned n=0,low=period_us(ui.rate)-ui.width;
        uint16_t ticks[64];ticks[n++]=ui.width;
        while(low){unsigned t=low>32767?32767:low;ticks[n++]=t;low-=t;}
        if(n&1){
            if(ticks[n-1]>1){ticks[n-1]--;ticks[n++]=1;}
            else{ticks[n-2]--;ticks[n++]=1;}
        }
        for(unsigned i=0;i<n/2;i++)words[i]=(rmt_symbol_word_t){
            .duration0=ticks[2*i],.level0=i==0,
            .duration1=ticks[2*i+1],.level1=0};
        esp_err_t e=rmt_enable(ch);
        if(e!=ESP_OK){report_error(e);return;}
        logic_on=true;
        rmt_transmit_config_t tc={.loop_count=-1,.flags.eot_level=0};
        e=rmt_transmit(ch,enc,words,n/2*sizeof(words[0]),&tc);
        if(e!=ESP_OK){stop();report_error(e);return;}
    }
    ui.running=true;
    ESP_LOGI(TAG,"Started %s mode=%u rate=%u.%u Hz tone=%u Hz",
             ui.mode==LOGIC_PULSE?"GPIO23 RMT":"GPIO26 DAC",ui.mode,
             ui.rate/10,ui.rate%10,ui.carrier);
}
static void refresh_stats(void){
    if(!audio_on)return;
    xSemaphoreTake(lock,portMAX_DELAY);
    ui.samples=sample_count;
    ui.dac_min=sample_count?sample_min:128;
    ui.dac_max=sample_count?sample_max:128;
    esp_err_t e=sample_error;
    xSemaphoreGive(lock);
    if(e!=ESP_OK){stop();report_error(e);}
    else ESP_LOGD(TAG,"DAC writes %lu range %u..%u",
                  (unsigned long)ui.samples,ui.dac_min,ui.dac_max);
}
static bool in(int x,int y,int l,int t,int w,int h){return x>=l&&x<l+w&&y>=t&&y<t+h;}
static int clamp(int n,int lo,int hi){return n<lo?lo:n>hi?hi:n;}
typedef enum {NONE,MODE_PREV,MODE_NEXT,PARAM_PREV,PARAM_NEXT,ADJ_0,ADJ_1,ADJ_2,ADJ_3,START_STOP} action_t;
static action_t hit(int x,int y){
    if(ui.running)return START_STOP;
    if(in(x,y,24,25,44,32))return MODE_PREV;
    if(in(x,y,72,25,224,32))return MODE_NEXT;
    if(in(x,y,24,76,44,30))return PARAM_PREV;
    if(in(x,y,72,76,224,30))return PARAM_NEXT;
    for(int i=0;i<4;i++)if(in(x,y,24+69*i,136,65,34))return ADJ_0+i;
    if(in(x,y,24,178,272,42))return START_STOP;
    return NONE;
}
static bool repeatable(action_t a){return a>=ADJ_0&&a<=ADJ_3;}
static void act(action_t a){
    if(a==START_STOP){if(ui.running)stop();else start();return;}
    if(ui.running||a==NONE)return;
    ui.error=ESP_OK;
    if(a==MODE_PREV||a==MODE_NEXT){
        ui.mode=(ui.mode+MODE_COUNT+(a==MODE_PREV?-1:1))%MODE_COUNT;
        ui.param=0;return;
    }
    if(a==PARAM_PREV||a==PARAM_NEXT){
        unsigned n=param_count(ui.mode);
        ui.param=(ui.param+n+(a==PARAM_PREV?-1:1))%n;return;
    }
    if(!repeatable(a))return;
    unsigned i=a-ADJ_0;
    static const int f[]={-50,-1,1,50},w[]={-100,-10,10,100},
                     c[]={-500,-100,100,500},g[]={-20,-10,10,20},
                     l[]={-20,-10,10,20};
    switch(param_at(ui.mode,ui.param)){
        case RATE:ui.rate=clamp((int)ui.rate+f[i],5,400);break;
        case WIDTH:ui.width=clamp((int)ui.width+w[i],10,10000);break;
        case CARRIER:ui.carrier=clamp((int)ui.carrier+c[i],200,2000);break;
        case GATE:ui.gate=clamp((int)ui.gate+g[i],10,90);break;
        case LEVEL:ui.level=clamp((int)ui.level+l[i],0,100);break;
    }
}
void app_main(void){
    output_init();
    const i2c_config_t c={.mode=I2C_MODE_MASTER,.sda_io_num=21,.scl_io_num=22,
        .sda_pullup_en=GPIO_PULLUP_ENABLE,.scl_pullup_en=GPIO_PULLUP_ENABLE,.master.clk_speed=100000};
    ESP_ERROR_CHECK(i2c_param_config(I2C_NUM_0,&c));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_NUM_0,I2C_MODE_MASTER,0,0,0));
    ESP_ERROR_CHECK(screen_init());screen_set_brightness(65);
    screen_draw(&ui);
    int64_t last_seen=0,down_at=0,next_repeat=0,marker_until=0,next_stats=0;
    bool pressed=false;
    action_t held=NONE;
    for(;;){
        bool dirty=false;
        int x,y;
        bool down=screen_poll_touch(&x,&y);
        int64_t now=esp_timer_get_time();
        if(down){
            last_seen=now;
            if(!pressed){
                pressed=true;down_at=now;next_repeat=now+450000;
                held=hit(x,y);act(held);
                ui.touch_feedback=true;ui.touch_x=x;ui.touch_y=y;
                marker_until=now+300000;dirty=true;
            }else if(repeatable(held)&&hit(x,y)==held&&now>=next_repeat){
                act(held);
                next_repeat=now+(now-down_at>1600000?65000:140000);
                ui.touch_feedback=true;ui.touch_x=x;ui.touch_y=y;
                marker_until=now+300000;dirty=true;
            }
        }else if(pressed&&now-last_seen>=150000){pressed=false;held=NONE;}
        if(ui.touch_feedback&&now>=marker_until){ui.touch_feedback=false;dirty=true;}
        if(ui.running&&ui.mode!=LOGIC_PULSE&&now>=next_stats){
            refresh_stats();next_stats=now+500000;dirty=true;
        }
        if(dirty)screen_draw(&ui);
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}
