/* SPDX-License-Identifier: GPL-3.0-or-later
 * Native, antialiased glyphs shared by the dock and Earth dashboard tiles. */
enum ob_icon { OI_SUN, OI_POWER, OI_RADIO, OI_MAIL, OI_THERM, OI_CLOCK, OI_RELAY, OI_LINK, OI_SIM, OI_STATS,
               OI_HOME, OI_DIAL, OI_CELL, OI_DEVICES, OI_ROUTES, OI_CONTROL, OI_QR, OI_SHIELD };
struct ob_symbol {int x,y,kind;unsigned rgb;};
static struct ob_symbol ob_icons[16];
static int ob_icon_count;
static void ob_symbol_at(int x,int y,int kind,unsigned rgb) {
  if(ob_icon_count<(int)(sizeof(ob_icons)/sizeof(*ob_icons)))ob_icons[ob_icon_count++]=(struct ob_symbol){x,y,kind,rgb};
}
static void ob_icon(int x,int y,int kind) {
  static const unsigned tone[]={0xffce7a,0x59f4c2,0x60dfff,0xc1a4ff,0xff9e82,0x71caff,0x50e4e1,0xb6a4ff,0x76e6ef,0x65e6e3};
  static const char *bg[]={"#37281c","#0a3234","#092b46","#281e49","#39202b","#102b4b","#103344","#201e46","#113549","#0d3140"};
  ob_round(x,y,28,28,8,bg[kind]);
  ob_symbol_at(x+14,y+14,kind,tone[kind]);
}
/* Compact envelope glyph inside the top status bar unread badge. */
static void ob_sms_icon(int cx,int cy) {
  for(int j=-5;j<=5;j++)for(int l=-6;l<=6;l++) {
    float u=l+.5f,v=j+.5f,a=0;
#define ST(x0,y0,x1,y1) a=fmaxf(a,orbit_cover(u,v,x0,y0,x1,y1,.68f))
    ST(-5,-3.5f,5,-3.5f);ST(-5,3.5f,5,3.5f);ST(-5,-3,-5,3);ST(5,-3,5,3);
    ST(-4.5f,-2.5f,0,0.8f);ST(4.5f,-2.5f,0,0.8f);
#undef ST
    if(a>0)html_view_fill_rect(cx+l,cy+j,1,1,255,209,136,(int)(255*fminf(a,1)));
  }
}
/* Repainting a cached page must not enqueue the dock twice. */
static void ob_icon_paint(void) {
  static const int dock[OB_COUNT]={OI_HOME,OI_DIAL,OI_CELL,OI_DEVICES,OI_ROUTES,OI_CONTROL};
  for(int i=-OB_COUNT;i<ob_icon_count;i++) {
    int tab=i+OB_COUNT;
    struct ob_symbol icon=i<0?(struct ob_symbol){ob_tab_x(tab),449,dock[tab],tab==orbit_tab?ob_palette()->down:0x97adc9}:ob_icons[i];
    int x=icon.x,y=icon.y,k=icon.kind;
    for(int j=-10;j<=10;j++)for(int l=-10;l<=10;l++) {
      float u=l+.5f,v=j+.5f,d=hypotf(u,v),a=0;
#define STROKE(x0,y0,x1,y1) a=fmaxf(a,orbit_cover(u,v,x0,y0,x1,y1,.86f))
#define LOOP(r) a=fmaxf(a,1.32f-fabsf(d-r))
#define NODE(cx,cy,r) a=fmaxf(a,1.25f-fabsf(hypotf(u-(cx),v-(cy))-(r)))
#define BOX(x0,y0,x1,y1) do {STROKE(x0,y0,x1,y0);STROKE(x1,y0,x1,y1);STROKE(x1,y1,x0,y1);STROKE(x0,y1,x0,y0);} while(0)
      switch(k) {
      case OI_HOME:
        STROKE(-8,-1,0,-8);STROKE(0,-8,8,-1);STROKE(-6,-2,-6,7);STROKE(6,-2,6,7);STROKE(-6,7,6,7);STROKE(0,3,0,7);break;
      case OI_DIAL:
        if(v<5)NODE(0,1,8);
        STROKE(-6,5,-5,5);STROKE(5,5,6,5);STROKE(0,1,4,-3);a=fmaxf(a,2.2f-hypotf(u,v-1));break;
      case OI_CELL:
        if(fabsf(u)>fabsf(v+2)*.92f){NODE(0,-2,8);NODE(0,-2,4.5f);}
        STROKE(0,-2,-3,7);STROKE(0,-2,3,7);STROKE(-2,5,2,5);a=fmaxf(a,2.1f-hypotf(u,v+2));break;
      case OI_DEVICES:
        STROKE(-8,-6,6,-6);STROKE(6,-6,6,-4);STROKE(-8,-6,-8,4);STROKE(-8,4,-1,4);STROKE(-4,4,-4,7);STROKE(-7,7,-1,7);BOX(2,-2,8,8);break;
      case OI_ROUTES:
        NODE(-6,0,2.4f);NODE(5,-6,2.4f);NODE(5,6,2.4f);STROKE(-4,-1,3,-5);STROKE(-4,1,3,5);break;
      case OI_CONTROL:
        NODE(-3,-5,2.4f);NODE(3,5,2.4f);STROKE(-8,-5,-6,-5);STROKE(0,-5,8,-5);STROKE(-8,5,0,5);STROKE(6,5,8,5);break;
      case OI_QR:
        BOX(-7,-7,-2,-2);BOX(2,-7,7,-2);BOX(-7,2,-2,7);STROKE(2,2,2,4);STROKE(5,2,7,2);STROKE(5,5,7,5);STROKE(3,7,3,7);STROKE(7,7,7,7);break;
      case OI_SHIELD:
        STROKE(0,-8,-7,-5);STROKE(0,-8,7,-5);STROKE(-7,-5,-6,3);STROKE(7,-5,6,3);STROKE(-6,3,0,8);STROKE(6,3,0,8);STROKE(-3,0,-1,2);STROKE(-1,2,3,-2);break;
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
#undef NODE
#undef BOX
      if(a>0)html_view_fill_rect(x+l,y+j,1,1,icon.rgb>>16,(icon.rgb>>8)&255,icon.rgb&255,(int)(255*fminf(a,1)));
    }
  }
}
