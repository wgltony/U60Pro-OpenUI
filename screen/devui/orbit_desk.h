/* SPDX-License-Identifier: GPL-3.0-or-later
 * Read-only 480 x 320 instrument board. Never change QPIC orientation, power
 * policy or the agent's scene profile. Rotation happens before rotate_frame. */
static int ob_desk_flip,ob_desk_from;
static int ob_is_desk(void) {
  return orbit_active()&&!ob_gate()&&!orbit_glance&&orbit_sheet==OB_DESK;
}
static void ob_desk_coords(int *x,int *y) {
  int px=*x,py=*y;
  *x=ob_desk_flip?H-1-py:py;
  *y=ob_desk_flip?px:W-1-px;
}
static void ob_desk(void) {
  const struct orbit_live *v=&data.live;
  int fresh=v->has&&!stale(),relay=orbit_relay();
  char s[96],num[40];
  add("<!--desk:%d-->",ob_desk_flip);
  ob_text(15,12,64,19,"clock",fresh&&v->clock[0]?v->clock:"--:--");
  const char *state=!fresh?L("Updating","数据更新中"):relay?(data.uplink.state=='g'?L("Wi-Fi · Sign in","中继待认证"):L("Wi-Fi relay","无线中继")):
    ob_cell_bad()?ob_service():v->fallback>=0?L("Mobile fallback","已回退蜂窝"):ob_matched()?ob_rat():L("Waiting for data","等待网络数据");
  int warn=!ob_matched()||(relay?data.uplink.state=='g':v->fallback>=0);
  ob_round(85,22,7,7,3,warn?"#ffb66e":"#71efbd");
  ob_text(100,14,145,15,warn?"amber head":"head",state);
  if(fresh&&data.battery>=0)snprintf(s,sizeof(s),"%s%d%%",data.charging==1?"+":"",data.battery);else strcpy(s,"--");
  ob_text(245,14,54,15,"right head",s);
  for(int i=0;i<2;i++) {
    int x=311+i*81;
    ob_panel(x,7,76,37,"quiet");
    ob_text(x+2,15,72,14,"center head",i?L("‹ Back","‹ 返回"):L("Rotate","旋转"));
    ob_hit(x-2,0,80,50,i?"ob-back":"ob-flip");
  }
  for(int k=0;k<2;k++) {
    int x=10+234*k;
    struct ob_dial_series series=ob_dial_read(k);
    const char *unit=ob_rate_parts(series.now,num,sizeof(num));
    ob_panel(x,52,226,189,"scope");
    ob_text(x+15,62,122,16,k?"lilac head":"ice head",k?L("↑ Upload","↑ 上传"):L("↓ Download","↓ 下载"));
    ob_text(x+138,62,73,16,"right medium",unit);
    if(ob_style.plain) {
      int size=62;while(size>22&&html_view_text_width_px(num,size)>190)size-=2;
      ob_text(x+8,88+(62-size)/2,210,size,"clock center",num);
    }
    add("<!--desk-rate:%lld:%d:",series.now,series.slots);
    for(int i=0;i<series.n;i++)add("%u,",series.points[i]);
    add("-->");
    unit=ob_rate_parts(series.peak,num,sizeof(num));
    if(series.n>=2)snprintf(s,sizeof(s),L("60s peak   %s %s","60 秒峰值   %s %s"),num,unit);
    else strcpy(s,L("Waiting for samples","等待速率样本"));
    ob_text(x+10,211,206,13,"center soft medium",s);
  }
  ob_panel(10,248,460,63,"quiet");
  const char *labels[]={L("Mobile today","今日蜂窝"),L("Mobile cycle","本期蜂窝"),L("Wi-Fi clients","热点设备")};
  for(int i=0;i<3;i++) {
    int x=12+152*i;
    if(i)ob_round(x,259,1,41,0,"#34445c");
    ob_text(x+3,253,146,12,"center soft fine",labels[i]);
    if(i<2)ob_volume(s,sizeof(s),fresh?(i?v->cycle:v->today):-1);
    else if(!stale()&&data.toolbox.has)snprintf(s,sizeof(s),"%llu",data.toolbox.wifi_clients);
    else strcpy(s,"--");
    ob_fig_text(x+2,271,148,23,"center",s,13);
  }
}
static void ob_desk_plot(int up) {
  struct ob_dial_series s=ob_dial_read(up);
  int x=25+234*up;
  unsigned color=up?ob_palette()->up:ob_palette()->down;
  if(!ob_style.plain) {
    char num[40];ob_rate_parts(s.now,num,sizeof(num));
    ob_digits(x+98,122,193,56,num,0xf6fcff);
  }
  for(int i=0;i<3;i++)html_view_fill_rect(x,165+i*19,197,1,163,194,232,42);
  if(s.n<2)return;
  int px=0,py=0;
  for(int i=0;i<s.n;i++) {
    int tx=x+196*(s.slots-s.n+i)/(s.slots-1);
    int ty=203-(int)(38.*s.points[i]/(s.peak?s.peak:1));
    if(i) {
      for(int j=px;j<tx;j++) {
        int top=py+(ty-py)*(j-px)/(tx-px);
        if(top<203)html_view_fill_vgrad(j,top,1,204-top,OB_RGB(color),103,4);
      }
      orbit_line(px,py,tx,ty,OB_RGB(color));
    }
    px=tx;py=ty;
  }
  html_view_fill_rect(px-1,py-1,3,3,232,252,255,255);
}
static void ob_desk_render(uint16_t *out) {
  static uint16_t landscape[H*W];
  html_view_target_sized(landscape,H,W,H);
  if(orbit_night)memset(landscape,0,sizeof(landscape));
  else {
    const uint16_t *wall=ob_wall_valid[0]?ob_wall[0]:earth_pixels+112*W;
    for(int y=0;y<W;y++)for(int x=0;x<H;x++)landscape[y*H+x]=wall[x*W+y];
    html_view_fill_vgrad(0,0,H,W,1,6,15,170,32);
  }
  if(html_view_render_overlay(html)>=0){ob_desk_plot(0);ob_desk_plot(1);}
  html_view_target_end();
  for(int y=0;y<H;y++)for(int x=0;x<W;x++) {
    int lx=x,ly=y;ob_desk_coords(&lx,&ly);
    out[y*W+x]=landscape[ly*H+lx];
  }
}
