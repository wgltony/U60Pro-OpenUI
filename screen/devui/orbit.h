/* SPDX-License-Identifier: GPL-3.0-or-later
 * Earth: read-first dashboards over the existing feature navigation.
 * No credential or device-supplied string is ever used as a link target. */
static int send_job(const char *, int, unsigned long long);
enum { OB_HOME, OB_DIAL, OB_RADIO, OB_CLIENTS, OB_ROUTES, OB_CONTROL, OB_COUNT };
/* The 48 px strip is divided without rounding gaps between touch targets. */
static int ob_tab_left(int tab) { return W*tab/OB_COUNT; }
static int ob_tab_x(int tab) { return (ob_tab_left(tab)+ob_tab_left(tab+1))/2; }
static const char *const ob_tabs[OB_COUNT]={"ob-tab-home","ob-tab-dial","ob-tab-radio","ob-tab-devices","ob-tab-routes","ob-tab-control"};
enum { OB_MAIN, OB_LOOK, OB_COMPARE, OB_USAGE, OB_HEALTH, OB_BATTERY, OB_THERMAL, OB_WEEK, OB_SIM, OB_SHARE, OB_SPEED, OB_SCENES, OB_SMS_PEEK, OB_STYLE, OB_DESK, OB_HOTSPOT };
static int ob_private_local;
static int orbit_tab, orbit_sheet, orbit_classic, orbit_night, orbit_compact, orbit_privacy;
static int orbit_glance, orbit_skip_glance;
static int ob_bar_sms_x, ob_bar_show_rates;
#include "orbit_style.h"
#include "orbit_chart.h"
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
/* Unified 3GPP-friendly signal thresholds shared with Web dashboard. */
static int ob_quality(long long v,int sinr) {
  if(v==NO_FIGURE)return 0;
  return sinr?(v>=20?4:v>=12?3:v>=5?2:1):(v>=-85?4:v>=-95?3:v>=-105?2:v>=-115?1:0);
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
    if(w>124)w=124;
    add("<div class=\"box pill\" style=\"left:%dpx;top:33px;width:%dpx;height:27px\"></div>",310-w,w);
    ob_text(310-w+4,37,w-8,13,"center medium",detail);
    ob_hit(310-w-6,22,w+14,48,id);
  }
}
static void ob_row(int y,int height,const char *title,const char *detail,const char *id,const char *color) {
  ob_panel(10,y,300,height,"");
  ob_round(22,y+height/2-10,4,20,2,color);
  ob_text(36,y+(height-44)/2,249,16,"head",title);
  ob_text(36,y+(height-44)/2+23,249,13,"soft fine",detail);
  if(id)ob_text(285,y+height/2-16,20,23,"soft","›");
  ob_hit(10,y,300,height,id);
}
/* A reading: small label over a large figure (or a word, if the reading is not a
 * number). Label baseline y+29, figure baseline y+58. */
