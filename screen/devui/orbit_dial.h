/* SPDX-License-Identifier: GPL-3.0-or-later
 * Passive speedometer. The j/G pair is one active-uplink snapshot. Never start a
 * download or infer a session total from samples of an instantaneous speed. */
#include "orbit_digits.h"
struct ob_dial_series {
  long long now,peak;
  const unsigned *points;
  int n,slots;
};
static struct ob_dial_series ob_dial_read(int up) {
  const struct speed_chart *c=&data.chart;
  long long rate=up?data.live.up:data.live.down;
  struct ob_dial_series s={.now=-1,.peak=-1};
  if(!ob_matched()||rate<0)return s;
  s.now=s.peak=rate;
  if(c->step<=0||c->step>60||!c->n)return s;
  s.slots=60/c->step;
  s.n=c->n<s.slots?c->n:s.slots;
  s.points=(up?c->up:c->down)+c->n-s.n;
  for(int i=0;i<s.n;i++)if(s.points[i]>s.peak)s.peak=s.points[i];
  return s;
}
/* Fixed, shared log scale (0..2 Gbit/s) so a traffic burst doesn't shrink
 * the other ring. Only the arc saturates; the numeric reading never does. */
static float ob_dial_level(long long kbps) {
  return kbps<=0?0.f:fminf(1.f,log1pf((float)kbps/2000.f)/logf(1001.f));
}
static void ob_dial_arc(int up,const struct ob_dial_series *s,float level) {
  const float radius=up?62.f:74.f,half=up?2.8f:4.6f,limit=2.29f;
  if(!up)ob_ticks(160,162,82.f,-limit,limit,50,5,level>0?level:-1.f);
  float tip=2*limit*level-limit,peak=2*limit*ob_dial_level(s->peak)-limit;
  float sx=-radius*sinf(limit),sy=-radius*cosf(limit),tx=radius*sinf(tip),ty=-radius*cosf(tip);
  for(int y=-87;y<=65;y++)for(int x=-87;x<=87;x++) {
    float d=fabsf(sqrtf((float)(x*x+y*y))-radius);
    if(d>half+5)continue;
    float a=atan2f((float)x,(float)-y);
    float edge=fabsf(a)<=limit?d:hypotf(abs(x)+sx,y-sy);
    float ink=fminf(1.f,half+.5f-edge);
    int px=160+x,py=162+y;
    if(ink>0)html_view_fill_rect(px,py,1,1,up?43:27,up?46:49,up?79:80,(int)(235*ink));
    if(level<=0)continue;
    float end=hypotf(x-tx,y-ty);
    float dist=a>=-limit&&a<=tip?d:fminf(hypotf(x-sx,y-sy),end);
    float t=fmaxf(0.f,fminf(1.f,(a+limit)/(tip+limit+.001f)));
    const struct ob_palette *p=ob_palette();
    unsigned start=up?p->base_up:p->base,finish=up?p->up:p->down;
    int r=(start>>16)*(1-t)+(finish>>16)*t,g=((start>>8)&255)*(1-t)+((finish>>8)&255)*t;
    int b=(start&255)*(1-t)+(finish&255)*t;
    if(dist<half+5)html_view_fill_rect(px,py,1,1,r,g,b,(int)(60*(1.f-dist/(half+5))));
    if(dist<half+.5f)html_view_fill_rect(px,py,1,1,r,g,b,(int)(255*fminf(1.f,half+.5f-dist)));
    if(end<half)html_view_fill_rect(px,py,1,1,230,252,255,(int)(238*fminf(1.f,half-end)));
  }
  /* A white witness mark holds the recent peak after the live tip recedes. */
  if(s->peak>0&&peak-tip>.09f) {
    float dx=sinf(peak),dy=-cosf(peak);
    orbit_line(160+lroundf((radius-half-1)*dx),162+lroundf((radius-half-1)*dy),
               160+lroundf((radius+half+1)*dx),162+lroundf((radius+half+1)*dy),211,230,255);
  }
}
static void ob_dial_spark(int up,const struct ob_dial_series *s) {
  if(s->n<2)return;
  unsigned color=up?ob_palette()->up:ob_palette()->down;
  int left=up?249:19,px=0,py=0;
  for(int y=179;y<=207;y+=14)html_view_fill_rect(left,y,52,1,166,184,238,46);
  for(int i=0;i<s->n;i++) {
    int x=left+51*(s->slots-s->n+i)/(s->slots-1);
    int y=207-(int)(29.*s->points[i]/(s->peak?s->peak:1));
    if(i) {
      for(int k=px;k<x;k++) {
        int top=py+(y-py)*(k-px)/(x-px);
        html_view_fill_vgrad(k,top,1,209-top,OB_RGB(color),85,5);
      }
      orbit_line(px,py,x,y,OB_RGB(color));
    }
    px=x;py=y;
  }
}
/* Save only the rectangle under the moving arcs. Numeric readings, plots and
 * hit targets always use the latest snapshot, not intermediate values. */
