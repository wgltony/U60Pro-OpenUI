/* SPDX-License-Identifier: GPL-3.0-or-later
 * Earth: five read-first dashboards over the existing feature navigation.
 * No credential or device-supplied string is ever used as a link target. */
#include "orbit_chart.h"
enum { OB_HOME, OB_RADIO, OB_CLIENTS, OB_ROUTES, OB_CONTROL, OB_COUNT };
enum { OB_MAIN, OB_LOOK, OB_COMPARE, OB_USAGE, OB_HEALTH, OB_BATTERY, OB_THERMAL, OB_WEEK, OB_SIM, OB_SHARE };
static int ob_private_local;
static int orbit_tab, orbit_sheet, orbit_classic, orbit_night, orbit_compact, orbit_privacy;
static int orbit_active(void) { return page==MENU && !dialog && !orbit_classic; }
static int orbit_relay(void) { return data.uplink.has && (data.uplink.state=='n'||data.uplink.state=='g'); }
static const char *ob_value(const char *s) { return *s?s:"--"; }
static void ob_text(int x,int y,int w,int size,const char *cls,const char *s) {
  add("<div class=\"box orbit-text %s\" style=\"left:%dpx;top:%dpx;width:%dpx;height:%dpx;font-size:%dpx;line-height:%dpx\">",cls,x,y,w,size+6,size,size+6);
  shortened(s,w-2,size);add("</div>");
}
/* A figure and its unit as one run, so the layout engine sets both on one baseline;
 * the unit is smaller and dimmer. `cls` may carry "right" or "center". */
static void ob_fig(int x,int y,int w,int size,const char *cls,const char *num,const char *unit,int unit_size) {
  add("<div class=\"box orbit-text fig %s\" style=\"left:%dpx;top:%dpx;width:%dpx;height:%dpx;font-size:%dpx;line-height:%dpx\">",cls,x,y,w,size+6,size,size+6);
  escaped(num);
  /* A percent sign belongs to its figure; a word unit stands a hair apart. */
  if(unit&&*unit){add("<span class=\"unit\" style=\"font-size:%dpx%s\">",unit_size,*unit=='%'?";padding-left:1px":"");escaped(unit);add("</span>");}
  add("</div>");
}
/* "2.53 GB" -> "2.53" + "GB": a reading whose first word is a number. Else all figure. */
static void ob_fig_text(int x,int y,int w,int size,const char *cls,const char *s,int unit_size) {
  char num[48];const char *gap=strchr(s,' ');
  if(gap&&gap-s<(int)sizeof(num)&&((*s>='0'&&*s<='9')||(*s=='-'&&s[1]>='0'&&s[1]<='9'))) {
    memcpy(num,s,(size_t)(gap-s));num[gap-s]=0;
    while(*gap==' ')gap++;
    ob_fig(x,y,w,size,cls,num,gap,unit_size);
  } else ob_fig(x,y,w,size,cls,s,"",unit_size);
}
static void ob_panel(int x,int y,int w,int h,const char *extra) {
  add("<div class=\"box glass %s\" style=\"left:%dpx;top:%dpx;width:%dpx;height:%dpx\"></div>",extra,x,y,w,h);
}
static void ob_hit(int x,int y,int w,int h,const char *id) {
  if(!id)return;
  add("<a id=\"%s\" href=\"act:%s\" class=\"box orbit-hit\" style=\"left:%dpx;top:%dpx;width:%dpx;height:%dpx\"></a>",id,id,x,y,w,h);
}
static void ob_round(int x,int y,int w,int h,int r,const char *color) {
  add("<div class=\"box\" style=\"left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:%dpx;background:%s\"></div>",x,y,w,h,r,color);
}
static void ob_bars(int x,int y,int step,int lit,const char *color) {
  for(int i=0;i<4;i++)ob_round(x+i*(step+2),y-(i+1)*step,step,(i+1)*step,2,i<lit?color:"#434d64");
}
static int ob_quality(long long v,int sinr) {
  if(v==NO_FIGURE)return 0;
  return sinr?(v>=20?4:v>=12?3:v>=5?2:1):(v>=-85?4:v>=-95?3:v>=-108?2:1);
}
static const char *ob_proxy(void) {
  if(!data.backend.has)return "--";
  if(data.backend.conflict)return L("Conflict","代理冲突");
  switch(data.backend.active) {
  case BK_CLASH:return "Clash";
  case BK_WG:return "WireGuard";
  case BK_TS:return "Tailscale";
  default:return L("Direct","直连");
  }
}
static void ob_title(const char *title,const char *detail,const char *id) {
  ob_text(15,32,190,21,"title",title);
  if(detail) {
    int w=html_view_text_width_px(detail,13)+28;
    if(w>120)w=120;
    add("<div class=\"box pill\" style=\"left:%dpx;top:33px;width:%dpx;height:27px\"></div>",310-w,w);
    ob_text(310-w+4,37,w-8,13,"center medium",detail);
    ob_hit(310-w-6,22,w+14,48,id);
  }
}
static void ob_row(int y,int height,const char *title,const char *detail,const char *id,const char *color) {
  ob_panel(10,y,300,height,"");
  ob_round(22,y+height/2-10,4,20,2,color);
  ob_text(36,y+(height-44)/2,249,16,"head",title);
  ob_text(36,y+(height-44)/2+23,249,13,"soft",detail);
  if(id)ob_text(285,y+height/2-16,20,23,"soft","›");
  ob_hit(10,y,300,height,id);
}
/* A reading: small label over a large figure (or a word, if the reading is not a
 * number). Label baseline y+29, figure baseline y+58. */
