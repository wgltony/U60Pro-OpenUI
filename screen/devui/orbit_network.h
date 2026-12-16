/* SPDX-License-Identifier: GPL-3.0-or-later */
static void ob_network_week(void) {
  const struct orbit_live *v=&data.live;
  char s[56],num[36];
  ob_panel(10,319,300,111,"quiet");
  ob_volume(num,sizeof(num),v->has?v->cycle:-1);
  ob_text(22,328,63,13,"soft medium",L("Cycle","本期已用"));
  ob_fig_text(81,323,124,19,"",num,12);
  ob_text(193,327,104,13,"azure right medium",L("7 days  ›","近七日  ›"));
  long long peak=1;
  for(int i=0;i<7;i++)if(v->week[i]>peak)peak=v->week[i];
  for(int i=0;i<7;i++) {
    int x=25+39*i;
    long long d=v->has?v->week[i]:-1;
    if(d>=0) {
      int h=4+(int)(39.*d/peak);
      ob_round(x,399-h,24,h,h<8?2:5,i==6?"#46baff":"#677fa6");
      if(i==6&&h>=13)ob_round(x+2,400-h,20,3,2,"#8cddff");
    } else ob_round(x+4,396,16,2,1,"#505c73");
    if(i==6)strcpy(s,L("Now","今天"));else snprintf(s,sizeof(s),"−%d",6-i);
    ob_text(x-7,403,38,12,i==6?"center head ice":"center soft",s);
  }
  ob_hit(10,319,300,111,"ob-week");
}
static void ob_radio(void) {
  const struct toolbox_info *h=&data.toolbox;
  char str[104],band[24];
  ob_title(L("Cellular","蜂窝网络"),NULL,NULL);
  ob_pill(33,ob_cell_ok()?"mint head":ob_cell_bad()?"amber head":"soft",ob_cell_ok()?"#5bf6b9":ob_cell_bad()?"#ffc064":"#9cabc3",ob_service());
  for(int i=0;i<2;i++) {
    int x=10+i*153;
    long long v=h->has&&!stale()&&h->sim!=0?(i?h->sinr:h->rsrp):NO_FIGURE;
    int q=ob_quality(v,i);
    const char *color=q>=3?"#6cf0bd":q==2?"#ffd188":"#ff927c";
    const char *cls=q>=3?"mint":q==2?"amber":q?"coral":"soft";
    ob_panel(x,68,147,78,"");ob_text(x+11,77,77,13,"medium",i?L("SINR","信噪比"):L("RSRP","信号强度"));
    if(q) {
      ob_round(x+88,76,49,21,10,q>=3?"#0b3933":q==2?"#3f301c":"#47232a");
      ob_text(x+89,77,47,12,q>=3?"mint center head":q==2?"amber center head":"coral center head",q>=3?L("Good","良好"):q==2?L("Fair","一般"):L("Weak","较弱"));
      snprintf(str,sizeof(str),"%lld",v);
    } else strcpy(str,"--");
    ob_fig(x+10,100,101,29,cls,str,q?(i?"dB":"dBm"):"",12);
    ob_bars(x+115,128,4,q,color);
  }
  const char *labels[]={L("SIM / APN","SIM / APN"),L("Compare","摆位对比"),reachable(SIGNAL_PAGE)?L("Bands","频段设置"):L("Check","网络检查")};
  const char *ids[]={"ob-sim","ob-compare",reachable(SIGNAL_PAGE)?"signal":"ob-health"};
  for(int i=0;i<3;i++) {
    int x=10+i*102;
    ob_panel(x,152,96,49,!i&&ob_cell_bad()?"sky":"compact");
    ob_text(x+3,165,90,14,!i?"center head ice":"center head",labels[i]);
    ob_hit(x,152,96,49,ids[i]);
  }
  ob_panel(10,207,300,106,"");
  const char *label[]={L("Provider / mode","运营商 / 制式"),L("Band / width","频段 / 带宽"),L("Channel / PCI","信道 / PCI"),"RSRQ"};
  for(int i=0;i<4;i++) {
    int x=22+i%2*144,y=213+i/2*48;
    ob_text(x,y,130,12,"soft medium",label[i]);
    if(!h->has||stale()||h->sim==0||!*h->radio)strcpy(str,"--");
    else if(i==0)snprintf(str,sizeof(str),"%s  ·  %s",ob_value(h->carrier),h->radio);
    else if(i==1&&h->width_mhz)snprintf(str,sizeof(str),"%s  ·  %d MHz",ob_band(band,sizeof(band)),h->width_mhz);
    else if(i==1)snprintf(str,sizeof(str),"%s",ob_band(band,sizeof(band)));
    else if(i==2&&h->channel)snprintf(str,sizeof(str),"%llu  /  %s",h->channel,ob_value(h->pci));
    else if(i==2)snprintf(str,sizeof(str),"--  /  %s",ob_value(h->pci));
    else if(i==3&&h->rsrq!=NO_FIGURE)snprintf(str,sizeof(str),"%lld dB",h->rsrq);
    else snprintf(str,sizeof(str),"%s",i?"--":ob_value(h->carrier));
    ob_text(x,y+18,137,15,"head",str);
  }
  ob_hit(10,207,300,106,"ob-cell-info");
  ob_network_week();
}
