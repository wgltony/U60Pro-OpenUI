/* SPDX-License-Identifier: GPL-3.0-or-later
 * Private, requested matrix only. Never interpolate it in HTML (also cached). */
static int exchange(const char *,char *,size_t);
static struct {int kind,n;long long until;char bits[77*77];} ob_code;
struct ob_sms_item { unsigned long long id; int unread; char otp[12], sender[32], text[96]; };
static struct { long long until; int n, loaded, err; struct ob_sms_item rows[3]; } ob_sms_buf;
static void ob_clear_sms(void) {
  relay_wipe(&ob_sms_buf,sizeof(ob_sms_buf));
}
static void ob_fetch_sms(void) {
  ob_clear_sms();
  ob_sms_buf.until=monotonic_ms()+45000;
  if(orbit_privacy||!(data.live.flags&128)||orbit_sheet!=OB_SMS_PEEK){orbit_sheet=0;need_draw=1;return;}
  ob_sms_buf.loaded=1;
  char reply[1024];
  if(exchange("sms_peek\n",reply,sizeof(reply))||!strncmp(reply,"ERR",3)){
    ob_sms_buf.err=1;relay_wipe(reply,sizeof(reply));return;
  }
  char *p=reply;
  while(*p&&ob_sms_buf.n<3) {
    char *nl=strchr(p,'\n');if(nl)*nl=0;
    if(!strcmp(p,"."))break;
    if(p[0]=='M'&&p[1]=='\t') {
      char *f[8];int nf=0;char *q=p;
      while(nf<8){f[nf++]=q;char *t=strchr(q,'\t');if(!t)break;*t=0;q=t+1;}
      if(nf>=6) {
        struct ob_sms_item *it=&ob_sms_buf.rows[ob_sms_buf.n++];
        it->id=strtoull(f[1],NULL,10);
        it->unread=atoi(f[2])!=0;
        snprintf(it->otp,sizeof(it->otp),"%s",strcmp(f[3],"-")?f[3]:"");
        snprintf(it->sender,sizeof(it->sender),"%s",strcmp(f[4],"-")?f[4]:"");
        snprintf(it->text,sizeof(it->text),"%s",strcmp(f[5],"-")?f[5]:"");
      }
    }
    if(!nl)break;
    p=nl+1;
  }
  relay_wipe(reply,sizeof(reply));
  need_draw=1;
}
static void ob_mark_sms_read(int idx) {
  if(idx<0||idx>=ob_sms_buf.n||!ob_sms_buf.rows[idx].id)return;
  char req[48],reply[64];
  snprintf(req,sizeof(req),"sms_read %llu\n",ob_sms_buf.rows[idx].id);
  if(!exchange(req,reply,sizeof(reply))&&!strncmp(reply,"OK",2)) {
    ob_sms_buf.rows[idx].unread=0;
    need_draw=1;
  }
}
static void ob_close_code(void) {
  relay_wipe(&ob_code,sizeof(ob_code));
  ob_clear_sms();
  if(orbit_sheet==OB_SHARE||orbit_sheet==OB_SMS_PEEK){orbit_sheet=0;need_draw=1;}
}
static int ob_decode(const char *s) {
  if(strncmp(s,"Q ",2)||strlen(s)<6||s[4]!=' '||s[2]<'2'||s[2]>'7'||s[3]<'0'||s[3]>'9')return 0;
  int n=10*(s[2]-'0')+s[3]-'0';s+=5;
  if(n<21||n>77||(n-21)%4||strspn(s,"01")!=(size_t)n*n||strcmp(s+n*n,"\n"))return 0;
  ob_code.n=n;memcpy(ob_code.bits,s,(size_t)n*n);return 1;
}
static void ob_open_code(int kind) {
  static const char *req[]={"share 2g\n","share 5g\n","share sms\n","share plus\n","share apn\n","share guest\n","share shield\n"};
  ob_close_code();
  if(kind<0||kind>6||((kind<2||kind==5)&&(!reachable(WIFI_PAGE)||orbit_privacy)))return;
  orbit_sheet=OB_SHARE;ob_code.kind=kind;ob_code.until=monotonic_ms()+45000;
  char reply[6016];
  if(!exchange(req[kind],reply,sizeof(reply)))ob_decode(reply);
  relay_wipe(reply,sizeof(reply));need_draw=1;
}
static int ob_code_left(long long now) {
  if(orbit_sheet!=OB_SHARE||ob_code.until<=now)return 0;
  int s=(int)((ob_code.until-now+999)/1000);
  return s>45?45:s;
}
static void ob_code_tick(long long now) {
  static int last_sec=-1;
  if(orbit_sheet==OB_SMS_PEEK&&(orbit_privacy||!(data.live.flags&128)||now>=ob_sms_buf.until||!orbit_active()))ob_close_code();
  if(orbit_sheet!=OB_SHARE){last_sec=-1;return;}
  int stopped=(ob_code.kind==0&&!data.toolbox.wifi_2g_on)||(ob_code.kind==1&&!data.toolbox.wifi_5g_on)||(ob_code.kind==5&&!data.extras.guest_on);
  if(stopped||!orbit_active()||now>=ob_code.until||((ob_code.kind<2||ob_code.kind==5)&&(orbit_privacy||!reachable(WIFI_PAGE)))){
    last_sec=-1;ob_close_code();return;
  }
  int left=ob_code_left(now);
  if(left!=last_sec){last_sec=left;need_draw=1;}
}
/* The QR is a settings link, not a credential. Keep the switch usable even
 * if the LAN address couldn't be read or the phone isn't connected. */
