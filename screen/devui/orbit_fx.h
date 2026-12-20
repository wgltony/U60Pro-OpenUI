/* SPDX-License-Identifier: GPL-3.0-or-later
 * RGB565 accent layer. The pristine page stays in pixels; only paint into the
 * back buffer. Never relayout HTML or redraw a previous page for animation. */
#define OB_RING_Y 202
#define OB_RING_R 31.5f
static int ob_sweep_paint(struct drm_buf *,long long,int);
static unsigned ob_tint(int tint) {
  if(tint==1)return ob_palette()->down;
  if(tint==2)return ob_palette()->up;
  return tint==0?0x58f6c6:tint==3?0xffb056:0xff6e74;
}
static void ob_halo(struct drm_buf *b,float x,float y,int tint,float power,int radius,int core) {
  const int rgb[]={OB_RGB(ob_tint(tint))};
  int x0=(int)x-radius,x1=(int)x+radius,y0=(int)y-radius,y1=(int)y+radius;
  for(int j=y0<0?0:y0;j<=y1&&j<H;j++) {
    uint16_t *row=(uint16_t *)((uint8_t *)b->map+j*b->pitch);
    for(int i=x0<0?0:x0;i<=x1&&i<W;i++) {
      float dx=x-i,dy=y-j,d2=dx*dx+dy*dy;
      if(d2>=radius*radius)continue;
      float w=1.f-d2/(radius*radius);
      float glow=w*w*w*power,white=core&&d2<9?(1.f-d2/9.f)*power:0;
      uint16_t v=row[i];
      int r=(v>>11)+(int)(rgb[0]*glow/8+white*34+.5f);
      int g=((v>>5)&63)+(int)(rgb[1]*glow/4+white*65+.5f);
      int a=(v&31)+(int)(rgb[2]*glow/8+white*33+.5f);
      row[i]=(uint16_t)(((r>31?31:r)<<11)|((g>63?63:g)<<5)|(a>31?31:a));
    }
  }
}
static int ob_ring_color(int i,int level) {
  if(i==0&&level<=20)return 4;
  if(i==1&&level<=52)return level<=28?4:3;
  if(i==2&&(ob_percent()>=80||(ob_percent()<0&&data.temperature>=450)))return 3;
  return i;
}
static void ob_rings(void) {
  for(int i=0;i<3;i++) {
    int level=ob_meter(i),cx=59+i*101;
    const int rgb[]={OB_RGB(ob_tint(ob_ring_color(i,level)))};
    ob_ticks(cx,OB_RING_Y,38.f,0,OB_TAU*23/24,23,6,-1.f);
    float end=level*.01f*OB_TAU,ex=sinf(end)*OB_RING_R,ey=-cosf(end)*OB_RING_R;
    for(int y=-37;y<=37;y++)for(int x=-37;x<=37;x++) {
      float d=fabsf(sqrtf((float)(x*x+y*y))-OB_RING_R);
      if(d>5.f)continue;
      float a=atan2f((float)x,(float)-y);
      if(a<0)a+=OB_TAU;
      float delta=a<=end?d:fminf(hypotf(x-ex,y-ey),hypotf(x,y+OB_RING_R));
      float fill=level>0?fminf(1.f,2.75f-delta):0;
      if(d<2.6f)html_view_fill_rect(cx+x,OB_RING_Y+y,1,1,140,164,211,(int)(90*fminf(1.f,2.6f-d)));
      if(fill>0) {
        /* Smooth out the 12 o'clock seam when a ring reaches 100%. */
        float frac=end>0.01f?fminf(1.f,a/end):1.f;
        float value=level>=98?(0.78f+0.22f*sinf(frac*3.14159265f)):(.57f+.43f*frac);
        html_view_fill_rect(cx+x,OB_RING_Y+y,1,1,(int)(rgb[0]*value),(int)(rgb[1]*value),(int)(rgb[2]*value),(int)(255*fill));
      } else if(level>0&&delta<5.f)html_view_fill_rect(cx+x,OB_RING_Y+y,1,1,rgb[0],rgb[1],rgb[2],(int)((5.f-delta)*10));
    }
  }
}
/* One short sweep on wake / page change, then settle. Real data is always
 * readable at its final value, never interpolated. Motion can't extend idle. */
static struct ob_fx_timer { int key,finished;long long since,due; } ob_fx;
static int ob_fx_key(void) {
  if(!screen_awake||!orbit_active()||ob_gate()||orbit_sheet||orbit_night||stale())return 0;
  return orbit_glance?1:2+orbit_tab;
}
static int ob_reduce_motion(void) {
  return (data.live.flags&64)||!strcmp(data.extras.profile,"eco")||
    (data.battery>=0&&data.battery<=20&&data.charging!=1)||data.temperature>=430;
}
/* One slow 5 px excursion across the native 704-row image. Only exposed
 * wallpaper pixels move: the overlay and the interaction map stay fixed. */
