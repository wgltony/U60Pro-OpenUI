/* SPDX-License-Identifier: GPL-3.0-or-later
 * Consistent icon tiles and device controls. */
static int ob_save_failed;
static void ob_save_option(const char *option) {
  struct orbit_live *v=&data.live;
  char request[72],response[80];unsigned rev=0,flags=0;
  ob_save_failed=1;
  if(!v->has||v->revision<0||stale())return;
  snprintf(request,sizeof(request),"appearance %lld %s\n",v->revision,option);
  if(exchange(request,response,sizeof(response))||sscanf(response,"SAVED %u %u",&rev,&flags)!=2||
     rev!=v->revision+1||flags>255)return;
  ob_save_failed=0;v->flags=(int)flags;v->revision=rev;
  orbit_preferences();
}
static const int ob_br_levels[4]={51,128,204,255};
static void ob_save_brightness(int idx) {
  if(idx<0||idx>3)return;
  char request[72],response[80];unsigned long long rev=0;int level=0;
  int target=ob_br_levels[idx];
  ob_save_failed=1;
  if(!settings_revision||stale())return;
  snprintf(request,sizeof(request),"brightness %llu %d\n",settings_revision,target);
  if(exchange(request,response,sizeof(response))||sscanf(response,"BRIGHT %llu %d",&rev,&level)!=2||
     level<20||level>255)return;
  ob_save_failed=0;settings_revision=rev;settings_brightness=level;
  panel_apply_brightness(level);
  need_draw=1;
}
static void ob_switch(int x,int y,int w,int h,const char *label,int on,const char *id) {
  ob_panel(x,y,w,h,on?"focus":"compact");
  ob_text(x+11,y+(h-20)/2,w-59,14,"medium",label);
  ob_round(x+w-48,y+(h-22)/2,38,22,11,on?ob_palette()->selected:"#51596d");
  ob_round(x+w-45+16*on,y+(h-16)/2,16,16,8,"#ffffff");ob_hit(x,y,w,h,id);
}
static void ob_styles(void) {
  ob_title(L("Display style","主题与首页"),L("Classic ›","经典菜单 ›"),"ob-menu");
  ob_text(16,68,288,13,"soft medium",L("Start and wake on","启动与唤醒后的首页"));
  for(int i=0;i<2;i++) {
    int x=10+i*153,on=ob_style.home==(i?OB_DIAL:OB_HOME);
    ob_panel(x,93,147,50,on?"lit":"compact");
    ob_text(x+3,106,141,16,on?"center ice head":"center head",i?L("Speed dial","网速仪表"):L("Overview","普通首页"));
    ob_hit(x,93,147,50,i?"ob-start-dial":"ob-start-home");
  }
  ob_text(16,153,288,13,"soft medium",L("Instrument accents","仪表配色"));
  const char *labels[]={L("Ice","冰蓝"),L("Aurora","极光紫"),L("Jade","翡翠绿")};
  for(int i=0;i<3;i++) {
    int x=10+i*101,on=i==ob_style.palette;
    ob_panel(x,177,97,53,on?"lit":"compact");
    ob_round(x+22,188,26,4,2,ob_palettes[i].accent);ob_round(x+50,188,24,4,2,ob_palettes[i].secondary);
    ob_text(x+2,199,93,14,on?"center ice head":"center head",labels[i]);
    ob_hit(x,177,97,53,i==0?"ob-tone0":i==1?"ob-tone1":"ob-tone2");
  }
  ob_switch(10,239,300,49,L("Black background","纯黑背景"),orbit_night,"ob-night");
  ob_switch(10,294,300,49,L("Instrument digits","仪表数字字体"),!ob_style.plain,"ob-digits");
  ob_panel(10,350,300,51,"sky");
  ob_text(12,363,296,16,"head center ice",L("Open landscape desk ›","打开横屏桌面 ›"));
  ob_hit(10,350,300,51,"ob-desk");
  ob_text(5,407,310,12,ob_save_failed?"amber center":"center dim fine",ob_save_failed?L("Not saved · Retry","未保存，请重试"):L("Desk follows your screen timeout","横屏桌面沿用屏幕休眠时间"));
}
static void ob_style_action(const char *id) {
  struct ob_style next=ob_style;
  if(!strcmp(id,"ob-start-home"))next.home=OB_HOME;
  else if(!strcmp(id,"ob-start-dial"))next.home=OB_DIAL;
  else if(!strcmp(id,"ob-digits"))next.plain^=1;
  else if(!strncmp(id,"ob-tone",7)&&id[7]>='0'&&id[7]<='2'&&!id[8])next.palette=id[7]-'0';
  else return;
  if(next.home==ob_style.home&&next.palette==ob_style.palette&&next.plain==ob_style.plain)return;
  ob_save_failed=!ob_store_style(next);
  if(!ob_save_failed)ob_style=next;
}
static void ob_settings(void) {
  ob_title(L("Display","外观与亮度"),L("Style & home ›","主题与首页 ›"),"ob-style");
  ob_panel(10,71,300,79,"quiet");
  /* A live miniature of the dashboard and lock face. */
  for(int i=0;i<2;i++) {
    int x=21+i*44;
    ob_round(x,81,38,58,7,"#475775");ob_round(x+1,82,36,56,6,"#030819");
    if(i)ob_text(x+2,87,34,10,"center head",data.live.clock[0]?data.live.clock:"--:--");
    else {ob_round(x+5,89,18,4,2,"#cbdfff");ob_round(x+5,97,28,3,1,"#465472");}
    for(int j=0;j<3;j++)ob_round(x+5+j*10,106,7,7,3,j==1?ob_palette()->secondary:ob_palette()->accent);
    ob_round(x+5,120,28,4,2,ob_palette()->selected);ob_round(x+5,127,19,2,1,"#7487a8");
  }
  char state[96];
  const char *palette[]={L("Ice","冰蓝"),L("Aurora","极光紫"),L("Jade","翡翠绿")};
  snprintf(state,sizeof(state),"%s · %s",palette[ob_style.palette],ob_style.home==OB_DIAL?L("Dial","网速仪表"):L("Overview","普通首页"));
  ob_text(118,84,166,16,"head",state);
  snprintf(state,sizeof(state),L("Brightness %d%% · %ds","亮度 %d%% · 休眠 %d 秒"),(settings_brightness*100+127)/255,settings_idle);
  ob_text(118,112,178,13,"soft",state);ob_text(286,94,19,22,"ice","›");
  ob_hit(10,71,300,79,"ob-style-card");
  /* Direct 4-level brightness bar (each button 70x48 >= 48px touch target). */
  static const char *const pcts[4]={"20%","50%","80%","100%"};
  int closest=0,best=999;
  for(int i=0;i<4;i++){int d=abs(settings_brightness-ob_br_levels[i]);if(d<best){best=d;closest=i;}}
  for(int i=0;i<4;i++) {
    int x=10+i*76;char id[12];snprintf(id,sizeof(id),"ob-br%d",i);
    ob_panel(x,157,70,49,i==closest?"focus":"compact");
    ob_text(x+2,162,66,11,i==closest?"center ice fine":"center dim fine",i==0?L("Dim","暗"):i==1?L("Mid","中"):i==2?L("Bright","亮"):L("Max","最亮"));
    ob_text(x+2,178,66,15,"center head",pcts[i]);
    ob_hit(x,157,70,49,id);
  }
  ob_switch(10,213,147,59,L("Wallpaper","显示壁纸"),!orbit_night,"ob-night");
  ob_switch(163,213,147,59,L("Motion","仪表动效"),!(data.live.flags&64),"ob-motion");
  ob_switch(10,280,147,59,L("Wake view","唤醒速览"),!orbit_skip_glance,"ob-wake");
  ob_switch(163,280,147,59,L("CPU card","系统负载"),orbit_compact,"ob-cpu");
  ob_switch(10,347,147,59,L("Use MB/s","使用 MB/s"),!!(data.live.flags&32),"ob-units");
  ob_switch(163,347,147,59,L("Privacy","隐藏名称"),orbit_privacy,(data.live.flags&4)?NULL:"ob-hide");
  ob_text(5,416,310,12,ob_save_failed?"amber center":"center soft fine",ob_save_failed?L("Not saved · Refresh and retry","未保存，请等状态刷新后重试"):(data.live.flags&4)?L("Privacy is enforced by dashboard","隐私已由网页端开启"):L("Saves automatically · Temporary privacy","亮度与外观自动保存 · 隐私仅本次有效"));
}
static void ob_tile(int i,int icon,const char *title,const char *detail,const char *id,const char *dot_color) {
  int x=10+(i%2)*153,y=124+(i/2)*51;
  ob_panel(x,y,147,48,icon==OI_POWER&&data.charging?"sea":icon==OI_SHIELD&&dot_color?"ocean":"compact");
  if(icon==OI_SHIELD||icon==OI_DIAL) {
    ob_round(x+10,y+10,28,28,8,icon==OI_SHIELD?"#0c3e3b":"#102b4b");
    ob_symbol_at(x+24,y+24,icon,icon==OI_SHIELD?0x6ffbd6:0x80dfff);
  } else ob_icon(x+10,y+10,icon);
  ob_text(x+46,y+3,86,15,"head",title);
  ob_text(x+46,y+24,95,12,"soft fine",detail);
  if(dot_color)ob_round(x+133,y+10,6,6,3,dot_color);
  ob_hit(x,y,147,48,id);
}
static void ob_control(void) {
  const struct toolbox_info *h=&data.toolbox;
  char s[100],t[96];
  ob_title(L("Controls","控制中心"),L("All tools ›","全部功能 ›"),"ob-menu");
  ob_panel(10,70,300,50,"");ob_icon(22,81,OI_SUN);
  ob_text(61,73,204,16,"head",L("Display & style","外观与主题"));
  snprintf(s,sizeof(s),L("%s · %d%% · %d s","%s · 亮度 %d%% · %d 秒"),orbit_night?L("Night","纯黑"):L("Wallpaper","壁纸"),(settings_brightness*100+127)/255,settings_idle);
  ob_text(61,95,218,12,"soft fine",s);ob_text(282,77,21,24,"soft","›");ob_hit(10,70,300,50,"ob-look");
  if(data.battery>=0)snprintf(s,sizeof(s),L("%d%% %s","%d%% · %s"),data.battery,data.charging==1?L("Charging","充电中"):data.charging==2?L("Full","已充满"):L("On batt.","用电池"));else strcpy(s,"--");
  ob_tile(0,OI_POWER,L("Battery","电池与充电"),s,"ob-battery",data.charging?"#73efac":data.battery>=0&&data.battery<=20?"#ff9e91":NULL);
  if(data.live.thermal[0]>0&&!stale())snprintf(t,sizeof(t),"CPU %.1f °C",data.live.thermal[0]/10.);else strcpy(t,"--");
  ob_tile(1,OI_THERM,L("Thermals","散热监测"),t,"ob-thermal",data.live.thermal[0]>=700?"#ffd188":NULL);
  if(data.live.has&&data.live.unread>0)snprintf(s,sizeof(s),(data.live.flags&128)?L("%lld unread · Peek","%lld 条未读 · 速读"):L("%lld unread · QR","%lld 条未读 · 扫码"),data.live.unread);
  else strcpy(s,(data.live.flags&128)?L("OTP & inbox","验证码速读"):L("Scan QR","扫码收发"));
  ob_tile(2,OI_MAIL,L("SMS","短信收发"),s,"ob-sms",data.live.unread>0?"#ffd188":NULL);
  ob_tile(3,OI_CLOCK,L("Schedules","监控与定时"),data.live.scheduled?L("Timers on · QR","定时已启 · 扫码"):L("Usage · QR","排行限速 · 扫码"),"ob-plus",data.live.scheduled?"#73efac":NULL);
  if(h->has)snprintf(t,sizeof(t),L("%llu clients","%llu 台已连"),h->wifi_clients);else strcpy(t,"--");
  ob_tile(4,OI_RADIO,L("Hotspot","Wi-Fi 热点"),t,"ob-clients",h->has&&(h->wifi_2g_on||h->wifi_5g_on)?"#73efac":NULL);
  if(reachable(UPLINK))ob_tile(5,OI_LINK,L("Relay","无线中继"),data.uplink.has?uplink_state_text(data.uplink.state):"--","uplink",orbit_relay()?"#73efac":NULL);
  else ob_tile(5,OI_SIM,"SIM / APN",ob_service(),"ob-sim",ob_cell_ok()?"#73efac":ob_cell_bad()?"#ffd188":NULL);
  if(data.extras.has&&data.extras.speed_x10>0&&data.extras.speed_age<3600)
    snprintf(s,sizeof(s),"%.1f Mbps",data.extras.speed_x10/10.);
  else strcpy(s,L("5 MB test","5 MB 测速"));
  ob_tile(6,OI_DIAL,L("Speed test","快速测速"),s,"ob-speed",NULL);
  if(*data.live.shield) {
    const char *state=data.live.shield;
    int active=!stale()&&!strcmp(state,"active");
    if(active)snprintf(s,sizeof(s),L("%lld blocked","已拦截 %lld 次"),data.live.blocked_dns);
    else strcpy(s,stale()?"--":!strcmp(state,"off")?L("Off · Settings","已关闭 · 设置"):!strcmp(state,"paused")?L("Paused","已暂停"):!strcmp(state,"error")?L("Retrying","重试中"):L("Starting","启动中"));
    ob_tile(7,OI_SHIELD,L("DNS shield","广告拦截"),s,"ob-shield",active?"#62efc5":NULL);
  } else ob_tile(7,OI_STATS,L("Health","网络检查"),ob_service(),"ob-health",NULL);
  /* Scene profiles + hardware controls (OTG/NFC/Guest) & quick Midnight toggle. */
  const char *prof=data.extras.profile;
  const char *plab=!*prof?L("Scenes · HW ›","场景 · 硬件 ›"):!strcmp(prof,"commute")?L("Commute ›","随身通勤 ›"):!strcmp(prof,"hotel")?L("Hotel ›","酒店中继 ›"):!strcmp(prof,"eco")?L("Eco ›","极限省电 ›"):L("Desk ›","全速桌面 ›");
  ob_panel(10,329,147,48,(*prof||data.extras.otg==1||data.extras.guest_on)?"sky":"compact");
  ob_text(20,340,127,14,"head center",plab);
  ob_hit(10,329,147,48,"ob-scenes");
  ob_switch(163,329,147,48,L("Midnight","纯黑夜间"),orbit_night,"ob-night");
  ob_panel(10,381,300,49,"quiet");
  if(data.memory>=0&&!stale())snprintf(s,sizeof(s),L("CPU %.0f%% · RAM %.0f%% ›","CPU %.0f%% · 内存 %.0f%% ›"),data.cpu,data.memory);else strcpy(s,"--");
  ob_text(22,395,170,13,ob_save_failed?"amber head":"soft fine",ob_save_failed?L("Save failed · Retry","未保存，请重试"):s);
  ob_hit(10,381,184,49,reachable(OVERVIEW)?"overview":"ob-health");
  ob_round(195,393,1,25,0,"#465068");ob_text(199,394,101,14,"center head",L("Stock UI ›","原厂界面 ›"));ob_hit(196,381,114,49,"stock");
}