static int ob_dns_sheet(void) {return ob_code.kind==6&&data.live.has&&data.live.shield_rev>=0&&*data.live.shield;}
static int ob_dns_known(void) {
  const char *s=data.live.shield;
  return !stale()&&(!strcmp(s,"active")||!strcmp(s,"paused")||!strcmp(s,"off")||!strcmp(s,"error")||!strcmp(s,"starting"));
}
static void ob_dns_action(const char *op) {
  if(!orbit_active()||orbit_sheet!=OB_SHARE||!ob_dns_sheet()||!ob_dns_known()||blocked()||!ob_code_left(monotonic_ms()))return;
  const char *s=data.live.shield;
  if(!((!strcmp(op,"on")&&!strcmp(s,"off"))||(!strcmp(op,"off")&&strcmp(s,"off"))||
       (!strcmp(op,"pause")&&!strcmp(s,"active"))||(!strcmp(op,"resume")&&!strcmp(s,"paused"))))return;
  char req[64];snprintf(req,sizeof(req),"tool shield %lld %s\n",data.live.shield_rev,op);
  send_job(req,JOB_TOOL,0);
}
static void ob_dns(int left) {
  const struct orbit_live *v=&data.live;
  int known=ob_dns_known(),on=known&&strcmp(v->shield,"off"),ready=known&&!blocked();
  int active=known&&!strcmp(v->shield,"active"),paused=known&&!strcmp(v->shield,"paused"),error=known&&!strcmp(v->shield,"error");
  char line[96];
  snprintf(line,sizeof(line),L("Extend · %ds","延长 · %d 秒"),left);
  ob_title(L("DNS shield","广告拦截"),line,"ob-shield");
  ob_panel(10,69,300,110,active?"focus":"compact");
  ob_round(24,89,9,9,5,active?"#65f1cd":paused||error?"#ffd188":"#8294ad");
  const char *label=!known?L("Status unavailable","状态暂不可用"):pending?L("Applying…","正在应用…"):!on?L("Off · Tap to enable","已关闭 · 点击开启"):active?L("Protection on","拦截已开启"):paused?L("Paused","已暂停拦截"):error?L("Retrying…","异常 · 正在重试"):L("Starting…","正在启动…");
  ob_text(43,81,192,17,"head",label);
  if(known) {
    ob_round(244,80,50,28,14,on?ob_palette()->selected:"#53627a");
    ob_round(248+22*on,84,20,20,10,"#ffffff");
  }
  if(ready)ob_hit(10,69,300,51,on?"ob-dns-off":"ob-dns-on");
  ob_round(24,120,270,1,0,"#344760");
  if(paused&&v->shield_pause>=0)snprintf(line,sizeof(line),L("Resumes in %lld:%02lld","%lld:%02lld 后恢复"),v->shield_pause/60,v->shield_pause%60);
  else if(active&&v->blocked_dns>=0)snprintf(line,sizeof(line),L("%lld blocked","已拦截 %lld 次"),v->blocked_dns);
  else snprintf(line,sizeof(line),"%s",!known||error?L("Check settings below","请扫码检查设置"):!on?L("Saved rules are kept","关闭不清除拦截规则"):L("DNS filtering","DNS 过滤"));
  ob_text(24,138,active||paused?152:266,14,"soft medium",line);
  if(active||paused) {
    ob_panel(179,127,119,44,"sky");
    ob_text(181,139,115,14,"center head ice",paused?L("Resume","立即恢复"):L("Pause 5 min","暂停 5 分钟"));
    if(ready)ob_hit(177,124,133,55,paused?"ob-dns-resume":"ob-dns-pause");
  }
  if(ob_code.n)ob_round(61,187,198,198,10,"#ffffff");
  else ob_text(10,270,300,15,"amber center",L("QR unavailable · Tap Extend","二维码暂不可用 · 点延长重试"));
  ob_text(10,389,300,15,"center head",L("Scan for rules & exceptions","扫码设置规则与白名单"));
  ob_text(10,411,300,12,"soft fine center",L("Connect to this hotspot first","请先连接本机热点，再扫码登录"));
}
static void ob_paint_code(void) {
  int n=ob_code.n;if(!n)return;
  int dns=ob_dns_sheet(),size=dns?190:250,cy=dns?286:206;
  int step=size/(n+8),x0=160-n*step/2,y0=cy-n*step/2;
  html_view_fill_rect(160-size/2,cy-size/2,size,size,255,255,255,255);
  for(int y=0;y<n;y++)for(int x=0;x<n;x++)if(ob_code.bits[y*n+x]=='1')
    html_view_fill_rect(x0+x*step,y0+y*step,step,step,0,0,0,255);
}
static void ob_share(void) {
  int k=ob_code.kind,left=ob_code_left(monotonic_ms());
  if(ob_dns_sheet()){ob_dns(left);return;}
  char sub[96];
  const char *titles[]={"Wi-Fi 2.4 GHz","Wi-Fi 5 GHz",L("SMS inbox","短信收发"),L("Tools","监控与定时"),L("SIM & APN","SIM 与 APN"),L("Guest Wi-Fi","访客 Wi-Fi"),L("DNS shield","广告拦截")};
  const char *refresh[]={"ob-5g","ob-2g","ob-sms-qr","ob-plus","ob-apn","ob-guest-qr","ob-shield"};
  int other_band_on=k==0?data.toolbox.wifi_5g_on:k==1?data.toolbox.wifi_2g_on:1;
  const char *pill=k<2?(other_band_on?(k?"2.4 GHz ›":"5 GHz ›"):NULL):L("Extend","延长时间");
  ob_title(titles[k],pill,pill?refresh[k]:NULL);
  if(ob_code.n)ob_round(30,76,260,260,10,"#ffffff");
  else ob_text(10,189,300,16,"amber center",L("Unavailable · Check settings","暂不可用 · 请检查开关与隐私设置"));
  ob_panel(10,348,300,79,"quiet");
  ob_text(15,357,290,15,"center head",k<2?L("Scan to join Wi-Fi","相机扫码连接热点"):k==5?L("Scan to join Guest Wi-Fi","扫码连接访客热点"):k==2?L("Scan to read or reply","手机扫码查看、回复或新建短信"):k==6?L("Manage rules or pause filtering","扫码管理规则、放行或暂停拦截"):k==4?L("Open APN settings","扫码管理换卡自动切换与 APN"):L("Usage, limits & schedules","用量排行、访客限速与定时任务"));
  if(k<2||k==5)snprintf(sub,sizeof(sub),L("Contains Wi-Fi key · Hides in %ds","含热点凭据 · %d 秒或熄屏后隐藏"),left);
  else snprintf(sub,sizeof(sub),L("Join hotspot first · Hides in %ds","请先连本机热点 · %d 秒后隐藏"),left);
  ob_text(15,382,290,12,"soft fine center",sub);
  ob_round(24,412,272,4,2,"#2d3547");
  if(left>0)ob_round(24,412,4+(268*left)/45,4,2,left<=10?"#ffd188":"#72baff");
}
static void ob_shortcut(int x,int y,const char *label,const char *id,unsigned color) {
  ob_panel(x,y,147,53,"compact");
  if(id)ob_symbol_at(x+21,y+26,!strcmp(id,"ob-sms")?OI_MAIL:OI_QR,color);
  else ob_round(x+17,y+22,8,8,4,"#536780");
  ob_text(x+36,y+16,108,14,id?"head":"dim",label);if(id)ob_hit(x,y,147,53,id);
}
