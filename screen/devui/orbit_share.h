/* SPDX-License-Identifier: GPL-3.0-or-later
 * Private, requested matrix only. Never interpolate it in HTML (also cached). */
static int exchange(const char *,char *,size_t);
static struct {int kind,n;long long until;char bits[77*77];} ob_code;
static void ob_close_code(void) {
  relay_wipe(&ob_code,sizeof(ob_code));
  if(orbit_sheet==OB_SHARE){orbit_sheet=0;need_draw=1;}
}
static int ob_decode(const char *s) {
  if(strncmp(s,"Q ",2)||strlen(s)<6||s[4]!=' '||s[2]<'2'||s[2]>'7'||s[3]<'0'||s[3]>'9')return 0;
  int n=10*(s[2]-'0')+s[3]-'0';s+=5;
  if(n<21||n>77||(n-21)%4||strspn(s,"01")!=(size_t)n*n||strcmp(s+n*n,"\n"))return 0;
  ob_code.n=n;memcpy(ob_code.bits,s,(size_t)n*n);return 1;
}
static void ob_open_code(int kind) {
  static const char *req[]={"share 2g\n","share 5g\n","share sms\n","share plus\n","share apn\n"};
  ob_close_code();
  if(kind<0||kind>4||(kind<2&&(!reachable(WIFI_PAGE)||orbit_privacy)))return;
  orbit_sheet=OB_SHARE;ob_code.kind=kind;ob_code.until=monotonic_ms()+45000;
  char reply[6016];
  if(!exchange(req[kind],reply,sizeof(reply)))ob_decode(reply);
  relay_wipe(reply,sizeof(reply));need_draw=1;
}
static void ob_code_tick(long long now) {
  if(orbit_sheet==OB_SHARE&&(!orbit_active()||now>=ob_code.until||(ob_code.kind<2&&(orbit_privacy||!reachable(WIFI_PAGE)))))ob_close_code();
}
static void ob_paint_code(void) {
  int n=ob_code.n;if(!n)return;
  int step=250/(n+8),x0=160-n*step/2,y0=208-n*step/2;
  html_view_fill_rect(35,83,250,250,255,255,255,255);
  for(int y=0;y<n;y++)for(int x=0;x<n;x++)if(ob_code.bits[y*n+x]=='1')
    html_view_fill_rect(x0+x*step,y0+y*step,step,step,0,0,0,255);
}
static void ob_share(void) {
  int k=ob_code.kind;
  const char *titles[]={"Wi-Fi   2.4 GHz","Wi-Fi   5 GHz",L("SMS inbox","短信收发"),L("Tools","监控与定时"),L("SIM & APN","SIM 与 APN")};
  const char *refresh[]={"ob-5g","ob-2g","ob-sms","ob-plus","ob-apn"};
  ob_title(titles[k],k<2?(k?"2.4 GHz  ›":"5 GHz  ›"):L("Refresh","刷新"),refresh[k]);
  if(ob_code.n)ob_round(30,78,260,260,10,"#ffffff");
  else ob_text(10,189,300,16,"amber center",L("Unavailable · Check settings","暂不可用 · 请检查开关与隐私设置"));
  ob_panel(10,352,300,75,"quiet");
  ob_text(15,363,290,16,"center head",k<2?L("Scan to join Wi-Fi","相机扫码连接热点"):k==2?L("Scan to read or reply","手机扫码查看、回复或新建短信"):k==4?L("Open APN settings","扫码管理换卡自动切换与 APN"):L("Usage, limits & schedules","用量排行、访客限速与定时任务"));
  ob_text(15,390,290,13,"soft center",k<2?L("Contains Wi-Fi key · Hides in 45s","含热点凭据 · 45 秒或熄屏后隐藏"):L("Join this hotspot first · Sign in","请先连接本机热点 · 扫码后需要登录"));
}
static void ob_shortcut(int x,int y,const char *label,const char *id,const char *color) {
  ob_panel(x,y,147,53,"");ob_round(x+13,y+22,8,8,4,color);
  ob_text(x+28,y+16,115,15,"head",label);ob_hit(x,y,147,53,id);
}
