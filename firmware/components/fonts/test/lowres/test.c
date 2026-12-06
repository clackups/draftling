/* Host test of the low-res font chain (lowres.c), see run.sh. */
#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "lowres.h"
extern const lv_font_t hires_14, hires_16, hires_18, hires_22, hires_cyrillic_22, hires_cyrillic_16, hires_hebrew_18, hires_latina_14, hires_latinx_16;
#define W 700
#define H 190
static uint8_t s_buf[W*H*2], s_disp[W*20];
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *p){(void)a;(void)p;lv_display_flush_ready(d);}
static int fail;
static void chk(const lv_font_t *f, uint32_t cp, const lv_font_t *want){
    lv_font_glyph_dsc_t g; memset(&g,0,sizeof g);
    bool ok=lv_font_get_glyph_dsc(f,&g,cp,0);
    if(!ok||g.resolved_font!=want){printf("FAIL U+%04X: ok=%d font=%p want=%p\n",(unsigned)cp,ok,(void*)g.resolved_font,(void*)want);fail=1;}
}
int main(void){
    lv_init();
    lv_display_t *d=lv_display_create(W,10); lv_display_set_flush_cb(d,flush);
    lv_display_set_buffers(d,s_disp,NULL,sizeof s_disp,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lowres_init();
    if(lowres_26.line_height!=26||lowres_30.line_height!=30||lowres_34.line_height!=34||lowres_41.line_height!=41){printf("FAIL metrics\n");fail=1;}
    if(lv_font_get_glyph_width(&lowres_26,'M',0)!=13||lv_font_get_glyph_width(&lowres_30,'M',0)!=15||lv_font_get_glyph_width(&lowres_34,'M',0)!=17||lv_font_get_glyph_width(&lowres_41,'M',0)!=21){printf("FAIL cells\n");fail=1;}
    chk(&lowres_26,'A',&lowres_26);
    chk(&lowres_30,0x0416,&hires_cyrillic_16);
    chk(&lowres_34,0x05D0,&hires_hebrew_18);
    chk(&lowres_26,0x0141,&hires_latina_14);
    chk(&lowres_30,0x1EA0,&hires_latinx_16);
    chk(&lowres_41,0x0416,&hires_cyrillic_22);
    chk(&lowres_22,'A',&lowres_22);
    lv_obj_t *c=lv_canvas_create(lv_screen_active());
    lv_canvas_set_buffer(c,s_buf,W,H,LV_COLOR_FORMAT_RGB565);
    lv_canvas_fill_bg(c,lv_color_white(),LV_OPA_COVER);
    lv_layer_t L; lv_canvas_init_layer(c,&L);
    const lv_font_t *fs[]={&lowres_22,&lowres_26,&lowres_30,&lowres_34,&lowres_41};
    int y=0;
    for(int i=0;i<5;i++){
        lv_draw_label_dsc_t dsc; lv_draw_label_dsc_init(&dsc);
        dsc.font=fs[i]; dsc.color=lv_color_black(); dsc.text="Heading AVWgs \xc5\x81\xc3\xa9 \xd0\x96\xd1\x8f \xd7\xa9";
        lv_area_t a={4,y,W-1,y+fs[i]->line_height}; lv_draw_label(&L,&dsc,&a); y+=fs[i]->line_height;
    }
    lv_canvas_finish_layer(c,&L);
    FILE *f=fopen("h.pgm","wb"); fprintf(f,"P5\n%d %d\n255\n",W,H);
    const uint16_t *px=(const uint16_t*)s_buf; for(int i=0;i<W*H;i++) fputc(((px[i]>>5)&0x3f)*255/63,f); fclose(f);
    printf(fail?"FAILED\n":"chains ok\n"); return fail;
}