static void ob_metric(int y,int h,const char *label,const char *value,const char *color,const char *id,int figure) {
  ob_panel(10,y,300,h,"");
  ob_round(22,y+h/2-10,4,20,2,color);
  ob_text(36,y+16,240,13,"soft",label);
  if(figure&&((*value>='0'&&*value<='9')||(*value=='-'&&value[1]>='0'&&value[1]<='9')))ob_fig_text(35,y+36,245,24,"",value,13);
  else ob_text(36,y+40,245,16,"medium",value);
  if(id)ob_text(285,y+h/2-16,20,23,"soft","›");
  ob_hit(10,y,300,h,id);
}
static void ob_pager(void) {
  if(orbit_sheet) {
    ob_text(12,445,296,16,"center head",L("‹   Back","‹   返回"));ob_hit(0,432,320,48,"ob-back");return;
  }
  ob_text(20,440,25,26,"soft","‹");ob_text(274,440,25,26,"right soft","›");
  for(int i=0;i<5;i++)ob_round(115+i*19+(i==orbit_tab?0:5),454,i==orbit_tab?16:6,6,3,i==orbit_tab?"#ffffff":"#64718b");
  ob_hit(0,432,90,48,"ob-prev");ob_hit(90,432,140,48,"ob-menu");ob_hit(230,432,90,48,"ob-next");
}
static void ob_rate(int k,long long value,int y) {
  char num[40]="--";
  const char *unit="";
  if((data.live.flags&32)&&value>=0){
    if(value>=8000000){snprintf(num,sizeof(num),"%.2f",(double)value/8000000);unit="GB/s";}
    else if(value>=8000){snprintf(num,sizeof(num),"%.1f",(double)value/8000);unit="MB/s";}
    else {snprintf(num,sizeof(num),"%.1f",(double)value/8);unit="KB/s";}
  } else if(value>=1000000){snprintf(num,sizeof(num),"%.2f",(double)value/1000000);unit="Gbps";}
  else if(value>=1000){snprintf(num,sizeof(num),value>=100000?"%.0f":"%.1f",(double)value/1000);unit="Mbps";}
  else if(value>=0){snprintf(num,sizeof(num),"%lld",value);unit="Kbps";}
  int size=html_view_text_width_px(num,31)+html_view_text_width_px(unit,12)>132?26:31;
  ob_fig(k?160:22,y,138,size,k?"right":"",num,unit,12);
}
static void ob_volume(char *s,size_t n,long long val) {
  if(val<0)snprintf(s,n,"--");
  else if(val>=100000000000LL)snprintf(s,n,"%.1f GB",(double)val/1e9);
  else if(val>=1000000000LL)snprintf(s,n,"%.2f GB",(double)val/1e9);
  else if(val>=1000000)snprintf(s,n,"%.1f MB",(double)val/1e6);
  else if(val>=1000)snprintf(s,n,"%.0f KB",(double)val/1e3);
  else snprintf(s,n,"%lld B",val);
}
static void orbit_drag(int dx,int max_dy);
static double ob_percent(void) {
  const struct orbit_live *v=&data.live;
  return v->budget_gb>0&&v->cycle>=0?v->cycle/(v->budget_gb*1e7):-1;
}
#include "orbit_service.h"
/* One pair of compact rates for all five pages. K/M/G follow the user's
 * bits or bytes choice. Display a separate badge for SMS, never its text. */