static void ob_drift(struct drm_buf *b,float time) {
  int wake=orbit_glance;
  if(ob_wall_valid[wake]||(!wake&&orbit_tab!=OB_HOME))return;
  int crop=wake?0:224;
  float dy=2.5f*(1.f-cosf(time*OB_TAU/6.f));
  int step=(int)dy,mix=(int)((dy-step)*32),dir=wake?1:-1;
  for(int y=wake?265:32;y<(wake?428:134);y++) {
    uint16_t *row=(uint16_t*)((uint8_t*)b->map+y*b->pitch);
    const uint16_t *src=earth_pixels+(crop+y)*W;
    for(int x=wake?128:126;x<W;x++)if(row[x]==src[x]) {
      int index=x+dir*step*W;
      unsigned a=src[index],d=src[index+dir*W];
      unsigned rb=((a&0xf81f)*(32-mix)+(d&0xf81f)*mix)>>5;
      unsigned g=((a&0x7e0)*(32-mix)+(d&0x7e0)*mix)>>5;
      row[x]=(rb&0xf81f)|(g&0x7e0);
    }
  }
  static const int stars[][2]={{48,64},{267,97},{30,143},{291,149},{116,157},{206,141},
                               {145,41},{183,71},{132,69},{201,83},{113,36},{159,119}};
  for(int i=wake?0:6;i<(wake?6:12);i++) {
    int x=stars[i][0],y=stars[i][1];
    uint16_t *row=(uint16_t*)((uint8_t*)b->map+y*b->pitch);
    if(row[x]!=earth_pixels[(crop+y)*W+x])continue;
    float phase=.5f+.5f*sinf(time*3.f+i*2.1f);
    ob_halo(b,x,y,1,.46f*phase*phase*sinf(time*OB_TAU/12.f),4,1);
  }
}
static int ob_fx_due(long long now) {
  int key=ob_fx_key();
  if(!key||key!=ob_fx.key||!drawn_valid||ob_reduce_motion())return 0;
  return !ob_fx.finished&&now>=ob_fx.due;
}
/* A short glint along the glass edge. Restrict to the 6 px gutter,
 * outside the label and icon bounds, then release the animation timer. */
static void ob_glint(struct drm_buf *b,float sec,int y,int left,int width) {
  if(sec<=0.f||sec>=1.25f)return;
  float u=sec/1.25f,fade=sinf(u*OB_TAU*.5f);
  int cx=left+(int)(width*u*u*(3.f-2.f*u));
  for(int i=-8;i<=8;i++) {
    int x=cx+i*4;
    if(x<left||x>=left+width)continue;
    ob_halo(b,x,y,1,fade*(.28f-.030f*abs(i)),5,i==0);
  }
}
static void ob_fx_paint(struct drm_buf *b,long long now) {
  int key=ob_fx_key();
  int changed=key!=ob_fx.key;
  if(!key||changed)ob_fx=(struct ob_fx_timer){.key=key,.since=now};
  if(!key)return;
  int reduced=ob_reduce_motion();
  float time=(float)(now-ob_fx.since)*.001f;
  int settled=reduced||time>=6.f;
  int sweep=0;
  if(!orbit_glance&&orbit_tab==OB_DIAL) {
    if(changed)ob_sweep_paint(b,now,0);
    sweep=ob_sweep_paint(b,now,!reduced);
  }
  ob_fx.finished=settled&&!sweep;
  ob_fx.due=now+(sweep?50:time<1.2f?80:150);
  if(!settled)ob_drift(b,time);
  float pulse=settled?0:sinf(OB_TAU*time/2.f);
  if(!settled) {
    if(orbit_glance)ob_glint(b,time,278,29,260);
    else if(orbit_tab==OB_HOME)ob_glint(b,time,134,28,264);
    else ob_glint(b,time,435,9,302);
  }
  if(orbit_glance) {
    for(int i=0;i<3;i++) {
      int m=ob_meter(i);if(m<=0)continue;
      float a=OB_TAU*m/100.f;int color=ob_ring_color(i,m);
      int cx=59+i*101;
      float p=reduced?1:fminf(1.f,time/(.9f+i*.13f));
      float theta=a*(1.f-(1.f-p)*(1.f-p));
      if(!settled&&p<1.f)for(int n=1;n<=5;n++) {
        float trail=theta-n*.12f;
        if(trail>0)ob_halo(b,cx+OB_RING_R*sinf(trail),OB_RING_Y-OB_RING_R*cosf(trail),color,(6-n)*.046f*(1-p*p),10,0);
      }
      ob_halo(b,cx+OB_RING_R*sinf(theta),OB_RING_Y-OB_RING_R*cosf(theta),color,.68f+.27f*pulse,16,1);
    }
    ob_halo(b,160,464,1,.15f+.12f*pulse,17,0);
    if(!ob_wall_valid[1])ob_halo(b,291,280,1,.14f+.08f*pulse,29,0);
  } else {
    ob_halo(b,ob_tab_x(orbit_tab),438,1,.18f+.10f*pulse,17,0);
    if(orbit_tab==OB_HOME&&strstr(html,"<!--plot:"))
      for(int k=0;k<2;k++)ob_halo(b,296,ob_plot_y[k],k?2:1,.42f+(k?-.16f:.16f)*pulse,12,1);
  }
}