static uint16_t ob_face[154][176];
static void ob_dial_paint(const uint16_t *base) {
  if(!ob_style.plain) {
    char num[40];ob_rate_parts(ob_dial_read(0).now,num,sizeof(num));
    ob_digits(160,157,103,39,num,0xf6fcff);
  }
  for(int y=0;y<154;y++)memcpy(ob_face[y],base+(75+y)*W+72,sizeof(ob_face[y]));
  for(int up=0;up<2;up++) {
    struct ob_dial_series s=ob_dial_read(up);
    ob_dial_arc(up,&s,ob_dial_level(s.now));ob_dial_spark(up,&s);
  }
}
static struct {
  int source;
  float from[2],to[2];
  long long start,end;
} ob_sweep;
static float ob_display_level(int k,long long now) {
  if(now>=ob_sweep.end)return ob_sweep.to[k];
  float t=fmaxf(0.f,(now-ob_sweep.start)/400.f);
  return ob_sweep.from[k]+(ob_sweep.to[k]-ob_sweep.from[k])*t*t*(3-2*t);
}
static int ob_sweep_paint(struct drm_buf *b,long long now,int animate) {
  struct ob_dial_series series[]={ob_dial_read(0),ob_dial_read(1)};
  float levels[]={ob_dial_level(series[0].now),ob_dial_level(series[1].now)};
  if(!animate||series[0].now<0||series[1].now<0||ob_sweep.source!=data.live.source) {
    ob_sweep.source=animate&&series[0].now>=0&&series[1].now>=0?data.live.source:0;
    ob_sweep.end=0;memcpy(ob_sweep.to,levels,sizeof(levels));return 0;
  }
  if(levels[0]!=ob_sweep.to[0]||levels[1]!=ob_sweep.to[1]) {
    int move=0;
    for(int k=0;k<2;k++) {
      ob_sweep.from[k]=ob_display_level(k,now);
      if(fabsf(levels[k]-ob_sweep.from[k])>.004f)move=1;
      ob_sweep.to[k]=levels[k];
    }
    ob_sweep.start=now;ob_sweep.end=now+(move?400:0);
  }
  if(now>=ob_sweep.end)return 0;
  for(int y=0;y<154;y++)memcpy((uint8_t*)b->map+(75+y)*b->pitch+144,ob_face[y],sizeof(ob_face[y]));
  html_view_target_sized((uint16_t*)b->map,W,H,b->pitch/2);
  for(int k=0;k<2;k++)ob_dial_arc(k,&series[k],ob_display_level(k,now));
  html_view_target_end();return 1;
}
enum { DIAL_RSRP, DIAL_SINR, DIAL_RSRQ, DIAL_WIFI };
static void ob_dial_signal(int row,int kind,long long v) {
  const char *label[]={L("RSRP",orbit_relay()?"蜂窝强度":"信号强度"),L("SINR","信噪比"),L("RSRQ","信号质量"),L("Wi-Fi","中继强度")};
  const int low[]={-125,-10,-20,-95},high[]={-75,30,-5,-40};
  int y=271+26*row,ok=v!=NO_FIGURE;
  int q=kind==DIAL_WIFI?(v>=-55?4:v>=-65?3:v>=-75?2:1):
        kind==DIAL_RSRQ?(v>=-9?4:v>=-12?3:v>=-15?2:1):ob_quality(v,kind==DIAL_SINR);
  const char *color=q>=3?"#62eabd":q==2?"#ffd188":"#ff937e";
  int lit=!ok?0:v>=high[kind]?20:v<=low[kind]?1:1+(int)((v-low[kind])*19/(high[kind]-low[kind]));
  ob_text(21,y,57,13,"soft medium",label[kind]);
  for(int i=0;i<20;i++)ob_round(81+i*6,y+4,4,11,2,i<lit?color:"#293750");
  char num[32];if(ok)snprintf(num,sizeof(num),"%lld",v);else strcpy(num,"--");
  ob_fig(204,y-3,93,17,!ok?"right soft":q>=3?"right mint":q==2?"right amber":"right coral",num,ok?(kind==DIAL_WIFI||kind==DIAL_RSRP?"dBm":"dB"):"",12);
}
static void ob_dial(void) {
  const struct toolbox_info *h=&data.toolbox;
  int cell=!stale()&&h->has&&h->sim!=0&&!ob_state("search")&&!ob_state("limited")&&!ob_state("absent");
  int relay=orbit_relay();
  char line[112],band[24],num[40];
  ob_panel(10,31,106,33,"sky");
  ob_text(12,36,102,15,"ice head center",L("Desk view ›","横屏桌面 ›"));
  ob_hit(4,24,116,48,"ob-desk");
  if(stale())strcpy(line,L("Updating","正在更新"));
  else if(relay)strcpy(line,data.uplink.state=='g'?L("Wi-Fi · Sign in","中继待认证"):L("Wi-Fi relay","无线中继"));
  else if(ob_cell_bad()||!cell)snprintf(line,sizeof(line),"%s",ob_service());
  else if(data.live.has&&data.live.fallback>=0)strcpy(line,L("Back on mobile","已回退蜂窝"));
  else if(h->width_mhz)snprintf(line,sizeof(line),"%s · %s · %d MHz",ob_value(h->radio),ob_band(band,sizeof(band)),h->width_mhz);
  else snprintf(line,sizeof(line),"%s · %s",ob_value(h->radio),ob_band(band,sizeof(band)));
  int warn=!ob_matched()||(relay?data.uplink.state=='g':data.live.fallback>=0);
  int badge=html_view_text_width_px(line,12)+30;
  if(badge>180)badge=180;
  add("<div class=\"box pill\" style=\"left:%dpx;top:33px;width:%dpx;height:26px\"></div>",306-badge,badge);
  ob_round(316-badge,43,6,6,3,warn?"#ffb86c":"#65deff");
  ob_text(327-badge,37,badge-25,12,warn?"amber head":"ice head",line);
  ob_hit(122,27,188,41,relay&&reachable(UPLINK)?"uplink":"ob-radio");
  ob_panel(10,68,300,189,"dial");
  for(int up=0;up<2;up++) {
    struct ob_dial_series s=ob_dial_read(up);
    const char *unit=ob_rate_parts(s.now,num,sizeof(num));
    if(!up) {
      ob_text(110,114,100,13,"ice center head",L("↓ Down","↓ 下行"));
      int size=46;
      while(size>24&&html_view_text_width_px(num,size)>104)size-=2;
      if(ob_style.plain)ob_text(105,132+(46-size)/2,110,size,"clock center",num);
      else add("<!--reading:%s-->",num);
      ob_text(116,183,88,13,"soft center medium",unit);
    } else {
      snprintf(line,sizeof(line),"↑ %s %s",num,unit);
      ob_text(102,220,116,16,"lilac center head",line);
    }
    int x=up?243:13;
    unit=ob_rate_parts(s.peak,num,sizeof(num));
    ob_text(x,96,64,12,up?"center lilac medium":"center ice medium",up?L("Up peak","上行峰值"):L("Dn peak","下行峰值"));
    ob_text(x,116,64,html_view_text_width_px(num,21)>60?17:21,"center head",num);
    ob_text(x,143,64,12,"dim center fine",unit);
    ob_text(x,216,64,12,up?"center lilac":"center ice",s.n>=2?(up?L("↑ 60s","↑ 60 秒"):L("↓ 60s","↓ 60 秒")):"--");
    /* Native-only pixels must participate in render_changed's HTML cache key. */
    add("<!--dial:%lld:%d:",s.now,s.slots);
    for(int i=0;i<s.n;i++)add("%u,",s.points[i]);
    add("-->");
  }
  ob_hit(10,73,300,184,"ob-health");
  ob_panel(10,264,300,87,"");
  if(relay)ob_dial_signal(0,DIAL_WIFI,!stale()&&data.uplink.has_signal?data.uplink.signal:NO_FIGURE);
  ob_dial_signal(relay,DIAL_RSRP,cell?h->rsrp:NO_FIGURE);
  ob_dial_signal(1+relay,DIAL_SINR,cell?h->sinr:NO_FIGURE);
  if(!relay)ob_dial_signal(2,DIAL_RSRQ,cell?h->rsrq:NO_FIGURE);
  ob_hit(10,264,300,87,"ob-radio");
  ob_panel(10,358,300,74,"");
  ob_text(21,364,138,12,"soft fine",L("Cell · carrier","蜂窝 · 运营商"));
  ob_text(21,381,136,16,"head",cell?ob_value(h->carrier):"--");
  if(cell&&h->channel)snprintf(line,sizeof(line),"%llu · PCI %s",h->channel,ob_value(h->pci));
  else snprintf(line,sizeof(line),"%s",ob_service());
  ob_text(21,406,139,12,"dim fine",line);
  ob_text(160,364,137,12,"right soft fine",L("Mobile today","今日蜂窝"));
  int fresh=data.live.has&&!stale();
  ob_volume(line,sizeof(line),fresh?data.live.today:-1);
  ob_fig_text(161,379,136,20,"right",line,12);
  ob_volume(num,sizeof(num),fresh?data.live.cycle:-1);
  snprintf(line,sizeof(line),L("Cycle %s","本期 %s"),num);
  ob_text(161,406,136,12,"right dim fine",line);
  ob_hit(10,358,147,74,"ob-sim");ob_hit(163,358,147,74,"ob-usage");
}
