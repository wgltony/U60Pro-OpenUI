/* SPDX-License-Identifier: GPL-3.0-or-later
 * Separate the serving cell, the packet session and the selected uplink. */
static int ob_state(const char *name) {return !strcmp(data.toolbox.service,name);}
static int ob_cell_ok(void) {
  return data.toolbox.has && !stale() && data.toolbox.sim!=0 && ob_state("online");
}
static int ob_cell_bad(void) {
  return data.toolbox.has && !stale() && (data.toolbox.sim==0 || ob_state("pin") || ob_state("puk") ||
    ob_state("absent") || ob_state("search") || ob_state("limited") || ob_state("offline") || ob_state("disabled"));
}
static const char *ob_service(void) {
  if(!data.toolbox.has||stale())return L("Updating","正在更新");
  if(data.toolbox.sim==0||ob_state("absent"))return L("SIM not detected","未识别 SIM 卡");
  if(ob_state("pin"))return L("SIM PIN needed","需要 SIM PIN");
  if(ob_state("puk"))return L("SIM PUK needed","需要 SIM PUK");
  if(ob_state("limited"))return L("Emergency only","仅限紧急呼叫");
  if(ob_state("search"))return L("Searching","正在搜网");
  if(ob_state("disabled"))return L("Data off","移动数据已关");
  if(ob_state("offline"))return L("Data offline","蜂窝数据未连接");
  if(ob_cell_ok())return L("Data online","蜂窝已连接");
  return L("Checking","正在确认");
}
static const char *ob_apn_label(void) {
  const char *s=data.toolbox.apn_state;
  if(!data.toolbox.has||stale())return "--";
  if(!strcmp(s,"registration"))return L("Waiting for service","等待运营商注册");
  if(!strcmp(s,"learned"))return L("Saved for this SIM","已记住本卡配置");
  if(!strcmp(s,"off"))return L("Switching off","未开启自动切换");
  if(!strcmp(s,"verifying"))return L("Verifying APN","正在验证 APN");
  if(!strcmp(s,"manual"))return L("Manual choice","本次手动优先");
  if(!strcmp(s,"unmatched"))return L("No unique match","无唯一匹配");
  if(!strcmp(s,"waiting"))return L("Waiting for SIM","等待 SIM 就绪");
  if(!strcmp(s,"review")||!strcmp(s,"error"))return L("Review settings","请核对配置");
  if(!strcmp(s,"disabled"))return L("Data off","移动数据已关");
  if(!strcmp(s,"offline"))return L("Check coverage","请检查网络覆盖");
  return L("Checking","正在确认");
}
static const char *ob_advice(void) {
  const struct toolbox_info *h=&data.toolbox;
  if(!h->has||stale())return L("Waiting for fresh information","请等待新的基带读数");
  if(h->sim==0||ob_state("absent"))return L("Power off before inserting a SIM","请关机插卡，识卡前无需修改 APN");
  if(ob_state("pin")||ob_state("puk"))return L("Unlock SIM first. Do not guess.","请先解锁 SIM 卡，不要猜测密码");
  if(ob_state("search")||ob_state("limited"))return L("Check coverage and band locks","先检查覆盖和锁频，再检查套餐");
  if(ob_state("disabled"))return L("Enable data before testing APN","请先开启移动数据再检查 APN");
  if(!strcmp(h->apn_state,"verifying"))return L("Wait while the modem connects","正在拨号，请稍候，不要反复切换");
  if(!strcmp(h->apn_state,"unmatched"))return L("Choose a carrier profile once","请选择一次运营商提供的配置");
  if(ob_state("offline"))return L("Check the data plan, signal and APN","请核对套餐、信号覆盖和 APN");
  if(!ob_cell_ok())return L("Waiting for the data session","等待基带确认数据连接");
  if(h->rsrp!=NO_FIGURE&&h->rsrp<-108)return L("Weak signal · Compare locations","信号偏弱，可尝试靠窗摆位对比");
  return orbit_relay()?L("Relay carries traffic right now","当前流量走无线中继"):L("Packet session established","蜂窝数据会话已建立");
}
static const char *ob_rat(void) {
  const char *r=data.toolbox.radio;
  if(!data.toolbox.has||stale())return "--";
  if(data.toolbox.sim==0)return L("No SIM","无卡");
  if(!*r || ob_state("search")||ob_state("limited"))return "--";
  if(!strncmp(r,"5G",2)||!strncmp(r,"NR",2))return "5G";
  if(!strcmp(r,"LTE")||!strcmp(r,"4G"))return "4G";
  return r;
}
static const char *ob_band(char *buf,size_t n) {
  const char *s=data.toolbox.band;
  if(!strncmp(s,"LTE BAND ",9)) {snprintf(buf,n,"B%s",s+9);return buf;}
  if(*s && strspn(s,"0123456789")==strlen(s)&&!strcmp(ob_rat(),"5G")){snprintf(buf,n,"n%s",s);return buf;}
  return ob_value(s);
}
static int ob_matched(void) {
  const struct orbit_live *v=&data.live;
  return v->has&&!stale()&&(orbit_relay()?v->source==(data.uplink.state=='g'?'g':'r'):v->source=='c'&&!ob_cell_bad());
}
static int ob_data_off(void) {
  return !stale()&&data.toolbox.has&&(!strcmp(data.toolbox.mobile_link,"disabled")||ob_state("disabled"));
}
static const char *ob_data_label(void) {
  const char *link=data.toolbox.mobile_link;
  if(!data.toolbox.has||stale())return "--";
  if(ob_data_off())return L("Off","已关闭");
  if(!strcmp(link,"online")&&ob_cell_ok())return L("Online","已连接");
  if(!strcmp(link,"offline"))return L("On · offline","已开 · 未连接");
  return "--";
}
static int ob_no_radio(void) {
  return !stale()&&data.toolbox.has&&(data.toolbox.sim==0||ob_state("absent")||ob_state("pin")||ob_state("puk")||ob_state("limited")||ob_state("search"));
}
static void ob_sim_page(void) {
  char s[128];const struct toolbox_info *h=&data.toolbox;
  ob_title(L("SIM & APN","SIM 与 APN"),L("Health  ›","网络检查  ›"),"ob-health");
  ob_panel(10,70,300,96,"quiet");
  ob_text(24,80,268,13,"soft",L("Cellular · independent of relay","蜂窝服务 · 与中继状态独立"));
  ob_text(23,101,274,22,ob_cell_ok()?"mint head":"amber head",ob_service());
  ob_text(24,137,275,13,"medium",ob_advice());
  ob_panel(10,173,300,116,"");
  const char *card=ob_no_radio()?ob_service():!strcmp(h->sim_status,"ready")?L("Ready","已识别"):"--";
  if(!stale()&&h->has&&!ob_no_radio()&&*h->radio)snprintf(s,sizeof(s),"%s · %s",ob_value(h->carrier),h->radio);
  else strcpy(s,"--");
  const char *values[]={!strcmp(h->sim_status,"ready")?L("Ready","已识别"):card,ob_data_label(),s,ob_apn_label()};
  const char *names[]={L("SIM card","SIM 卡"),L("Mobile data","移动数据"),L("Carrier / mode","运营商 / 制式"),L("Auto APN","自动 APN")};
  for(int i=0;i<4;i++) {
    int x=22+144*(i%2),y=180+53*(i/2);
    ob_text(x,y,134,12,"soft fine",names[i]);
    ob_text(x,y+19,136,14,i==1&&ob_data_off()?"amber head":i==3?"ice medium":"head",stale()?"--":values[i]);
  }
  ob_row(297,62,L("Mobile data & APN","移动数据与 APN"),ob_data_off()?L("Scan to enable after SIM detection","扫码登录 · 识卡后可开启移动数据"):L("Scan to manage SIM profiles","扫码登录 · 自动切换与手动选择"),"ob-apn","#76bdff");
  ob_row(366,62,L("Compare locations","摆位对比"),L("Signal and stability · no data test","信号和稳定性 · 不消耗测速流量"),"ob-compare","#57e4ce");
}
