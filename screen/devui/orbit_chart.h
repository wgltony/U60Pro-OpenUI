/* SPDX-License-Identifier: GPL-3.0-or-later
 * Antialiased, shared-scale sparklines. Interpolate in screen space only;
 * missing samples are left blank on the left, never filled with zeros. */
#include <math.h>
#define OB_TAU 6.283185307f
static float orbit_cover(float,float,float,float,float,float,float);
/* Light calibration ticks; no angles are evaluated in the idle animation. */
static void ob_ticks(int cx,int cy,float radius,float start,float end,int steps,int major,float lit) {
  for(int i=0;i<=steps;i++) {
    float a=start+(end-start)*i/steps,dx=sinf(a),dy=-cosf(a);
    int big=i%major==0,on=(float)i/steps<=lit;
    float r=radius+(big?4:1.7f);
    int x0=(int)roundf(cx+dx*radius),y0=(int)roundf(cy+dy*radius);
    int x1=(int)roundf(cx+dx*r),y1=(int)roundf(cy+dy*r);
    for(int x=(x0<x1?x0:x1)-1;x<=(x0>x1?x0:x1)+1;x++)
      for(int y=(y0<y1?y0:y1)-1;y<=(y0>y1?y0:y1)+1;y++) {
        float cover=orbit_cover(x,y,cx+dx*radius,cy+dy*radius,cx+dx*r,cy+dy*r,big?.8f:.55f);
        if(cover>0)html_view_fill_rect(x,y,1,1,on?110:152,on?224:190,255,(int)(cover*(big?212:108)));
      }
  }
}
static void orbit_line(int x0,int y0,int x1,int y1,int r,int g,int b) {
  int dx=x1-x0,dy=y1-y0;
  float len2=(float)(dx*dx+dy*dy);
  if(!len2)return;
  for(int x=(x0<x1?x0:x1)-1;x<=(x0>x1?x0:x1)+1;x++)
    for(int y=(y0<y1?y0:y1)-1;y<=(y0>y1?y0:y1)+1;y++) {
      float t=((x-x0)*dx+(y-y0)*dy)/len2;
      if(t<0)t=0;
      if(t>1)t=1;
      float a=x-x0-dx*t,c=y-y0-dy*t,cover=1.48f-sqrtf(a*a+c*c);
      if(cover>0)html_view_fill_rect(x,y,1,1,r,g,b,cover>1?255:(int)(255*cover));
    }
}
/* Coverage of pixel centre (px,py) by a round-capped stroke of half-width `half`. */
static float orbit_cover(float px,float py,float x0,float y0,float x1,float y1,float half) {
  float dx=x1-x0,dy=y1-y0,len2=dx*dx+dy*dy,t=len2>0?((px-x0)*dx+(py-y0)*dy)/len2:0;
  if(t<0)t=0;
  if(t>1)t=1;
  float ex=px-x0-dx*t,ey=py-y0-dy*t,c=half+.5f-sqrtf(ex*ex+ey*ey);
  return c<0?0:c>1?1:c;
}
/* A small arrow, `h` px from tip to tail at centre x `cx`: shaft and an open head,
 * 1.6 px strokes. Each pixel takes the strongest of the three strokes, so the joins
 * do not double up. */
static void orbit_arrow(float cx,int top,int h,int up,int r,int g,int b) {
  float tip=up?top:top+h,tail=up?top+h:top,head=h*.42f,back=up?head:-head;
  for(int y=top-2;y<=top+h+2;y++)for(int x=(int)(cx-head)-2;x<=(int)(cx+head)+2;x++) {
    float px=x+.5f,py=y+.5f,c=orbit_cover(px,py,cx,tip,cx,tail,.8f),d;
    if((d=orbit_cover(px,py,cx,tip,cx-head,tip+back,.8f))>c)c=d;
    if((d=orbit_cover(px,py,cx,tip,cx+head,tip+back,.8f))>c)c=d;
    if(c>0)html_view_fill_rect(x,y,1,1,r,g,b,(int)(255*c+.5f));
  }
}
static int ob_plot_y[2];
static void orbit_plot(const struct speed_chart *c,int base,int height) {
  if(c->n<2)return;
  unsigned peak=50;
  for(int i=0;i<c->n;i++) {
    if(c->down[i]>peak)peak=c->down[i];
    if(c->up[i]>peak)peak=c->up[i];
  }
  /* Each vertical division is 1/8 of the history. No invented samples. */
  for(int i=0;i<=8;i++)html_view_fill_rect(24+i*34,base-height,1,height,126,188,241,i%2?28:50);
  for(int i=0;i<=2;i++)html_view_fill_rect(24,base-i*height/2,273,1,126,188,241,44);
  for(int k=0;k<2;k++) {
    unsigned color=k?ob_palette()->up:ob_palette()->down;
    int px=0,py=0,r=color>>16,g=(color>>8)&255,blue=color&255;
    for(int i=0;i<c->n;i++) {
      int x=24+272*(CHART_POINTS-c->n+i)/(CHART_POINTS-1);
      int y=base-(int)((double)(k?c->up[i]:c->down[i])*height/peak);
      if(i&&!k)for(int u=px;u<x;u++) {
        int top=py+(y-py)*(u-px)/(x-px);
        if(top<base)html_view_fill_vgrad(u,top,1,base-top,r,g,blue,95,5);
      }
      if(i)orbit_line(px,py,x,y,r,g,blue);
      px=x;py=y;
    }
    ob_plot_y[k]=py;
    for(int x=-3;x<=3;x++)for(int y=-3;y<=3;y++) {
      int d=x*x+y*y;
      if(d<=10)html_view_fill_rect(px+x,py+y,1,1,d<4?255:r,d<4?255:g,d<4?255:blue,255);
    }
  }
}