static void ob_small_rate(char *s,size_t n,long long value) {
  if(value<0){strcpy(s,"--");return;}
  double rate=(double)value/(data.live.flags&32?8:1);
  int scale=0;while(rate>=999.5&&scale<2){rate*=.001;scale++;}
  snprintf(s,n,scale&&rate<10?"%.1f%c":"%.0f%c",rate,"KMG"[scale]);
}
static void ob_bar(void) {
  const struct toolbox_info *h=&data.toolbox;char s[48];
  int match=ob_matched();
  ob_text(12,5,72,14,"head",data.live.clock[0]?data.live.clock:"--:--");
  if(!stale()&&data.live.unread>0){
    if(data.live.unread>99)strcpy(s,"99+");else snprintf(s,sizeof(s),"%lld",data.live.unread);
    ob_round(59,7,25,17,8,"#714112");ob_text(59,7,25,11,"amber center head",s);ob_hit(48,0,40,28,"ob-sms");
  }
  ob_round(89,4,101,22,11,"#101d33");
  if(stale())ob_text(89,6,101,12,"amber head center",L("Stale data","数据已过期"));
  else {
    ob_small_rate(s,sizeof(s),match?data.live.down:-1);ob_text(105,6,36,12,"ice head",s);
    ob_small_rate(s,sizeof(s),match?data.live.up:-1);ob_text(153,6,36,12,"gold head",s);
  }
  ob_text(191,5,28,13,"right head",ob_cell_bad()?"!":ob_rat());
  ob_bars(223,21,3,h->has&&h->sim!=0&&!stale()?ob_quality(h->rsrp,0):0,ob_cell_bad()?"#ffba72":"#f6f8ff");
  if(data.battery>=0)snprintf(s,sizeof(s),"%d%%",data.battery);else strcpy(s,"--%");
  ob_text(241,5,39,13,"right head",s);
  ob_round(284,9,23,12,4,"#b8c6e6");ob_round(285,10,21,10,3,"#080f24");ob_round(308,12,2,6,1,"#b8c6e6");
  if(data.battery>0&&data.battery<=100)ob_round(287,12,(data.battery*17+99)/100,6,2,data.charging?"#71edb3":data.battery<=20?"#ff916c":"#ffffff");
}
#include "orbit_share.h"
#include "orbit_lock.h"
#include "orbit_glance.h"
/* A status pill, right-aligned at x 306: a tinted dot and a short word. */
static void ob_pill(int y,const char *tone,const char *dot,const char *text) {
  int w=html_view_text_width_px(text,13)+31;
  if(w>150)w=150;
  add("<div class=\"box pill\" style=\"left:%dpx;top:%dpx;width:%dpx;height:26px\"></div>",306-w,y,w);
  ob_round(306-w+11,y+10,6,6,3,dot);
  ob_text(306-w+21,y+4,w-23,13,tone,text);
}
static void ob_home(void) {
  const struct toolbox_info *h=&data.toolbox;
  const struct uplink_info *u=&data.uplink;
  const struct orbit_live *v=&data.live;
  int relay=orbit_relay(),sim=h->has&&h->sim!=0,login=relay&&u->state=='g';
  int fallback=v->has&&!relay&&v->fallback>=0;
  char line[168],sub[80],vol[48];
  /* A clear view of the globe on the right, text in the negative space on the left.
   * Baselines: radio 69, carrier 95, figures 116. */
  const char *radio=relay?"Wi-Fi":!sim?"--":ob_value(h->radio);
  if(!strncmp(radio,"5G ",3)||!strncmp(radio,"5G-",3))ob_fig(20,30,180,44,"display","5G",radio+3,17);
  else ob_fig(20,30,180,html_view_text_width_px(radio,44)>176?28:44,"display",radio,"",17);
  const char *state=login?L("Web login","等待认证"):relay?L("Wi-Fi relay","无线中继"):fallback?L("Back on mobile","已回退蜂窝"):!h->has?L("Updating","正在更新"):!sim?L("No SIM","未插 SIM 卡"):u->has&&u->enabled&&u->state!='o'?uplink_state_text(u->state):L("Mobile","蜂窝网络");
  int warn=login||fallback||(!relay&&(!sim||u->enabled));
  if(!relay&&ob_cell_bad()){state=ob_service();warn=1;}
  if(!warn&&!relay&&h->has&&sim) {
    int q=ob_quality(h->rsrp,0);
    state=q==4?L("Excellent","信号优秀"):q==3?L("Good","信号良好"):q==2?L("Fair","信号一般"):q?L("Weak","信号较弱"):L("No reading","暂无读数");
    warn=q<3;
  }
  ob_pill(40,warn?"amber head":"mint head",warn?"#ffd188":"#73efac",state);
  if(relay)snprintf(line,sizeof(line),"%s",orbit_privacy?L("Hidden network","已隐藏名称"):ob_value(u->ssid));
  else snprintf(line,sizeof(line),"%s%s%s",sim?ob_value(h->carrier):"--",sim&&h->band[0]?"  ·  ":"",sim?h->band:"");
  if(relay&&u->has_signal)snprintf(sub,sizeof(sub),"%d dBm",u->signal);
  else if(!relay&&ob_cell_bad())snprintf(sub,sizeof(sub),"%s",ob_apn_label());
  else if(!relay&&sim&&h->rsrp!=NO_FIGURE&&h->sinr!=NO_FIGURE)snprintf(sub,sizeof(sub),"%lld dBm  ·  SINR %lld",h->rsrp,h->sinr);
  else if(!relay&&sim&&h->rsrp!=NO_FIGURE)snprintf(sub,sizeof(sub),"%lld dBm",h->rsrp);
  else strcpy(sub,"--");
  ob_text(22,80,180,15,"medium",line);if(!relay)ob_text(22,103,246,13,"soft",sub);
  if(relay) {
    ob_text(22,101,220,13,ob_cell_bad()?"amber medium":"soft medium",ob_service());
    ob_text(214,101,83,13,"right medium",sub);
    ob_hit(10,31,300,48,reachable(UPLINK)?"uplink":"ob-radio");
    ob_hit(10,79,300,48,"ob-sim");
  } else ob_hit(10,31,300,96,ob_cell_bad()?"ob-sim":"ob-radio");
  /* Throughput: legend (arrows drawn natively, orbit_arrows), figures on baseline 187,
   * then the plot from 201 to 243. */
  ob_panel(10,134,300,121,"");
  ob_text(37,141,110,13,"azure medium",L("Download","下载"));ob_text(160,141,138,13,"gold medium right",L("Upload","上传"));
  int match=ob_matched();
  ob_rate(0,match?v->down:-1,160);ob_rate(1,match?v->up:-1,160);
  if(!match||data.chart.n<2)ob_text(20,212,280,13,"dim center",!relay&&ob_cell_bad()?ob_service():L("Waiting for speed samples","等待当前网络的速率样本"));
  else {
    /* Include plot values in the unchanged-HTML cache key, even at a steady instantaneous rate. */
    add("<!--plot:");for(int i=0;i<data.chart.n;i++)add("%u,%u;",data.chart.down[i],data.chart.up[i]);add("-->");
  }
  ob_hit(10,134,300,121,"ob-health");
  /* Two tiles: label 282, figure 310, footnote 331 (baselines). */
  ob_panel(10,262,147,78,"");ob_panel(163,262,147,78,"");
  ob_text(22,269,130,13,"soft",L("Mobile today","今日蜂窝"));
  ob_volume(vol,sizeof(vol),v->has?v->today:-1);ob_fig_text(21,288,131,24,"",vol,13);
  ob_volume(vol,sizeof(vol),v->has?v->cycle:-1);snprintf(line,sizeof(line),L("Cycle  %s","本期  %s"),vol);
  if(ob_percent()>=0)snprintf(line,sizeof(line),L("Cycle  %.1f%%","本期已用 %.1f%%"),ob_percent());
  ob_text(22,318,129,12,ob_percent()>=80?"amber head":"dim",line);ob_hit(10,262,147,78,"ob-usage");
  ob_text(175,269,123,13,"soft",L("Wi-Fi clients","热点设备"));
  if(h->has)snprintf(line,sizeof(line),L("%llu online","%llu 台"),h->wifi_clients);else strcpy(line,"--");
  ob_fig_text(174,288,124,24,"",line,13);ob_text(175,318,124,12,"dim",ob_proxy());ob_hit(163,262,147,78,"ob-clients");
  /* Battery or system load: label 369, figure 401, footnote 421. */
  ob_panel(10,347,300,85,"");
  if(orbit_compact) {
    ob_text(22,356,130,13,"soft",L("CPU load","处理器负载"));ob_text(165,356,130,13,"soft",L("Memory","内存占用"));
    if(data.stamp)snprintf(line,sizeof(line),"%.1f",data.cpu);else strcpy(line,"--");
    ob_fig(21,377,128,26,"",line,data.stamp?"%":"",14);
    if(data.memory>=0&&data.stamp)snprintf(line,sizeof(line),"%.1f",data.memory);else strcpy(line,"--");
    ob_fig(164,377,128,26,"",line,data.memory>=0&&data.stamp?"%":"",14);
    ob_hit(10,347,300,85,reachable(OVERVIEW)?"overview":"ob-battery");
  } else {
    ob_text(22,356,160,13,"soft",data.charging==1?L("Battery  ·  Charging","电池  ·  充电中"):data.charging==2?L("Battery  ·  Full","电池  ·  已充满"):L("Battery","电池"));
    if(h->has&&h->chg_limit_on)snprintf(line,sizeof(line),L("Limit %llu%%","上限 %llu%%"),h->chg_stop);else strcpy(line,"");
    ob_text(185,356,112,13,"right azure medium",line);
    if(data.battery>=0)snprintf(line,sizeof(line),"%d",data.battery);else strcpy(line,"--");
    ob_fig(21,377,80,26,"",line,"%",14);
    /* 28 cells from x 101 to 297, standing on the figure's baseline. */
    for(int i=0;i<28;i++)ob_round(101+i*7,389,5,12,2,i*100<data.battery*28?(data.battery<=20&&!data.charging?"#ff917d":"#62eba6"):"#2d3547");
    if(data.temperature!=-999)snprintf(line,sizeof(line),"%.1f °C",data.temperature/10.0);else strcpy(line,"-- °C");
    ob_text(22,409,145,12,data.temperature>=450?"amber head":"dim",line);
    if(h->has&&h->batt_mv)snprintf(line,sizeof(line),"%.2f V",h->batt_mv/1000.);else strcpy(line,"");
    ob_text(174,409,123,12,"right dim",line);ob_hit(10,347,300,85,"ob-battery");
  }
}
/* Download and upload marks beside the legend: drawn, not the font's long arrows. */
static void orbit_arrows(void) {
  int up=html_view_text_width_px(L("Upload","上传"),13);
  orbit_arrow(28.5f,145,10,0,121,183,255);
  orbit_arrow(298.f-up-8.5f,145,10,1,255,181,103);
}
/* Count each distinct H snapshot once, not every 2 s poll of its cache. */
struct ob_place { int n,sum,qsum,lo,hi; };
static struct ob_place places[2];
static int measuring=-1;
static unsigned long long last_radio;
static int ob_radio_ok(void) {
  const struct toolbox_info *h=&data.toolbox;
  return !stale()&&h->has&&h->sim!=0&&h->rsrp>=-160&&h->rsrp<0&&h->sinr>=-40&&h->sinr<=80;
}
static void orbit_preferences(void) {
  static long long applied=-1;
  const struct orbit_live *v=&data.live;
  if(!v->has||v->revision<0||v->revision==applied||dialog||dirty)return;
  applied=v->revision;
  orbit_night=v->flags&1;orbit_compact=(v->flags>>1)&1;orbit_privacy=ob_private_local||!!(v->flags&4);
  orbit_skip_glance=(v->flags>>3)&1;orbit_classic=(v->flags>>4)&1;
  if(orbit_classic||orbit_skip_glance)orbit_glance=0;
  if(orbit_sheet==OB_SHARE)ob_close_code();
  if(orbit_classic){orbit_sheet=0;measuring=-1;}
  need_draw=1;
}
static void orbit_sample(void) {
  orbit_preferences();
  if(measuring<0||!orbit_active()||orbit_sheet!=OB_COMPARE||!ob_radio_ok())return;
  const struct toolbox_info *h=&data.toolbox;
  if(h->sampled<=last_radio)return;
  last_radio=h->sampled;
  struct ob_place *p=&places[measuring];
  if(!p->n||h->rsrp<p->lo)p->lo=(int)h->rsrp;
  if(!p->n||h->rsrp>p->hi)p->hi=(int)h->rsrp;
  p->sum+=(int)h->rsrp;p->qsum+=(int)h->sinr;
  if(++p->n==4)measuring=-1;
  need_draw=1;
}
static void ob_compare(void) {
  ob_title(L("Placement","摆位对比"),NULL,NULL);
  ob_panel(10,73,300,75,"");
  ob_text(24,83,274,15,"head",L("Tap A, wait, then move to B.","在原位点 A，完成后移到 B 再测"));
  ob_text(24,111,274,13,"soft",L("4 readings per spot · No speed test","每处 4 次采样 · 不消耗测速流量"));
  for(int i=0;i<2;i++) {
    struct ob_place p=places[i];char title[80],info[150];
    snprintf(title,sizeof(title),"%c   %s   %d / 4",'A'+i,measuring==i?L("Sampling","采集中"):p.n==4?L("Test again","点击重测"):L("Start here","开始测量"),p.n);
    if(p.n)snprintf(info,sizeof(info),L("%d dBm  ·  SINR %d  ·  Δ %d dB","%d dBm  ·  SINR %d  ·  波动 %d dB"),p.sum/p.n,p.qsum/p.n,p.hi-p.lo);
    else snprintf(info,sizeof(info),"%s",data.toolbox.sampled&&ob_radio_ok()?L("Ready","信号可用"):L("Waiting for radio data","等待蜂窝信号样本"));
    ob_row(156+88*i,80,title,info,measuring<0&&data.toolbox.sampled&&ob_radio_ok()?(i?"ob-b":"ob-a"):NULL,i?"#be9cff":"#70b2ff");
  }
  if(places[0].n==4&&places[1].n==4) {
    int d=places[0].qsum-places[1].qsum;
    int spread=places[0].hi-places[0].lo-places[1].hi+places[1].lo;
    ob_row(333,90,abs(d)<8?L("Similar SINR","两处信噪比接近"):d>0?L("Better SINR at A","A 处信噪比更高"):L("Better SINR at B","B 处信噪比更高"),!spread?L("Same signal range","信号波动相同"):spread>0?L("B is steadier","B 处信号波动更小"):L("A is steadier","A 处信号波动更小"),NULL,"#70efbb");
  } else ob_row(333,90,L("How to compare","如何选择"),L("Higher SINR, smaller signal range","优先选信噪比高、信号波动小的位置"),NULL,"#70efbb");
}
#include "orbit_network.h"
static void ob_clients(void) {
  const struct toolbox_info *h=&data.toolbox;char title[88],sub[96];
  ob_title(L("Devices","热点设备"),reachable(WIFI_PAGE)?L("Manage  ›","管理设备  ›"):NULL,"wifi");
  if(h->has)snprintf(title,sizeof(title),L("%llu connected","%llu 台设备在线"),h->wifi_clients);else strcpy(title,"--");
  ob_row(73,80,title,orbit_privacy?L("SSID hidden","已隐藏热点名称"):ob_value(h->wifi_ssid),reachable(WIFI_PAGE)?"wifi":NULL,"#6daaff");
  int share=reachable(WIFI_PAGE)&&!orbit_privacy;
  if(share) {
    ob_shortcut(10,161,L("Join 2.4 GHz","2.4G 扫码"),"ob-2g","#6de5b5");
    ob_shortcut(163,161,L("Join 5 GHz","5G 扫码"),"ob-5g","#b69aff");
  }
  for(int i=0;i<3&&i<data.nwsta;i++) {
    const struct wifi_sta *w=data.wsta+i;
    snprintf(title,sizeof(title),L("Device %d","设备 %d"),i+1);
    snprintf(sub,sizeof(sub),L("%s GHz  ·  %lld dBm  ·  %llu min","%s GHz  ·  %lld dBm  ·  %llu 分钟"),w->band==5?"5":"2.4",w->signal,w->secs/60);
    if(w->down>=0&&w->up>=0&&!stale())snprintf(sub,sizeof(sub),"%s GHz  ·  ↓ %lld  ↑ %lld Kbps",w->band==5?"5":"2.4",w->down,w->up);
    ob_row(221+i*52,47,orbit_privacy||!w->name[0]?title:w->name,sub,NULL,w->band==5?"#b59aff":"#79deb3");
  }
  if(!share)ob_text(12,175,296,14,"soft center",L("QR hidden by privacy or menu","隐私或菜单设置已隐藏入网码"));
  ob_shortcut(10,379,L("Read SMS","短信收发"),"ob-sms",data.live.unread>0?"#ffd188":"#78afff");
  ob_shortcut(163,379,L("Usage & caps","排行与限速"),"ob-plus","#71e3b4");
  if(!data.nwsta)ob_text(14,274,292,15,"soft center",h->has&&!h->wifi_clients?L("No Wi-Fi devices","还没有设备连接热点"):L("Device list unavailable","暂无设备明细"));
}
static void ob_routes(void) {
  ob_title(L("Connections","连接管理"),reachable(DIAG)?L("Diagnostics  ›","代理诊断  ›"):NULL,"diag");
  int pages[]={UPLINK,PROXY,CLASH,TAILSCALE,WG};
  const char *labels[]={L("Uplink","上网方式"),L("Traffic proxy","流量代理"),"Clash","Tailscale","WireGuard"};
  const char *ids[]={"uplink","proxy","clash","tailscale","wireguard"};
  const char *values[]={orbit_relay()?(orbit_privacy?L("Wi-Fi relay","无线中继"):uplink_summary()):data.live.source=='c'?L("Mobile","蜂窝网络"):"--",ob_proxy(),data.clash.has?clash_summary():"--",data.tailscale.has?ts_summary():"--",data.has?summary():"--"};
  int n=0;
  for(int i=0;i<5;i++)if(reachable(pages[i])) {
    ob_row(73+n*72,66,labels[i],values[i],ids[i],i==1?"#c29aff":i==3?"#72e2b7":"#72afff");n++;
  }
  if(!n)ob_text(15,212,290,15,"soft center",L("Enable shortcuts in OpenUI","请在网页端启用连接管理入口"));
}
#include "orbit_control.h"
static void ob_details(void) {
  const struct toolbox_info *h=&data.toolbox;
  const struct orbit_live *v=&data.live;
  char s[112],vol[48];
  if(orbit_sheet==OB_SIM)ob_sim_page();
  else if(orbit_sheet==OB_THERMAL) {
    ob_title(L("Thermals","散热监测"),L("Battery  ›","电池状态  ›"),"ob-battery");
    const char *labels[]={L("CPU · peak","处理器 · 最高"),L("Modem · peak","基带 · 最高"),L("Board · peak","主板 · 最高"),L("Battery","电池")};
    for(int i=0;i<4;i++) {
      long long temp=v->thermal[i];int ok=v->has&&!stale()&&temp>0&&temp<=1300;
      if(ok)snprintf(s,sizeof(s),"%.1f °C",temp/10.);else strcpy(s,"--");
      ob_metric(73+i*80,73,labels[i],s,ok&&temp>=(i==3?450:700)?"#ffc783":"#74baff",NULL,1);
    }
    ob_text(10,402,300,13,"center soft",L("Cooling managed by firmware","散热由系统自动管理"));
  } else if(orbit_sheet==OB_WEEK) {
    ob_title(L("Last 7 days","近七日蜂窝用量"),L("Cycle  ›","本期用量  ›"),"ob-usage");
    long long peak=1;for(int i=0;i<7;i++)if(v->week[i]>peak)peak=v->week[i];
    ob_panel(10,75,300,320,"");
    for(int i=0;i<7;i++) {
      int y=94+i*43;long long day=v->week[i];
      if(i==6)strcpy(s,L("Today","今天"));else snprintf(s,sizeof(s),L("−%dd","%d 天前"),6-i);
      ob_text(21,y,57,13,"soft",s);ob_round(83,y+6,114,8,4,"#2d3547");
      if(day>0)ob_round(83,y+6,5+(int)(109.*day/peak),8,4,i==6?"#70dfad":"#74baff");
      ob_volume(vol,sizeof(vol),day);ob_text(198,y,98,13,"right medium",vol);
    }
    ob_text(5,404,310,12,"center dim",L("Last daily reading · UTC","每日最后一次记录 · UTC"));
  } else if(orbit_sheet==OB_USAGE) {
    ob_title(L("Mobile data","蜂窝流量"),L("7 days  ›","近七日  ›"),"ob-week");
    ob_volume(vol,sizeof(vol),v->has?v->today:-1);ob_metric(73,78,L("Today","今日用量"),vol,"#76afff",NULL,1);
    ob_volume(vol,sizeof(vol),v->has?v->cycle:-1);ob_metric(159,78,L("Current cycle","本期用量"),vol,"#bc95ff",NULL,1);
    if(v->has&&v->fallback>=0) {
      ob_volume(vol,sizeof(vol),v->extra);
      snprintf(s,sizeof(s),L("%s  ·  %lld min","%s  ·  %lld 分钟"),vol,v->fallback/60);
    } else snprintf(s,sizeof(s),"%s",L("None recorded","未记录到本次回退"));
    ob_metric(245,78,L("Since relay fallback","中继回退后"),s,"#ffc783",reachable(UPLINK)?"uplink":NULL,1);
    double pct=ob_percent();
    if(pct>=0) {
      /* The allowance: how far through it, on a bar that turns amber at 80%. */
      const char *tone=pct>=80?"#ffd188":"#73efac";
      ob_panel(10,331,300,64,"");
      snprintf(s,sizeof(s),L("Allowance  %lld GB","套餐  %lld GB"),v->budget_gb);ob_text(22,340,150,13,"soft",s);
      snprintf(s,sizeof(s),L("%.1f%% used","已用 %.1f%%"),pct);ob_text(160,340,138,13,pct>=80?"right amber head":"right mint head",s);
      ob_round(22,368,276,6,3,"#2d3547");
      int fill=(int)(276*(pct>100?100:pct)/100+.5);
      if(fill>=6)ob_round(22,368,fill,6,3,tone);
    }
    ob_text(15,pct>=0?405:337,290,12,"center dim",L("Mobile data only, not Wi-Fi relay","仅统计蜂窝流量，不含无线中继"));
  } else if(orbit_sheet==OB_BATTERY) {
    ob_title(L("Battery","电池状态"),reachable(POWER_PAGE)?L("Limits  ›","充电保护  ›"):NULL,"power");
    if(data.temperature!=-999)snprintf(s,sizeof(s),"%.1f °C",data.temperature/10.);else strcpy(s,"--");
    ob_metric(73,78,L("Temperature · sensors","电池温度 · 散热监测"),s,data.temperature>=450?"#ff966b":"#70dfad","ob-thermal",1);
    if(h->has&&h->batt_mv)snprintf(s,sizeof(s),"%.2f V  ·  %lld mA",h->batt_mv/1000.,h->batt_ma);else strcpy(s,"--");
    ob_metric(159,78,L("Voltage  ·  current","电压  ·  电流"),s,"#74baff",NULL,1);
    ob_metric(245,78,L("Reported health","系统报告的电池状况"),ob_value(h->batt_health),"#ba9aff",NULL,1);
    if(h->has&&h->chg_limit_on)snprintf(s,sizeof(s),"%llu%%  →  %llu%%",h->chg_start,h->chg_stop);else strcpy(s,L("Off","未开启"));
    ob_metric(331,78,L("Resume  →  stop charging","恢复充电  →  停止充电"),s,"#ffd188",reachable(POWER_PAGE)?"power":NULL,0);
  } else {
    ob_title(L("Network check","网络健康检查"),reachable(DIAG)?L("Run tests  ›","代理诊断  ›"):NULL,"diag");
    ob_row(73,76,L("Cellular · SIM / APN","蜂窝服务 · SIM / APN"),ob_service(),"ob-sim","#77baff");
    ob_row(157,76,L("Wi-Fi relay","无线中继"),data.uplink.has?uplink_state_text(data.uplink.state):"--",reachable(UPLINK)?"uplink":NULL,"#ab8aff");
    ob_row(241,76,L("Hotspot","热点广播"),!h->has?"--":h->wifi_2g_on&&h->wifi_5g_on?"2.4 GHz  +  5 GHz":h->wifi_2g_on?"2.4 GHz":h->wifi_5g_on?"5 GHz":L("Off","已关闭"),reachable(WIFI_PAGE)?"wifi":NULL,"#6adbb8");
    ob_row(325,76,L("Traffic proxy","流量代理"),ob_proxy(),reachable(PROXY)?"proxy":NULL,"#b698ff");
    ob_text(10,408,300,12,"center soft",L("Local status, not an internet test","仅显示本地状态，未测试外网连通性"));
  }
}
static void orbit_render(void) {
  /* Distinguish wallpaper-only changes for render_changed(). */
  ob_icon_count=0;
  add("<!--night:%d wall:%u motion:%d-->",orbit_night,ob_wall_rev,data.live.flags&64);
  if(orbit_glance){ob_glance();return;}
  ob_bar();
  if(orbit_sheet==OB_SHARE){add("<!--share--><!--%lld-->",ob_code.until);ob_share();}
  else if(orbit_sheet==OB_LOOK)ob_settings();
  else if(orbit_sheet==OB_COMPARE)ob_compare();
  else if(orbit_sheet)ob_details();
  else switch(orbit_tab) {
    case OB_HOME:ob_home();break;
    case OB_RADIO:ob_radio();break;
    case OB_CLIENTS:ob_clients();break;
    case OB_ROUTES:ob_routes();break;
    case OB_CONTROL:ob_control();break;
  }
  ob_pager();
}
static void orbit_turn(int step) {
  if(!orbit_active()||orbit_sheet)return;
  orbit_tab=(orbit_tab+OB_COUNT+step)%OB_COUNT;need_draw=1;
}
static void orbit_drag(int dx,int max_dy) {
  /* A vertical excursion disqualifies the entire contact, even if it ends level. */
  if(abs(dx)>=54&&max_dy<=48&&max_dy*2<abs(dx))orbit_turn(dx<0?1:-1);
}
static void orbit_action(const char *id) {
  if(!strcmp(id,"ob-home")){orbit_classic=0;orbit_tab=OB_HOME;orbit_sheet=0;}
  else if(!strcmp(id,"ob-menu")){orbit_classic=1;orbit_sheet=0;}
  else if(!strcmp(id,"ob-back")){ob_close_code();orbit_sheet=0;measuring=-1;}
  else if(!strcmp(id,"ob-2g"))ob_open_code(0);
  else if(!strcmp(id,"ob-5g"))ob_open_code(1);
  else if(!strcmp(id,"ob-sms"))ob_open_code(2);
  else if(!strcmp(id,"ob-plus"))ob_open_code(3);
  else if(!strcmp(id,"ob-apn"))ob_open_code(4);
  else if(!strcmp(id,"ob-sim")||!strcmp(id,"ob-cell-info"))orbit_sheet=OB_SIM;
  else if(!strcmp(id,"ob-next"))orbit_turn(1);
  else if(!strcmp(id,"ob-prev"))orbit_turn(-1);
  else if(!strcmp(id,"ob-radio"))orbit_tab=OB_RADIO;
  else if(!strcmp(id,"ob-clients"))orbit_tab=OB_CLIENTS;
  else if(!strcmp(id,"ob-usage"))orbit_sheet=OB_USAGE;
  else if(!strcmp(id,"ob-health"))orbit_sheet=OB_HEALTH;
  else if(!strcmp(id,"ob-week"))orbit_sheet=OB_WEEK;
  else if(!strcmp(id,"ob-thermal"))orbit_sheet=OB_THERMAL;
  else if(!strcmp(id,"ob-battery"))orbit_sheet=OB_BATTERY;
  else if(!strcmp(id,"ob-look"))orbit_sheet=OB_LOOK;
  else if(!strcmp(id,"ob-night")||!strcmp(id,"ob-cpu")||!strcmp(id,"ob-wake")||
          !strcmp(id,"ob-units")||!strcmp(id,"ob-motion"))ob_save_option(id+3);
  else if(!strcmp(id,"ob-hide")&&!(data.live.flags&4)){ob_private_local^=1;orbit_privacy=ob_private_local;}
  else if(!strcmp(id,"ob-compare"))orbit_sheet=OB_COMPARE;
  else if(orbit_sheet==OB_COMPARE&&measuring<0&&ob_radio_ok()&&(!strcmp(id,"ob-a")||!strcmp(id,"ob-b"))) {
    measuring=id[3]=='b';places[measuring]=(struct ob_place){0};last_radio=data.toolbox.sampled;
  }
}
