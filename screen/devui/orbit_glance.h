/* SPDX-License-Identifier: GPL-3.0-or-later
 * Read-only wake page. No names, messages, QR payloads, or actions. */
static void orbit_sleep(void) {
  ob_close_code();
  if(orbit_active()&&orbit_sheet==OB_DESK)orbit_sheet=0;
  if(orbit_active()&&!orbit_sheet)orbit_tab=ob_style.home;
  if(ob_protected) {
    ob_set_lock(1);
    /* Keep the read-only wake glance visible on wake; swiping up opens the PIN pad. */
    orbit_glance=orbit_active()&&!orbit_skip_glance?1:0;
    return;
  }
  if(orbit_active()&&!orbit_sheet&&!orbit_skip_glance)orbit_glance=1;
}
static void orbit_swipe(int dx,int dy,int max_dy) {
  if(ob_gate()) {
    if(!orbit_skip_glance&&orbit_active()&&dy>=64&&abs(dx)*2<dy) {
      ob_pin_reset();orbit_glance=1;need_draw=1;
    }
    return;
  }
  if(orbit_glance) {
    if(orbit_active()&&dy<=-64&&abs(dx)*2 < -dy) {
      orbit_glance=0;need_draw=1;
    }
    return;
  }
  if(page!=MENU&&!dialog&&!dirty&&dx>=70&&max_dy<=42&&max_dy*2<dx) {
    back();return;
  }
  orbit_drag(dx,max_dy);
}
static int ob_meter(int index) {
  const struct toolbox_info *h=&data.toolbox;
  if(stale())return -1;
  if(index==0)return data.battery;
  /* Continuous RSRP mapping (-120..-70 dBm -> 8..100%) instead of 4 coarse jumps. */
  if(index==1) {
    if(orbit_relay()) {
      if(!data.uplink.has_signal)return -1;
      int pct=8+(data.uplink.signal+90)*92/50;
      return pct<8?8:pct>100?100:pct;
    }
    if(!h->has||ob_no_radio()||h->rsrp==NO_FIGURE)return -1;
    int pct=8+(int)((h->rsrp+120)*92/50);
    return pct<8?8:pct>100?100:pct;
  }
  if(ob_percent()>=0)return (int)fmin(100,ob_percent()+.5);
  if(data.temperature!=-999) {
    int pct=10+(data.temperature-200)*90/350;
    return pct<10?10:pct>100?100:pct;
  }
  return data.memory>=0?(int)(data.memory+.5):-1;
}
#include "orbit_fx.h"
static void ob_glance(void) {
  const struct toolbox_info *h=&data.toolbox;
  const struct orbit_live *v=&data.live;
  char s[128],vol[40];
  int warn=0,match=ob_matched();
  ob_bars(17,21,3,stale()||!h->has||h->sim==0?0:ob_quality(h->rsrp,0),"#f6f8ff");
  ob_text(41,7,128,13,"head",ob_cell_bad()||!h->has?ob_service():ob_rat());
  if(v->unread>0&&!stale()) {
    snprintf(s,sizeof(s),"SMS %lld",v->unread);ob_text(180,7,124,13,"amber right head",s);
  } else if(orbit_relay())ob_text(180,7,124,13,"ice right head",L("Wi-Fi relay","无线中继"));
  if(v->local_epoch>0&&!stale()) {
    time_t date=(time_t)v->local_epoch;struct tm tm;
    if(gmtime_r(&date,&tm)) {
      const char *days[]={L("Sun","日"),L("Mon","一"),L("Tue","二"),L("Wed","三"),L("Thu","四"),L("Fri","五"),L("Sat","六")};
      snprintf(s,sizeof(s),L("%02d / %02d · %s","%d 月 %d 日 · 星期%s"),tm.tm_mon+1,tm.tm_mday,days[tm.tm_wday]);
      ob_text(8,36,304,14,"center medium",s);
    }
  }
  ob_text(4,50,312,91,"center clock",!stale()&&v->clock[0]?v->clock:"--:--");
  int ring3_temp=ob_percent()<0&&data.temperature!=-999;
  const char *labels[]={data.charging==1?L("Charging","充电中"):L("Battery","电池"),orbit_relay()?"Wi-Fi · dBm":L("Cell · dBm","蜂窝 · dBm"),ob_percent()>=0?L("Plan used","套餐用量"):ring3_temp?L("Temp · °C","电池温度"):L("Memory","内存")};
  for(int i=0;i<3;i++) {
    int m=ob_meter(i);
    if(m<0)ob_fig(19+i*101,189,80,18,"center","--","",11);
    else if(i==1){snprintf(s,sizeof(s),"%lld",orbit_relay()?(long long)data.uplink.signal:h->rsrp);ob_fig(19+i*101,189,80,18,"center",s,"",11);}
    else if(i==2&&ring3_temp){snprintf(s,sizeof(s),"%.0f",data.temperature/10.0);ob_fig(19+i*101,189,80,18,"center",s,"°C",11);}
    else {snprintf(s,sizeof(s),"%d",m);ob_fig(19+i*101,189,80,18,"center",s,"%",12);}
    ob_text(10+i*101,247,98,13,"center fine soft",labels[i]);
    add("<!--meter:%d-->",m);
  }
  ob_panel(12,278,296,134,"scope");
  const char *title=orbit_relay()?L("Wi-Fi relay","无线中继"):ob_cell_ok()?L("Mobile data","蜂窝数据"):ob_service();
  if(!stale()&&h->has)snprintf(s,sizeof(s),L("%llu clients","已连 %llu 台"),h->wifi_clients);else strcpy(s,"--");
  if(stale()||!h->has){title=L("Updating","数据更新中");warn=1;}
  else if(data.temperature>=450){title=L("Battery is hot","电池温度偏高");warn=1;snprintf(s,sizeof(s),"%.1f °C",data.temperature/10.);}
  else if(data.uplink.has&&data.uplink.state=='g'){title=L("Sign-in needed","中继等待认证");warn=1;}
  else if(!orbit_relay()&&ob_cell_bad()){title=ob_service();warn=1;}
  else if(v->has&&v->source=='c'&&v->fallback>=0&&!orbit_relay()) {
    title=L("Relay lost","已回退蜂窝");warn=1;ob_volume(vol,sizeof(vol),v->extra);
    snprintf(s,sizeof(s),L("Extra %s","已用 %s"),vol);
  } else if(ob_percent()>=80) {
    title=L("Mobile allowance","蜂窝流量提醒");warn=1;
    snprintf(s,sizeof(s),L("%.1f%% used","已用 %.1f%%"),ob_percent());
  }
  ob_text(24,287,151,14,warn?"amber head":"mint head",title);
  ob_text(175,288,120,13,"right soft fine",s);
  ob_text(24,314,130,12,"ice medium",L("↓ Download","↓ 下载"));
  ob_text(165,314,130,12,"lilac medium right",L("↑ Upload","↑ 上传"));
  ob_rate(0,match?v->down:-1,332);ob_rate(1,match?v->up:-1,332);
  /* Two independent logarithmic rate bars like the dial; never synthesize a split. */
  for(int i=0;i<2;i++) {
    long long rate=i?v->up:v->down;
    int x=25+142*i;
    ob_round(x,374,128,3,1,"#26354d");
    if(match&&rate>0) {
      int w=3+(int)(125*fminf(1.f,log1pf(rate/2000.f)/logf(1001.f)));
      ob_round(x,374,w,3,1,i?ob_palette()->secondary:ob_palette()->accent);
    }
  }
  ob_volume(vol,sizeof(vol),v->has?v->today:-1);
  snprintf(s,sizeof(s),L("Today %s","今日蜂窝 %s"),vol);ob_text(24,383,144,13,"fine soft",s);
  ob_volume(vol,sizeof(vol),v->has?v->cycle:-1);
  snprintf(s,sizeof(s),L("Cycle %s","本期 %s"),vol);ob_text(164,383,132,13,"fine soft right",s);
  /* Read-only capsule (no HTML act: link); tapping this capsule or swiping up opens/unlocks. */
  ob_panel(76,431,168,34,"quiet");
  ob_text(78,438,164,14,"center head",ob_locked?L("↑ Swipe to unlock","↑ 上滑解锁"):L("↑ Swipe to open","↑ 上滑进入"));
}