static void ob_metric(int y,int h,const char *label,const char *value,const char *color,const char *id,int figure) {
  ob_panel(10,y,300,h,"");
  ob_round(22,y+h/2-10,4,20,2,color);
  ob_text(36,y+16,240,13,"soft fine",label);
  if(figure&&((*value>='0'&&*value<='9')||(*value=='-'&&value[1]>='0'&&value[1]<='9')))ob_fig_text(35,y+36,245,24,"",value,13);
  else ob_text(36,y+40,245,16,"medium",value);
  if(id)ob_text(285,y+h/2-16,20,23,"soft","›");
  ob_hit(10,y,300,h,id);
}
static void ob_pager(void) {
  if(orbit_sheet) {
    /* Frosted capsule keeps "Back" high-contrast over the bright Earth limb. */
    ob_panel(96,438,128,34,"quiet");
    ob_text(98,444,124,15,"center head",L("‹ Back","‹ 返回"));
    ob_hit(0,432,320,48,"ob-back");return;
  }
  const char *names[OB_COUNT]={L("Home","首页"),L("Speed","网速"),L("Cell","蜂窝"),L("Clients","设备"),L("Links","连接"),L("Tools","控制")};
  ob_round(0,435,W,45,0,"#050e1c");ob_round(0,435,W,1,0,"#20344d");
  for(int i=0;i<OB_COUNT;i++) {
    int x=ob_tab_left(i),w=ob_tab_left(i+1)-x;
    if(i==orbit_tab) {
      ob_round(x+2,437,w-4,41,10,ob_palette()->shade);
      ob_round(ob_tab_x(i)-11,435,22,2,1,ob_palette()->accent);
    }
    ob_text(x,459,w,11,i==orbit_tab?"center ice head":"center dim medium",names[i]);
    ob_hit(x,432,w,48,ob_tabs[i]);
  }
}
static const char *ob_rate_parts(long long value,char *num,size_t n) {
  const char *unit="";
  if(value<0)snprintf(num,n,"--");
  else if(data.live.flags&32){
    if(value>=8000000){snprintf(num,n,"%.2f",(double)value/8000000);unit="GB/s";}
    else if(value>=8000){snprintf(num,n,"%.1f",(double)value/8000);unit="MB/s";}
    else {snprintf(num,n,"%.1f",(double)value/8);unit="KB/s";}
  } else if(value>=1000000){snprintf(num,n,"%.2f",(double)value/1000000);unit="Gbps";}
  else if(value>=1000){snprintf(num,n,value>=100000?"%.0f":"%.1f",(double)value/1000);unit="Mbps";}
  else {snprintf(num,n,"%lld",value);unit="Kbps";}
  return unit;
}
static void ob_rate(int k,long long value,int y) {
  char num[40];
  const char *unit=ob_rate_parts(value,num,sizeof(num));
  int size=html_view_text_width_px(num,31)+html_view_text_width_px(unit,12)>132?26:31;
  ob_fig(k?160:22,y,138,size,k?"lilac right":"",num,unit,12);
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
/* One pair of compact rates for non-home pages and client rows. K/M/G follow bits/bytes. */
static void ob_small_rate(char *s,size_t n,long long value) {
  if(value<0){strcpy(s,"--");return;}
  double rate=(double)value/(data.live.flags&32?8:1);
  int scale=0;while(rate>=999.5&&scale<2){rate*=.001;scale++;}
  snprintf(s,n,scale&&rate<10?"%.1f%c":"%.0f%c",rate,"KMG"[scale]);
}
static void ob_bar(void) {
  const struct toolbox_info *h=&data.toolbox;char s[48];
  int match=ob_matched();
  int hide_rates=!stale()&&!orbit_sheet&&(orbit_tab==OB_HOME||orbit_tab==OB_DIAL);
  ob_bar_sms_x=0;
  ob_bar_show_rates=!hide_rates&&!stale();
  ob_text(12,5,72,14,"head",data.live.clock[0]?data.live.clock:"--:--");
  if(!stale()&&data.live.unread>0){
    if(data.live.unread>99)strcpy(s,"99+");else snprintf(s,sizeof(s),"%lld",data.live.unread);
    int bx=hide_rates?60:55;
    int bw=data.live.unread>9?44:37;
    ob_bar_sms_x=bx+10;
    ob_round(bx,6,bw,18,9,"#6a3c12");
    ob_text(bx+15,7,bw-18,11,"amber center head",s);
    ob_hit(bx-6,0,bw+12,28,"ob-sms-bar");
  }
  if(!hide_rates) {
    ob_round(99,4,96,22,11,"#101d33");
    if(stale())ob_text(99,6,96,12,"amber head center",L("Stale data","数据已过期"));
    else {
      ob_small_rate(s,sizeof(s),match?data.live.down:-1);ob_text(114,6,34,12,"ice head",s);
      ob_small_rate(s,sizeof(s),match?data.live.up:-1);ob_text(160,6,34,12,"lilac head",s);
    }
  }
  ob_text(195,6,29,12,ob_cell_bad()?"amber right head":"right head",ob_cell_bad()?(h->sim==0?L("—","无卡"):"!"):ob_rat());
  ob_bars(225,21,3,h->has&&h->sim!=0&&!stale()?ob_quality(h->rsrp,0):0,ob_cell_bad()?"#ffba72":"#f6f8ff");
  if(data.battery>=0)snprintf(s,sizeof(s),"%d%%",data.battery);else strcpy(s,"--%");
  ob_text(242,5,39,13,"right head",s);
  ob_round(284,9,23,12,4,"#b8c6e6");ob_round(285,10,21,10,3,"#080f24");ob_round(308,12,2,6,1,"#b8c6e6");
  if(data.battery>0&&data.battery<=100)ob_round(287,12,(data.battery*17+99)/100,6,2,data.charging?"#71edb3":data.battery<=20?"#ff916c":"#ffffff");
}
#include "orbit_icons.h"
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
  /* A clear view of the globe on the right, text in the negative space on the left. */
  const char *radio=relay?"Wi-Fi":!sim?"--":ob_value(h->radio);
  if(!strncmp(radio,"5G ",3)||!strncmp(radio,"5G-",3))ob_fig(20,30,180,44,"display","5G",radio+3,17);
  else ob_fig(20,30,180,html_view_text_width_px(radio,44)>176?28:44,"display",radio,"",17);
  const char *state=login?L("Web login","等待认证"):relay?L("Wi-Fi relay","无线中继"):fallback?L("Back on mobile","已回退蜂窝"):!h->has?L("Updating","正在更新"):!sim?L("SIM not detected","未识别 SIM 卡"):u->has&&u->enabled&&u->state!='o'?uplink_state_text(u->state):L("Mobile","蜂窝网络");
  int warn=login||fallback||(!relay&&(!sim||u->enabled));
  if(!relay&&ob_cell_bad()){state=ob_service();warn=1;}
  if(!warn&&!relay&&h->has&&sim) {
    int q=ob_quality(h->rsrp,0);
    state=q==4?L("Excellent","信号优秀"):q==3?L("Good","信号良好"):q==2?L("Fair","信号一般"):h->rsrp!=NO_FIGURE?L("Weak","信号较弱"):L("No reading","暂无读数");
    warn=q<3;
  }
  ob_pill(40,warn?"amber head":"mint head",warn?"#ffd188":"#73efac",state);
  if(relay)snprintf(line,sizeof(line),"%s",orbit_privacy?L("Hidden network","已隐藏名称"):ob_value(u->ssid));
  else snprintf(line,sizeof(line),"%s%s%s",sim?ob_value(h->carrier):"--",sim&&h->band[0]?" · ":"",sim?h->band:"");
  if(relay&&u->has_signal)snprintf(sub,sizeof(sub),"%d dBm",u->signal);
  else if(!relay&&ob_cell_bad())snprintf(sub,sizeof(sub),"%s",ob_apn_label());
  else if(!relay&&sim&&h->rsrp!=NO_FIGURE&&h->sinr!=NO_FIGURE)snprintf(sub,sizeof(sub),"%lld dBm · SINR %lld",h->rsrp,h->sinr);
  else if(!relay&&sim&&h->rsrp!=NO_FIGURE)snprintf(sub,sizeof(sub),"%lld dBm",h->rsrp);
  else strcpy(sub,"--");
  ob_text(22,80,180,15,"medium",line);if(!relay)ob_text(22,103,246,13,"soft fine",sub);
  if(relay) {
    ob_text(22,101,220,13,ob_cell_bad()?"amber medium":"soft fine",ob_service());
    ob_text(214,101,83,13,"right medium",sub);
    ob_hit(10,31,300,48,reachable(UPLINK)?"uplink":"ob-radio");
    ob_hit(10,79,300,48,"ob-sim");
  } else ob_hit(10,31,300,96,ob_cell_bad()?"ob-sim":"ob-radio");
  /* Throughput: legend (arrows drawn natively, orbit_arrows), figures, then sparkline. */
  ob_panel(10,134,300,121,"scope");
  ob_text(37,141,110,13,"ice medium",L("Download","下载"));ob_text(160,141,138,13,"lilac medium right",L("Upload","上传"));
  int match=ob_matched();
  ob_rate(0,match?v->down:-1,160);ob_rate(1,match?v->up:-1,160);
  if(!match||data.chart.n<2)ob_text(20,212,280,13,"dim fine center",!relay&&ob_cell_bad()?ob_service():L("Waiting for speed samples","等待当前网络的速率样本"));
  else {
    add("<!--plot:");for(int i=0;i<data.chart.n;i++)add("%u,%u;",data.chart.down[i],data.chart.up[i]);add("-->");
  }
  ob_hit(10,134,300,121,"ob-health");
  /* Two tiles: Mobile today + allowance bar, Wi-Fi clients. */
  ob_panel(10,262,147,78,"");ob_panel(163,262,147,78,"");
  ob_text(22,269,130,13,"soft fine",L("Mobile today","今日蜂窝"));
  ob_volume(vol,sizeof(vol),v->has?v->today:-1);ob_fig_text(21,287,131,24,"",vol,13);
  double pct=ob_percent();
  ob_volume(vol,sizeof(vol),v->has?v->cycle:-1);
  if(pct>=0) {
    snprintf(line,sizeof(line),L("%s / %lldG","%s / %lldG"),vol,v->budget_gb);
    ob_text(22,314,129,11,pct>=80?"amber head":"dim fine",line);
    ob_round(22,332,123,3,2,"#2d3547");
    int fill=(int)(123*(pct>100?100:pct)/100+.5);
    if(fill>=3)ob_round(22,332,fill,3,2,pct>=80?"#ffd188":"#72baff");
  } else {
    snprintf(line,sizeof(line),L("Cycle %s","本期 %s"),vol);
    ob_text(22,318,129,12,"dim fine",line);
  }
  ob_hit(10,262,147,78,"ob-usage");
  ob_text(175,269,123,13,"soft fine",L("Wi-Fi clients","热点设备"));
  if(h->has)snprintf(line,sizeof(line),L("%llu online","%llu 台"),h->wifi_clients);else strcpy(line,"--");
  ob_fig_text(174,287,124,24,"",line,13);ob_text(175,318,124,12,"dim fine",ob_proxy());ob_hit(163,262,147,78,"ob-clients");
  /* Battery or system load. */
  ob_panel(10,347,300,85,"");
  if(orbit_compact) {
    ob_text(22,356,130,13,"soft fine",L("CPU load","处理器负载"));ob_text(165,356,130,13,"soft fine",L("Memory","内存占用"));
    if(data.stamp)snprintf(line,sizeof(line),"%.1f",data.cpu);else strcpy(line,"--");
    ob_fig(21,377,128,26,"",line,data.stamp?"%":"",14);
    if(data.memory>=0&&data.stamp)snprintf(line,sizeof(line),"%.1f",data.memory);else strcpy(line,"--");
    ob_fig(164,377,128,26,"",line,data.memory>=0&&data.stamp?"%":"",14);
    ob_hit(10,347,300,85,reachable(OVERVIEW)?"overview":"ob-battery");
  } else {
    ob_text(22,356,160,13,"soft fine",data.charging==1?L("Battery · Charging","电池 · 充电中"):data.charging==2?L("Battery · Full","电池 · 已充满"):L("Battery","电池"));
    if(h->has&&h->chg_limit_on)snprintf(line,sizeof(line),L("Limit %llu%%","上限 %llu%%"),h->chg_stop);else strcpy(line,"");
    ob_text(185,356,112,13,"right azure medium",line);
    if(data.battery>=0)snprintf(line,sizeof(line),"%d",data.battery);else strcpy(line,"--");
    ob_fig(21,377,80,26,"",line,"%",14);
    /* 28 cells from x 101 to 297, standing on the figure's baseline. */
    for(int i=0;i<28;i++)ob_round(101+i*7,389,5,12,2,i*100<data.battery*28?(data.battery<=20&&!data.charging?"#ff917d":"#62eba6"):"#2d3547");
    /* Visual stop-limit tick on the 28-segment bar when charge limit is active. */
    if(h->has&&h->chg_limit_on&&h->chg_stop>=20&&h->chg_stop<100) {
      int seg=(int)((h->chg_stop*28+50)/100);
      if(seg<1)seg=1;if(seg>27)seg=27;
      ob_round(101+seg*7-2,386,2,18,1,"#78c2ff");
    }
    if(data.temperature!=-999)snprintf(line,sizeof(line),"%.1f °C",data.temperature/10.0);else strcpy(line,"-- °C");
    ob_text(22,409,145,12,data.temperature>=450?"amber head":"dim fine",line);
    if(h->has&&h->batt_mv)snprintf(line,sizeof(line),"%.2f V",h->batt_mv/1000.);else strcpy(line,"");
    ob_text(174,409,123,12,"right dim fine",line);ob_hit(10,347,300,85,"ob-battery");
  }
}
/* Download and upload marks beside the legend: drawn, not the font's long arrows. */
static void orbit_arrows(void) {
  int up=html_view_text_width_px(L("Upload","上传"),13);
  orbit_arrow(28.5f,145,10,0,OB_RGB(ob_palette()->down));
  orbit_arrow(298.f-up-8.5f,145,10,1,OB_RGB(ob_palette()->up));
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
  if(orbit_sheet==OB_SHARE||orbit_sheet==OB_SMS_PEEK)ob_close_code();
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
  ob_text(24,111,274,13,"soft fine",L("4 readings per spot · No speed test","每处 4 次采样 · 不消耗测速流量"));
  for(int i=0;i<2;i++) {
    struct ob_place p=places[i];char title[80],info[150];
    snprintf(title,sizeof(title),"%c %s %d / 4",'A'+i,measuring==i?L("Sampling · tap to cancel","采集中 · 点此取消"):p.n==4?L("Test again","点击重测"):L("Start here","开始测量"),p.n);
    if(p.n)snprintf(info,sizeof(info),L("%d dBm · SINR %d · Δ %d dB","%d dBm · SINR %d · 波动 %d dB"),p.sum/p.n,p.qsum/p.n,p.hi-p.lo);
    else snprintf(info,sizeof(info),"%s",data.toolbox.sampled&&ob_radio_ok()?L("Ready","信号可用"):L("Waiting for radio data","等待蜂窝信号样本"));
    const char *act=measuring==i?"ob-cancel":(measuring<0&&data.toolbox.sampled&&ob_radio_ok()?(i?"ob-b":"ob-a"):NULL);
    ob_row(156+88*i,80,title,info,act,measuring==i?"#ffd188":i?"#be9cff":"#70b2ff");
  }
  if(places[0].n==4&&places[1].n==4) {
    int d=places[0].qsum-places[1].qsum;
    int r=places[0].sum-places[1].sum;
    int spread=places[0].hi-places[0].lo-places[1].hi+places[1].lo;
    const char *headline=abs(d)>=8?(d>0?L("Better SINR at A","A 处信噪比更高"):L("Better SINR at B","B 处信噪比更高"))
      :abs(r)>=12?(r>0?L("Stronger RSRP at A","A 处信号更强"):L("Stronger RSRP at B","B 处信号更强"))
      :L("Similar signal at A & B","两处信号表现接近");
    const char *sub=!spread?L("Same signal range","信号波动相同"):spread>0?L("B is steadier","B 处信号波动更小"):L("A is steadier","A 处信号波动更小");
    ob_row(333,90,headline,sub,NULL,"#70efbb");
  } else ob_row(333,90,L("How to compare","如何选择"),L("Higher SINR, stronger RSRP, steadier","优先选信噪比高、RSRP 强且波动小的位置"),NULL,"#70efbb");
}
#include "orbit_network.h"
#include "orbit_dial.h"
#include "orbit_desk.h"
static void ob_clients(void) {
  const struct toolbox_info *h=&data.toolbox;char title[88],sub[96],dn[16],up[16];
  ob_title(L("Devices","热点设备"),reachable(WIFI_PAGE)?L("Wi-Fi ›","热点控制 ›"):NULL,"ob-hotspot");
  if(h->has)snprintf(title,sizeof(title),L("%llu connected","%llu 台设备在线"),h->wifi_clients);else strcpy(title,"--");
  int extra=data.nwsta>3?data.nwsta-3:(h->has&&h->wifi_clients>3?(int)h->wifi_clients-3:0);
  if(extra>0&&reachable(WIFI_PAGE))snprintf(sub,sizeof(sub),L("%s · +%d more ›","%s · 还有 %d 台，点此查看 ›"),orbit_privacy?L("SSID hidden","已隐藏名称"):ob_value(h->wifi_ssid),extra);
  else snprintf(sub,sizeof(sub),"%s",orbit_privacy?L("SSID hidden","已隐藏热点名称"):ob_value(h->wifi_ssid));
  ob_row(73,80,title,sub,reachable(WIFI_PAGE)?(extra>0?"ob-wifi-list":"wifi"):NULL,"#6daaff");
  int share=reachable(WIFI_PAGE)&&!orbit_privacy;
  if(share) {
    int a=h->has&&h->wifi_2g_on,b=h->has&&h->wifi_5g_on;
    ob_shortcut(10,161,a?L("Join 2.4G QR","2.4G 扫码"):L("2.4G offline","2.4G 未广播"),a?"ob-2g":NULL,0x61edc3);
    ob_shortcut(163,161,b?L("Join 5G QR","5G 扫码"):L("5G offline","5G 未广播"),b?"ob-5g":NULL,0xc5a4ff);
  }
  for(int i=0;i<3&&i<data.nwsta;i++) {
    const struct wifi_sta *w=data.wsta+i;
    snprintf(title,sizeof(title),L("Device %d","设备 %d"),i+1);
    int y=220+i*52,valid=!stale()&&w->signal<0&&w->signal>=-127;
    int bars=!valid?0:w->signal>=-55?4:w->signal>=-65?3:w->signal>=-75?2:1;
    ob_panel(10,y,300,47,"compact");
    ob_bars(22,y+29,4,bars,bars>=3?"#66ecc5":bars==2?"#ffcf83":"#ff927c");
    ob_text(55,y+1,173,15,"head",orbit_privacy||!w->name[0]?title:w->name);
    if(valid)snprintf(sub,sizeof(sub),"%s GHz · %lld dBm",w->band==5?"5":"2.4",w->signal);
    else snprintf(sub,sizeof(sub),"%s GHz",w->band==5?"5":"2.4");
    ob_text(55,y+23,173,12,"soft fine",sub);
    if(w->down>=0&&w->up>=0&&!stale()) {
      ob_small_rate(dn,sizeof(dn),w->down);ob_small_rate(up,sizeof(up),w->up);
      snprintf(sub,sizeof(sub),"↓ %s",dn);ob_text(229,y+3,68,13,"ice head right",sub);
      snprintf(sub,sizeof(sub),"↑ %s",up);ob_text(229,y+23,68,13,"lilac head right",sub);
    } else {
      if(!stale())snprintf(sub,sizeof(sub),L("%llu min","%llu 分钟"),w->secs/60);else strcpy(sub,"--");
      ob_text(229,y+14,68,13,"soft right",sub);
    }
  }
  if(!share)ob_text(12,175,296,14,"soft center",L("QR hidden by privacy or menu","隐私或菜单设置已隐藏入网码"));
  const char *mail=(data.live.flags&128)&&!orbit_privacy?L("SMS inbox","短信速读"):L("SMS · QR","扫码收发短信");
  if(data.live.unread>0&&!orbit_privacy){snprintf(title,sizeof(title),L("SMS · %d new","短信 · %d 未读"),(int)data.live.unread);mail=title;}
  ob_shortcut(10,379,mail,"ob-sms",data.live.unread>0?0xffd188:0x78dfff);
  ob_shortcut(163,379,L("Usage · QR","扫码 · 排行"),"ob-plus",0x71e3b4);
  if(!data.nwsta)ob_text(14,274,292,15,"soft center",h->has&&!h->wifi_clients?L("No Wi-Fi devices","还没有设备连接热点"):L("Device list unavailable","暂无设备明细"));
}
static const char *ob_route_bar(int idx) {
  if(stale())return "#4c566a";
  if(idx==0)return orbit_relay()?(data.uplink.state=='g'?"#ffd188":"#73efac"):ob_cell_ok()?"#73efac":ob_cell_bad()?"#ffd188":"#4c566a";
  if(idx==1)return !data.backend.has||data.backend.active==BK_OFF?"#4c566a":data.backend.conflict?"#ff9e91":"#73efac";
  if(idx==2)return !data.clash.has||!data.clash.enabled?"#4c566a":data.clash.error[0]?"#ff9e91":data.clash.running&&data.clash.connected?"#73efac":"#ffd188";
  if(idx==3)return !data.tailscale.has||!data.tailscale.enabled?"#4c566a":data.tailscale.error?"#ff9e91":!strcmp(data.tailscale.state,"Running")?"#73efac":"#ffd188";
  return !data.has||!data.enabled?"#4c566a":data.error?"#ff9e91":data.connected?"#73efac":"#ffd188";
}
static void ob_routes(void) {
  ob_title(L("Connections","连接管理"),reachable(DIAG)?L("Diagnostics ›","代理诊断 ›"):NULL,"diag");
  int pages[]={UPLINK,PROXY,CLASH,TAILSCALE,WG};
  const char *labels[]={L("Uplink","上网方式"),L("Traffic proxy","流量代理"),"Clash","Tailscale","WireGuard"};
  const char *ids[]={"uplink","proxy","clash","tailscale","wireguard"};
  const char *values[]={orbit_relay()?(orbit_privacy?L("Wi-Fi relay","无线中继"):uplink_summary()):data.live.source=='c'?L("Mobile","蜂窝网络"):"--",ob_proxy(),data.clash.has?clash_summary():"--",data.tailscale.has?ts_summary():"--",data.has?summary():"--"};
  int clash_bar=data.backend.has&&data.backend.active==BK_CLASH&&data.clash.has&&data.clash.enabled;
  int shield=data.live.shield[0]!=0;
  int pitch=shield?(clash_bar?51:60):(clash_bar?60:72),rh=shield&&clash_bar?48:pitch-5;
  int n=0;
  for(int i=0;i<5;i++)if(reachable(pages[i])) {
    const int glyphs[]={orbit_relay()?OI_RADIO:OI_CELL,OI_ROUTES,OI_LINK,OI_DEVICES,OI_SHIELD};
    int y=70+n*pitch,cy=y+rh/2;
    const char *tone=ob_route_bar(i);
    int off=!strcmp(tone,"#4c566a");
    ob_panel(10,y,300,rh,"compact");
    ob_round(22,cy-15,30,30,10,off?"#142133":"#0c3042");
    ob_symbol_at(37,cy,glyphs[i],off?0x95a9c3:0x74e4ff);
    ob_text(64,cy-22,202,16,"head",labels[i]);
    ob_text(64,cy+1,202,13,"soft fine",stale()?"--":values[i]);
    ob_round(271,cy-4,8,8,4,tone);
    ob_text(286,cy-16,18,23,"soft","›");
    ob_hit(10,y,300,rh,ids[i]);n++;
  }
  if(shield) {
    int y=70+n*pitch,cy=y+rh/2;
    const char *state=data.live.shield;
    int active=!stale()&&!strcmp(state,"active"), error=!stale()&&!strcmp(state,"error");
    char status[80];
    if(active&&data.live.blocked_dns>=0)
      snprintf(status,sizeof(status),L("%lld blocked · Manage","已拦截 %lld 次 · 管理"),data.live.blocked_dns);
    else snprintf(status,sizeof(status),"%s",stale()?"--":error?L("Retrying · Check settings","正在重试 · 检查设置"):!strcmp(state,"paused")?L("Paused · Resume","已暂停 · 恢复拦截"):!strcmp(state,"off")?L("Off · Settings","已关闭 · 进入设置"):L("Starting…","启动中…"));
    ob_panel(10,y,300,rh,active?"lit":"compact");
    ob_round(22,cy-15,30,30,10,active?"#0c3e42":"#142133");
    ob_symbol_at(37,cy,OI_SHIELD,active?0x69f5cb:0x9db9d4);
    ob_text(64,cy-22,202,16,"head",L("DNS shield","DNS 广告拦截"));
    ob_text(64,cy+1,208,13,error?"amber":"soft fine",status);
    ob_symbol_at(285,cy,OI_QR,active?0x69f5cb:0x9db9d4);
    ob_hit(10,y,300,rh,"ob-shield");n++;
  }
  if(clash_bar) {
    static const char *const mkeys[]={"rule","global","direct"};
    const char *mlabs[]={L("Rule","规则"),L("Global","全局"),L("Direct","直连")};
    const char *mids[]={"ob-cmode-rule","ob-cmode-global","ob-cmode-direct"};
    for(int i=0;i<3;i++) {
      int x=10+i*76, on=!strcmp(data.clash.mode,mkeys[i]);
      ob_panel(x,378,72,48,on?"lit":"compact");
      ob_text(x+2,392,68,14,on?"center head ice":"center head",mlabs[i]);
      ob_hit(x,378,72,48,blocked()?NULL:mids[i]);
    }
    ob_panel(238,378,72,48,"sky");
    ob_text(240,392,68,14,"center head ice",L("Nodes ›","节点 ›"));
    ob_hit(238,378,72,48,reachable(NODES)?"nodes":"clash");
  }
  if(!n)ob_text(15,212,290,15,"soft center",L("Enable shortcuts in OpenUI","请在网页端启用连接管理入口"));
}
#include "orbit_control.h"
static void ob_details(void) {
  const struct toolbox_info *h=&data.toolbox;
  const struct orbit_live *v=&data.live;
  char s[112],vol[48];
  if(orbit_sheet==OB_SIM)ob_sim_page();
  else if(orbit_sheet==OB_HOTSPOT) {
    ob_title(L("Hotspot","热点控制"),reachable(WIFI_PAGE)?L("Manage ›","设备管理 ›"):NULL,"wifi");
    const char *bands=!h->has?"--":h->wifi_2g_on&&h->wifi_5g_on?"2.4 GHz + 5 GHz":h->wifi_2g_on?"2.4 GHz":h->wifi_5g_on?"5 GHz":L("Not broadcasting","未广播");
    ob_row(69,72,orbit_privacy?L("Hotspot bands","热点频段"):ob_value(h->wifi_ssid),bands,reachable(WIFI_PAGE)?"wifi":NULL,"#70baff");
    int qr=reachable(WIFI_PAGE)&&!orbit_privacy;
    ob_shortcut(10,148,L("2.4 GHz QR","2.4G 入网码"),qr&&h->wifi_2g_on?"ob-2g":NULL,0x61edc3);
    ob_shortcut(163,148,L("5 GHz QR","5G 入网码"),qr&&h->wifi_5g_on?"ob-5g":NULL,0xc5a4ff);
    ob_row(209,67,L("Wi-Fi relay","无线中继"),data.uplink.has?uplink_state_text(data.uplink.state):"--",reachable(UPLINK)?"uplink":NULL,orbit_relay()?"#72e8cd":"#708399");
    int guest=data.extras.guest_on;
    ob_row(283,67,L("Guest Wi-Fi","访客热点"),guest&&qr?L("Scan to join ›","显示访客入网码 ›"):L("Manage in Scenes ›","前往场景与硬件管理 ›"),guest&&qr?"ob-guest-qr":"ob-scenes",guest?"#72e8cd":"#708399");
    ob_switch(10,357,300,58,L("NFC one-tap Wi-Fi","NFC 一碰连热点"),data.extras.nfc==1,blocked()||data.extras.nfc<0?NULL:"ob-nfc");
  }
  else if(orbit_sheet==OB_THERMAL) {
    ob_title(L("Thermals","散热监测"),L("Battery ›","电池状态 ›"),"ob-battery");
    const char *labels[]={L("CPU · peak","处理器 · 最高"),L("Modem · peak","基带 · 最高"),L("Board · peak","主板 · 最高"),L("Battery","电池")};
    for(int i=0;i<4;i++) {
      long long temp=v->thermal[i];int ok=v->has&&!stale()&&temp>0&&temp<=1300;
      if(ok)snprintf(s,sizeof(s),"%.1f °C",temp/10.);else strcpy(s,"--");
      ob_metric(73+i*80,73,labels[i],s,ok&&temp>=(i==3?450:700)?"#ffc783":"#74baff",NULL,1);
    }
    ob_text(10,402,300,13,"center soft fine",L("Cooling managed by firmware","散热由系统自动管理"));
  } else if(orbit_sheet==OB_WEEK) {
    ob_title(L("Last 7 days","近七日蜂窝用量"),L("Cycle ›","本期用量 ›"),"ob-usage");
    long long peak=1;for(int i=0;i<7;i++)if(v->week[i]>peak)peak=v->week[i];
    ob_panel(10,75,300,320,"");
    for(int row=0;row<7;row++) {
      int i=6-row; /* Newest day (Today) first for faster scanning. */
      int y=94+row*43;long long day=v->week[i];
      if(i==6)strcpy(s,L("Today","今天"));
      else if(data.stamp>1600000000&&!stale()) {
        time_t dt=(time_t)(data.stamp-(long long)(6-i)*86400);struct tm tm;
        if(gmtime_r(&dt,&tm))snprintf(s,sizeof(s),"%02d-%02d",tm.tm_mon+1,tm.tm_mday);
        else snprintf(s,sizeof(s),L("−%dd","%d 天前"),6-i);
      } else snprintf(s,sizeof(s),L("−%dd","%d 天前"),6-i);
      ob_text(21,y,56,13,i==6?"head ice":"soft fine",s);
      ob_round(82,y+6,144,8,4,"#2d3547");
      if(day>0)ob_round(82,y+6,5+(int)(139.*day/peak),8,4,i==6?"#70dfad":"#74baff");
      ob_volume(vol,sizeof(vol),day);ob_text(228,y,70,13,"right medium",vol);
    }
    ob_text(5,404,310,12,"center dim fine",L("Last daily reading · UTC bucket","每日最后一次记录 · UTC 统计日"));
  } else if(orbit_sheet==OB_USAGE) {
    ob_title(L("Mobile data","蜂窝流量"),L("7 days ›","近七日 ›"),"ob-week");
    ob_volume(vol,sizeof(vol),v->has?v->today:-1);ob_metric(73,78,L("Today","今日用量"),vol,"#76afff",NULL,1);
    ob_volume(vol,sizeof(vol),v->has?v->cycle:-1);ob_metric(159,78,L("Current cycle","本期用量"),vol,"#bc95ff",NULL,1);
    if(v->has&&v->fallback>=0) {
      ob_volume(vol,sizeof(vol),v->extra);
      snprintf(s,sizeof(s),L("%s · %lld min","%s · %lld 分钟"),vol,v->fallback/60);
    } else snprintf(s,sizeof(s),"%s",L("None recorded","未记录到本次回退"));
    ob_metric(245,78,L("Since relay fallback","中继回退后"),s,"#ffc783",reachable(UPLINK)?"uplink":NULL,1);
    double pct=ob_percent();
    if(pct>=0) {
      const char *tone=pct>=80?"#ffd188":"#73efac";
      ob_panel(10,331,300,64,"");
      snprintf(s,sizeof(s),L("Allowance %lld GB","套餐 %lld GB"),v->budget_gb);ob_text(22,340,150,13,"soft fine",s);
      snprintf(s,sizeof(s),L("%.1f%% used","已用 %.1f%%"),pct);ob_text(160,340,138,13,pct>=80?"right amber head":"right mint head",s);
      ob_round(22,368,276,6,3,"#2d3547");
      int fill=(int)(276*(pct>100?100:pct)/100+.5);
      if(fill>=6)ob_round(22,368,fill,6,3,tone);
    } else {
      ob_row(331,64,L("Last 7 days","查看近七日明细"),L("Daily mobile totals · set allowance in Web","每日蜂窝统计 · 套餐上限请在网页端设置"),"ob-week","#74baff");
    }
    ob_text(15,405,290,12,"center dim fine",L("Mobile data only, not Wi-Fi relay","仅统计蜂窝流量，不含无线中继"));
  } else if(orbit_sheet==OB_BATTERY) {
    const struct orbit_extras *ex=&data.extras;
    ob_title(L("Battery","电池状态"),reachable(POWER_PAGE)?L("Limits ›","充电保护 ›"):NULL,"power");
    char rem[48]="";
    if(ex->has&&ex->batt_rem_mins>0) {
      int m=ex->batt_rem_mins;
      if(m>=60)snprintf(rem,sizeof(rem),L(" · Full %dh %dm"," · 充满 %d时%d分"),m/60,m%60);
      else snprintf(rem,sizeof(rem),L(" · Full %dm"," · 充满约 %d分"),m);
    } else if(ex->has&&ex->batt_rem_mins<0) {
      int m=-ex->batt_rem_mins;
      if(m>=60)snprintf(rem,sizeof(rem),L(" · Left %dh %dm"," · 约剩 %d时%d分"),m/60,m%60);
      else snprintf(rem,sizeof(rem),L(" · Left %dm"," · 约剩 %d分"),m);
    }
    if(data.temperature!=-999)snprintf(s,sizeof(s),"%.1f °C%s",data.temperature/10.,rem);else snprintf(s,sizeof(s),"--%s",rem);
    ob_row(68,66,L("Temp · runtime","电池温度 · 续航"),s,"ob-thermal",data.temperature>=450?"#ff966b":"#70dfad");
    if(h->has&&h->batt_mv)snprintf(s,sizeof(s),"%.2f V · %lld mA · %s",h->batt_mv/1000.,h->batt_ma,ob_health_text(h->batt_health));else strcpy(s,ob_health_text(h->batt_health));
    ob_row(140,64,L("Voltage · current · health","电压 · 电流 · 健康"),s,NULL,"#74baff");
    if(ex->has&&(ex->chg_flags&2))strcpy(s,L("Paused by thermal protection","高温保护已暂停充电"));
    else if(ex->has&&(ex->chg_flags&4))strcpy(s,L("One-time top-up to 100%","本次临时充至 100%"));
    else if(h->has&&h->chg_limit_on)snprintf(s,sizeof(s),"%llu%% → %llu%%",h->chg_start,h->chg_stop);
    else strcpy(s,L("No limit (100%)","未开启上限"));
    ob_row(210,64,L("Charge policy","充电策略"),s,reachable(POWER_PAGE)?"power":NULL,(ex->chg_flags&2)?"#ff966b":"#ffd188");
    ob_switch(10,282,300,56,L("Thermal stop ≥43°C","高温停充保护 ≥43°C"),!!(ex->chg_flags&1),blocked()?NULL:"ob-thermal-prot");
    ob_switch(10,344,300,56,L("Top up to 100% once","本次临时充满 100%"),!!(ex->chg_flags&4),blocked()?NULL:"ob-topup");
    ob_text(10,407,300,12,"center dim fine",blocked()?L("Applying change…","正在应用设置…"):L("Top-up resets automatically on unplug","拔线或充满后自动恢复原充电上限"));
  } else if(orbit_sheet==OB_SPEED) {
    const struct orbit_extras *ex=&data.extras;
    ob_title(L("Quick tools","蜂窝工具"),L("Compare ›","摆位对比 ›"),"ob-compare");
    if(ex->has&&ex->speed_x10>0&&ex->speed_age<3600) {
      snprintf(s,sizeof(s),"%.1f Mbps",ex->speed_x10/10.0);
      ob_metric(70,84,L("Last 5 MB speed test","最近一次 5 MB 测速"),s,"#72baff",NULL,1);
      snprintf(s,sizeof(s),L("TTFB %u ms · %u s ago","首包 %u ms · %u 秒前"),ex->speed_ttfb,ex->speed_age);
      ob_text(36,133,245,12,"dim fine",s);
    } else {
      ob_row(70,84,L("5 MB download test","5 MB 快速测速"),L("Cloudflare CDN · measures speed & TTFB","测试真实下行速度与首包延迟（消耗 5 MB）"),NULL,"#72baff");
    }
    ob_row(164,74,pending?L("Running…","正在执行…"):L("Start 5 MB speed test","开始 5 MB 测速"),L("May use mobile data","测速约需 3–7 秒，保持屏幕常亮"),blocked()?NULL:"ob-run-speed","#72baff");
    if(ob_no_radio()||ob_data_off())ob_row(246,74,L("SIM & mobile data","SIM 与移动数据"),ob_service(),"ob-sim","#ffd188");
    else ob_row(246,74,L("Reconnect cellular","一键重连蜂窝"),L("Cycle data session to fix stalled links","重置数据会话，恢复假死或断流连接"),blocked()?NULL:"ob-reconnect","#ffd188");
    const char *wstate=(ex->auto_flags&2)?L("Watchdog active · auto-recovers stalls","弱网断流守护已启用"):L("Enable Watchdog in Web Monitor","可在网页端「监控」开启自动断流守护");
    ob_row(328,74,L("Stall watchdog","防断流守护"),wstate,NULL,(ex->auto_flags&2)?"#73efac":"#4c566a");
  } else if(orbit_sheet==OB_SCENES) {
    const struct orbit_extras *ex=&data.extras;
    ob_title(L("Scenes & HW","场景与硬件"),ex->guest_on&&!orbit_privacy?L("Guest QR ›","访客码 ›"):NULL,"ob-guest-qr");
    static const char *const pkeys[]={"commute","hotel","eco","desk"};
    const char *plabs[]={L("Commute","通勤"),L("Hotel","酒店"),L("Eco","省电"),L("Desk","桌面")};
    const char *pids[]={"ob-prof-commute","ob-prof-hotel","ob-prof-eco","ob-prof-desk"};
    for(int i=0;i<4;i++) {
      int x=10+i*76, on=!strcmp(ex->profile,pkeys[i]);
      ob_panel(x,68,72,50,on?"lit":"compact");
      ob_text(x+2,82,68,14,on?"center head ice":"center head",plabs[i]);
      ob_hit(x,68,72,50,blocked()?NULL:pids[i]);
    }
    char otg_lbl[48];
    if(ex->otg_floor>=15)snprintf(otg_lbl,sizeof(otg_lbl),L("USB OTG (floor %d%%)","USB 反向充电 (底线%d%%)"),ex->otg_floor);
    else snprintf(otg_lbl,sizeof(otg_lbl),"%s",L("USB OTG powerbank","USB 反向充电 (OTG)"));
    ob_switch(10,128,300,56,otg_lbl,ex->otg==1,blocked()||ex->otg<0?NULL:"ob-otg");
    ob_switch(10,192,300,56,L("NFC one-tap Wi-Fi","NFC 一碰连热点"),ex->nfc==1,blocked()||ex->nfc<0?NULL:"ob-nfc");
    char gst_lbl[48];
    if(ex->guest_on&&ex->guest_rem>0)snprintf(gst_lbl,sizeof(gst_lbl),L("Guest Wi-Fi (%um left)","访客 Wi-Fi (剩 %u分)"),(ex->guest_rem+59)/60);
    else snprintf(gst_lbl,sizeof(gst_lbl),"%s",L("Isolated Guest Wi-Fi","独立隔离访客 Wi-Fi"));
    ob_switch(10,256,300,56,gst_lbl,ex->guest_on,blocked()?NULL:"ob-guest");
    ob_panel(10,322,300,82,"quiet");
    ob_text(22,331,276,13,"soft fine",L("Active protections","当前自动化保护"));
    snprintf(s,sizeof(s),"%s · %s · %s",
      (ex->auto_flags&2)?L("Guard on","守护开"):L("Guard off","守护关"),
      (ex->auto_flags&4)?L("Leak stop on","防偷跑开"):L("Leak stop off","防偷跑关"),
      (ex->auto_flags&8)?L("Eco on","省电开"):L("Eco off","省电关"));
    ob_text(22,356,276,14,"head",s);
    ob_text(22,380,276,12,"dim fine",pending?L("Applying hardware change…","正在应用设备操作…"):L("Panel start: protected · 2 h","小屏开启：加密访客网 · 限时 2 小时"));
  } else if(orbit_sheet==OB_SMS_PEEK) {
    ob_title(L("SMS · OTP","短信速读"),L("Web QR ›","网页码 ›"),"ob-sms-qr");
    if(ob_sms_buf.err) {
      ob_row(140,86,L("SMS preview unavailable","无法读取短信"),L("Enable preview in Web DevUI settings","请在网页端 DevUI 设置开启小屏速读"),"ob-sms-ref","#ffd188");
    } else if(!ob_sms_buf.n) {
      ob_row(140,86,L("No inbox messages","收件箱为空"),L("Tap to refresh","点此刷新短信"),"ob-sms-ref","#74baff");
    } else {
      for(int i=0;i<ob_sms_buf.n&&i<3;i++) {
        const struct ob_sms_item *it=&ob_sms_buf.rows[i];
        int y=68+i*112;
        char hdr[64],aid[16];
        snprintf(aid,sizeof(aid),"ob-sms-rd%d",i);
        ob_panel(10,y,300,104,it->unread?"sky":"");
        ob_round(22,y+14,4,20,2,it->unread?"#ffd188":"#74baff");
        snprintf(hdr,sizeof(hdr),"%s%s",it->sender[0]?it->sender:L("Unknown","未知号码"),it->unread?L(" · New"," · 未读"):"");
        ob_text(34,y+10,165,13,it->unread?"amber head":"soft fine",hdr);
        if(it->otp[0]) {
          ob_round(202,y+8,98,26,8,"#0e3b36");
          ob_text(204,y+12,94,16,"mint center head",it->otp);
        }
        ob_text(22,y+39,276,14,"head",it->text[0]?it->text:"--");
        ob_text(22,y+76,276,12,"dim fine",it->unread?L("Tap card to mark read","点击此卡片标记为已读"):L("Read · Tap Web QR for full inbox","已读 · 点右上角扫码查看完整收件箱"));
        if(it->unread)ob_hit(10,y,300,104,aid);
      }
    }
    ob_text(10,408,300,12,"center dim fine",L("Private · Closes after 45 s or on sleep","隐私保护 · 45 秒或熄屏后自动关闭"));
  } else {
    ob_title(L("Network check","网络健康检查"),reachable(DIAG)?L("Run tests ›","代理诊断 ›"):NULL,"diag");
    ob_row(73,76,L("Cellular · SIM / APN","蜂窝服务 · SIM / APN"),ob_service(),"ob-sim",ob_cell_ok()?"#73efac":"#ffd188");
    ob_row(157,76,L("Wi-Fi relay","无线中继"),data.uplink.has?uplink_state_text(data.uplink.state):"--",reachable(UPLINK)?"uplink":NULL,orbit_relay()?"#73efac":"#4c566a");
    ob_row(241,76,L("Hotspot","热点广播"),!h->has?"--":h->wifi_2g_on&&h->wifi_5g_on?"2.4 GHz + 5 GHz":h->wifi_2g_on?"2.4 GHz":h->wifi_5g_on?"5 GHz":L("Off","已关闭"),reachable(WIFI_PAGE)?"wifi":NULL,h->has&&(h->wifi_2g_on||h->wifi_5g_on)?"#73efac":"#4c566a");
    ob_row(325,76,L("Traffic proxy","流量代理"),ob_proxy(),reachable(PROXY)?"proxy":NULL,ob_route_bar(1));
    ob_text(10,408,300,12,"center soft fine",L("Local status, not an internet test","仅显示本地状态，未测试外网连通性"));
  }
}
static void orbit_render(void) {
  /* Distinguish wallpaper-only changes for render_changed(). */
  ob_icon_count=0;
  add("<!--night:%d wall:%u motion:%d-->",orbit_night,ob_wall_rev,data.live.flags&64);
  add("<!--hud:%d:%d:%d-->",ob_style.home,ob_style.palette,ob_style.plain);
  if(orbit_glance){ob_glance();return;}
  if(orbit_sheet==OB_DESK){ob_desk();return;}
  ob_bar();
  if(orbit_sheet==OB_SHARE){add("<!--share--><!--%d-->",ob_code_left(monotonic_ms()));ob_share();}
  else if(orbit_sheet==OB_LOOK)ob_settings();
  else if(orbit_sheet==OB_STYLE)ob_styles();
  else if(orbit_sheet==OB_COMPARE)ob_compare();
  else if(orbit_sheet)ob_details();
  else switch(orbit_tab) {
    case OB_HOME:ob_home();break;
    case OB_DIAL:ob_dial();break;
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
static void ob_sheet_back(void) {
  int prev=orbit_sheet==OB_STYLE?OB_LOOK:orbit_sheet==OB_DESK?ob_desk_from:0;
  ob_close_code();orbit_sheet=prev;measuring=-1;need_draw=1;
}
static void orbit_drag(int dx,int max_dy) {
  if(!orbit_active()||ob_gate()||orbit_sheet==OB_DESK)return;
  /* A vertical excursion disqualifies the entire contact, even if it ends level. */
  if(abs(dx)>=54&&max_dy<=48&&max_dy*2<abs(dx)) {
    if(orbit_sheet) {
      if(dx>0)ob_sheet_back();
    } else orbit_turn(dx<0?1:-1);
  }
}
static void orbit_action(const char *id) {
  if(!strcmp(id,"ob-home")){orbit_classic=0;orbit_tab=ob_style.home;orbit_sheet=0;}
  else if(!strcmp(id,"ob-menu")){orbit_classic=1;orbit_sheet=0;}
  else if(!strcmp(id,"ob-back"))ob_sheet_back();
  else if(!strcmp(id,"ob-style")||!strcmp(id,"ob-style-card"))orbit_sheet=OB_STYLE;
  else if(!strcmp(id,"ob-desk")&&(orbit_sheet==OB_STYLE||(!orbit_sheet&&orbit_tab==OB_DIAL))) {
    ob_desk_from=orbit_sheet;orbit_sheet=OB_DESK;
  }
  else if(!strcmp(id,"ob-flip")&&orbit_sheet==OB_DESK)ob_desk_flip^=1;
  else if(!strcmp(id,"ob-cancel")){measuring=-1;}
  else if(!strcmp(id,"ob-hotspot")&&reachable(WIFI_PAGE))orbit_sheet=OB_HOTSPOT;
  else if(!strcmp(id,"ob-2g")&&data.toolbox.wifi_2g_on)ob_open_code(0);
  else if(!strcmp(id,"ob-5g")&&data.toolbox.wifi_5g_on)ob_open_code(1);
  else if(!strcmp(id,"ob-sms")||!strcmp(id,"ob-sms-bar")){if((data.live.flags&128)&&!orbit_privacy){orbit_sheet=OB_SMS_PEEK;ob_fetch_sms();}else ob_open_code(2);}
  else if(!strcmp(id,"ob-sms-qr"))ob_open_code(2);
  else if(!strcmp(id,"ob-sms-ref"))ob_fetch_sms();
  else if(!strncmp(id,"ob-sms-rd",9)&&id[9]>='0'&&id[9]<='2'&&!id[10])ob_mark_sms_read(id[9]-'0');
  else if(!strcmp(id,"ob-plus"))ob_open_code(3);
  else if(!strcmp(id,"ob-apn"))ob_open_code(4);
  else if(!strcmp(id,"ob-shield"))ob_open_code(6);
  else if(!strncmp(id,"ob-dns-",7)&&!ob_gate())ob_dns_action(id+7);
  else if(!strcmp(id,"ob-guest-qr"))ob_open_code(5);
  else if(!strcmp(id,"ob-speed"))orbit_sheet=OB_SPEED;
  else if(!strcmp(id,"ob-scenes"))orbit_sheet=OB_SCENES;
  else if(!strcmp(id,"ob-run-speed")&&!blocked())send_job("tool speedtest\n",JOB_TOOL,0);
  else if(!strcmp(id,"ob-reconnect")&&!blocked()&&!ob_no_radio()&&!ob_data_off())send_job("tool reconnect\n",JOB_TOOL,0);
  else if(!strcmp(id,"ob-otg")&&!blocked()&&data.extras.otg>=0)send_job(data.extras.otg?"tool otg 0\n":"tool otg 1\n",JOB_TOOL,0);
  else if(!strcmp(id,"ob-nfc")&&!blocked()&&data.extras.nfc>=0)send_job(data.extras.nfc?"tool nfc 0\n":"tool nfc 1\n",JOB_TOOL,0);
  else if(!strcmp(id,"ob-guest")&&!blocked())send_job(data.extras.guest_on?"tool guest 0\n":"tool guest 1\n",JOB_TOOL,0);
  else if(!strcmp(id,"ob-thermal-prot")&&!blocked())send_job((data.extras.chg_flags&1)?"tool thermal 0\n":"tool thermal 1\n",JOB_TOOL,0);
  else if(!strcmp(id,"ob-topup")&&!blocked())send_job((data.extras.chg_flags&4)?"tool topup 0\n":"tool topup 1\n",JOB_TOOL,0);
  else if(!strncmp(id,"ob-prof-",8)&&!blocked()) {
    char req[48];snprintf(req,sizeof(req),"tool profile %s\n",id+8);
    send_job(req,JOB_TOOL,0);
  }
  else if(!strncmp(id,"ob-cmode-",9)&&!blocked()&&data.clash.has) {
    char req[64];snprintf(req,sizeof(req),"cmode %llu %s\n",data.clash.rev,id+9);
    send_job(req,JOB_MODE,data.clash.rev);
  }
  else if(!strcmp(id,"ob-sim")||!strcmp(id,"ob-cell-info")||!strcmp(id,"ob-sim-status"))orbit_sheet=OB_SIM;
  else if(!strncmp(id,"ob-tab-",7)) {
    for(int i=0;i<OB_COUNT;i++)if(!strcmp(id,ob_tabs[i]))orbit_turn(i-orbit_tab);
  }
  else if(!strcmp(id,"ob-radio"))orbit_tab=OB_RADIO;
  else if(!strcmp(id,"ob-clients"))orbit_tab=OB_CLIENTS;
  else if(!strcmp(id,"ob-usage"))orbit_sheet=OB_USAGE;
  else if(!strcmp(id,"ob-health"))orbit_sheet=OB_HEALTH;
  else if(!strcmp(id,"ob-week"))orbit_sheet=OB_WEEK;
  else if(!strcmp(id,"ob-thermal"))orbit_sheet=OB_THERMAL;
  else if(!strcmp(id,"ob-battery"))orbit_sheet=OB_BATTERY;
  else if(!strcmp(id,"ob-look"))orbit_sheet=OB_LOOK;
  else if(!strncmp(id,"ob-br",5)&&id[5]>='0'&&id[5]<='3'&&!id[6])ob_save_brightness(id[5]-'0');
  else if(!strcmp(id,"ob-night")||!strcmp(id,"ob-cpu")||!strcmp(id,"ob-wake")||
          !strcmp(id,"ob-units")||!strcmp(id,"ob-motion"))ob_save_option(id+3);
  else if(orbit_sheet==OB_STYLE)ob_style_action(id);
  else if(!strcmp(id,"ob-hide")&&!(data.live.flags&4)){ob_private_local^=1;orbit_privacy=ob_private_local;}
  else if(!strcmp(id,"ob-compare"))orbit_sheet=OB_COMPARE;
  else if(orbit_sheet==OB_COMPARE&&measuring<0&&ob_radio_ok()&&(!strcmp(id,"ob-a")||!strcmp(id,"ob-b"))) {
    measuring=id[3]=='b';places[measuring]=(struct ob_place){0};last_radio=data.toolbox.sampled;
  }
}
