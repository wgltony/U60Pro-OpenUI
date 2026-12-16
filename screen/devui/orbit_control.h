/* SPDX-License-Identifier: GPL-3.0-or-later
 * Consistent icon tiles; switches on the panel never change network policy. */
enum ob_icon { OI_SUN, OI_POWER, OI_RADIO, OI_MAIL, OI_THERM, OI_CLOCK, OI_RELAY, OI_LINK, OI_SIM, OI_STATS };
struct ob_symbol {int x,y,kind;};
static struct ob_symbol ob_icons[12];
static int ob_icon_count;
static void ob_icon(int x,int y,int kind) {
  static const char *tone[]={"#de8a34","#1a9c71","#287dd9","#8661d8","#cd5b46","#2678d9","#237b99","#5a65ce","#277d8e","#157b7d"};
  ob_round(x,y,28,28,9,tone[kind]);
  if(ob_icon_count<12)ob_icons[ob_icon_count++]=(struct ob_symbol){x+14,y+14,kind};
}
/* White line glyphs drawn in the same coordinate space as the touch targets. */
static void ob_icon_paint(void) {
  for(int i=0;i<ob_icon_count;i++) {
    int x=ob_icons[i].x,y=ob_icons[i].y,k=ob_icons[i].kind;
    for(int j=-10;j<=10;j++)for(int l=-10;l<=10;l++) {
      float u=l+.5f,v=j+.5f,d=hypotf(u,v),a=0;
#define STROKE(x0,y0,x1,y1) a=fmaxf(a,orbit_cover(u,v,x0,y0,x1,y1,.86f))
#define LOOP(r) a=fmaxf(a,1.32f-fabsf(d-r))
      switch(k) {
      case OI_SUN:LOOP(4);for(int n=0;n<8;n++) {float t=OB_TAU*n/8;STROKE(7*cosf(t),7*sinf(t),8*cosf(t),8*sinf(t));}break;
      case OI_POWER:STROKE(2,-8,-4,1);STROKE(-4,1,4,-1);STROKE(4,-1,-2,8);break;
      case OI_MAIL:
        STROKE(-8,-6,8,-6);STROKE(-8,6,8,6);STROKE(-8,-5,-8,5);STROKE(8,-5,8,5);
        STROKE(-7,-4,0,1);STROKE(7,-4,0,1);break;
      case OI_RADIO:case OI_RELAY:
        if(v-6 < -fabsf(u)*.81f){d=hypotf(u,v-6);LOOP(11);LOOP(7);LOOP(3);}
        a=fmaxf(a,2.f-hypotf(u,v-6));break;
      case OI_THERM:
        STROKE(-3,-6,-3,1);STROKE(3,-6,3,1);STROKE(0,-3,0,4);
        if(v<=-6)a=fmaxf(a,1.3f-fabsf(3-hypotf(u,v+6)));
        if(v>=1){d=hypotf(u,v-4);LOOP(4);}break;
      case OI_CLOCK:LOOP(7.5f);STROKE(0,-4,0,0);STROKE(0,0,3,2);break;
      case OI_LINK:STROKE(-7,-4,7,-4);STROKE(3,-8,7,-4);STROKE(3,0,7,-4);STROKE(7,4,-7,4);STROKE(-3,8,-7,4);STROKE(-3,0,-7,4);break;
      case OI_SIM:STROKE(-6,-8,2,-8);STROKE(2,-8,6,-4);STROKE(6,-4,6,8);STROKE(6,8,-6,8);STROKE(-6,8,-6,-8);STROKE(-2,0,-2,4);STROKE(2,0,2,4);break;
      case OI_STATS:STROKE(-5,6,-5,0);STROKE(0,6,0,-6);STROKE(5,6,5,-3);break;
      }
#undef LOOP
#undef STROKE
      if(a>0)html_view_fill_rect(x+l,y+j,1,1,255,255,255,(int)(255*fminf(a,1)));
    }
  }
}
static int ob_save_failed;
static void ob_save_option(const char *option) {
  struct orbit_live *v=&data.live;
  char request[72],response[80];unsigned rev=0,flags=0;
  ob_save_failed=1;
  if(!v->has||v->revision<0||stale())return;
  snprintf(request,sizeof(request),"appearance %lld %s\n",v->revision,option);
  if(exchange(request,response,sizeof(response))||sscanf(response,"SAVED %u %u",&rev,&flags)!=2||
     rev!=v->revision+1||flags>127)return;
  ob_save_failed=0;v->flags=(int)flags;v->revision=rev;
  orbit_preferences();
}
static void ob_switch(int x,int y,int w,const char *label,int on,const char *id) {
  ob_panel(x,y,w,49,on?"sky":"compact");
  ob_text(x+11,y+14,w-59,14,"medium",label);
  ob_round(x+w-48,y+13,38,22,11,on?"#278cff":"#51596d");
  ob_round(x+w-45+16*on,y+16,16,16,8,"#ffffff");ob_hit(x,y,w,49,id);
}
static void ob_settings(void) {
  ob_title(L("Appearance","外观与首页"),L("Classic  ›","经典菜单  ›"),"ob-menu");
  ob_switch(10,68,300,L("Wallpaper","显示壁纸"),!orbit_night,"ob-night");
  ob_switch(10,123,300,L("Glow motion","光晕动效"),!(data.live.flags&64),"ob-motion");
  ob_switch(10,178,300,L("Wake summary","唤醒速览"),!orbit_skip_glance,"ob-wake");
  ob_switch(10,233,300,L("CPU instead of battery","首页显示系统负载"),orbit_compact,"ob-cpu");
  ob_switch(10,288,300,L("Byte rates · MB/s","速率使用字节 · MB/s"),!!(data.live.flags&32),"ob-units");
  ob_switch(10,343,300,L("Hide names this session","本次隐藏网络和设备名"),orbit_privacy,(data.live.flags&4)?NULL:"ob-hide");
  ob_text(5,400,310,13,ob_save_failed?"amber center":"center soft",ob_save_failed?L("Not saved · Refresh and retry","未保存，请等状态刷新后重试"):(data.live.flags&4)?L("Privacy is enforced by dashboard","隐私已由网页端开启"):L("Display options save automatically","外观自动保存 · 临时隐私除外"));
}
static void ob_tile(int i,int icon,const char *title,const char *detail,const char *id) {
  int x=10+(i%2)*153,y=131+(i/2)*65;
  ob_panel(x,y,147,59,icon==OI_POWER&&data.charging?"sea":"compact");
  ob_icon(x+10,y+15,icon);
  ob_text(x+46,y+6,98,15,"head",title);
  ob_text(x+46,y+31,96,12,"soft medium",detail);
  ob_hit(x,y,147,59,id);
}
static void ob_control(void) {
  const struct toolbox_info *h=&data.toolbox;
  char s[100],t[96];
  ob_title(L("Controls","控制中心"),L("All tools  ›","全部功能  ›"),"ob-menu");
  ob_panel(10,68,300,57,"");ob_icon(22,82,OI_SUN);
  ob_text(61,73,204,16,"head",L("Appearance & layout","外观与首页"));
  snprintf(s,sizeof(s),L("%s   ·   %d%%   ·   %d s","%s   ·   亮度 %d%%   ·   %d 秒"),orbit_night?L("Night","夜间"):L("Wallpaper","壁纸"),(settings_brightness*100+127)/255,settings_idle);
  ob_text(61,97,218,12,"soft medium",s);ob_text(282,77,21,24,"soft","›");ob_hit(10,68,300,57,"ob-look");
  if(data.battery>=0)snprintf(s,sizeof(s),"%d%% · %s",data.battery,data.charging==1?L("Charging","充电中"):data.charging==2?L("Full","已充满"):L("Battery","用电池"));else strcpy(s,"--");
  ob_tile(0,OI_POWER,L("Battery","电池与充电"),s,"ob-battery");
  if(data.live.thermal[0]>0&&!stale())snprintf(t,sizeof(t),"CPU  %.1f °C",data.live.thermal[0]/10.);else strcpy(t,"--");
  ob_tile(1,OI_THERM,L("Thermals","散热监测"),t,"ob-thermal");
  if(data.live.has&&data.live.unread>=0)snprintf(s,sizeof(s),L("%lld unread","%lld 条未读"),data.live.unread);else strcpy(s,L("Scan to open","扫码收发"));
  ob_tile(2,OI_MAIL,L("SMS","短信收发"),s,"ob-sms");
  ob_tile(3,OI_CLOCK,L("Schedules","监控与定时"),L("Usage & caps","排行与限速"),"ob-plus");
  if(h->has)snprintf(t,sizeof(t),L("%llu clients","%llu 台已连"),h->wifi_clients);else strcpy(t,"--");
  ob_tile(4,OI_RADIO,L("Hotspot","Wi-Fi 热点"),t,"ob-clients");
  if(reachable(UPLINK))ob_tile(5,OI_LINK,L("Relay","无线中继"),data.uplink.has?uplink_state_text(data.uplink.state):"--","uplink");
  else ob_tile(5,OI_SIM,"SIM / APN",ob_service(),"ob-sim");
  ob_switch(10,326,147,L("Wake","唤醒速览"),!orbit_skip_glance,"ob-wake");
  ob_switch(163,326,147,L("Motion","光晕动效"),!(data.live.flags&64),"ob-motion");
  ob_panel(10,381,300,49,"quiet");
  if(data.memory>=0&&!stale())snprintf(s,sizeof(s),L("CPU %.0f%%   ·   RAM %.0f%%","CPU %.0f%%   ·   内存 %.0f%%"),data.cpu,data.memory);else strcpy(s,"--");
  ob_text(22,395,172,13,ob_save_failed?"amber head":"medium",ob_save_failed?L("Save failed · Retry","未保存，请重试"):s);
  ob_hit(10,381,184,49,reachable(OVERVIEW)?"overview":"ob-health");
  ob_round(195,393,1,25,0,"#465068");ob_text(199,394,101,14,"center head",L("Stock UI  ›","原厂界面  ›"));ob_hit(196,381,114,49,"stock");
}
