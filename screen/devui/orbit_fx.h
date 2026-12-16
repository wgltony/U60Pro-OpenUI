/* SPDX-License-Identifier: GPL-3.0-or-later
 * RGB565 accent layer. The pristine page stays in pixels; only paint into the
 * back buffer. Never relayout HTML or redraw a previous page for animation. */
#define OB_TAU 6.283185307f
#define OB_RING_Y 202
#define OB_RING_R 31.5f
static const int ob_rgb[][3]={{88,246,198},{75,196,255},{178,145,255},{255,176,86},{255,110,116}};
static void ob_halo(struct drm_buf *b,float x,float y,int tint,float power,int radius,int core) {
  const int *rgb=ob_rgb[tint];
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
  if(i==1&&level<=50)return level<=25?4:3;
  if(i==2&&ob_percent()>=80)return 3;
  return i;
}
static void ob_rings(void) {
  for(int i=0;i<3;i++) {
    int level=ob_meter(i),cx=59+i*101;
    const int *rgb=ob_rgb[ob_ring_color(i,level)];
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
        float value=.57f+.43f*fminf(1.f,a/end);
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
static int ob_fx_due(long long now) {
  int key=ob_fx_key();
  if(!key||key!=ob_fx.key||!drawn_valid||(data.live.flags&64))return 0;
  return !ob_fx.finished&&now>=ob_fx.due;
}
static void ob_fx_paint(struct drm_buf *b,long long now) {
  int key=ob_fx_key();
  if(!key||key!=ob_fx.key)ob_fx=(struct ob_fx_timer){.key=key,.since=now};
  if(!key)return;
  int reduced=data.live.flags&64;
  float time=(float)(now-ob_fx.since)*.001f;
  ob_fx.finished=reduced||time>=6.f;
  ob_fx.due=now+(time<1.2f?80:150);
  float pulse=ob_fx.finished?0:sinf(OB_TAU*time/2.f);
  if(orbit_glance) {
    for(int i=0;i<3;i++) {
      int m=ob_meter(i);if(m<=0)continue;
      float a=OB_TAU*m/100.f;int color=ob_ring_color(i,m);
      int cx=59+i*101;
      float p=reduced?1:fminf(1.f,time/(.9f+i*.13f));
      float theta=a*(1.f-(1.f-p)*(1.f-p));
      ob_halo(b,cx+OB_RING_R*sinf(theta),OB_RING_Y-OB_RING_R*cosf(theta),color,.68f+.27f*pulse,16,1);
    }
    ob_halo(b,160,457,1,.17f+.12f*pulse,20,0);
  } else {
    ob_halo(b,123+orbit_tab*19,457,1,.30f+.14f*pulse,16,0);
    if(orbit_tab==OB_HOME&&strstr(html,"<!--plot:"))
      for(int k=0;k<2;k++)ob_halo(b,296,ob_plot_y[k],k?3:1,.42f+(k?-.16f:.16f)*pulse,12,1);
  }
}
