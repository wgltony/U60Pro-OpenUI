/* SPDX-License-Identifier: GPL-3.0-or-later
 * Tabular instrument type with chamfered joints. Width is proportional only
 * for punctuation. Rasterize at the actual output size (no bitmap scaling). */
static float ob_digit_advance(char c) {return c=='.'?.24f:.70f;}
static void ob_digits(int cx,int cy,int width,int height,const char *value,unsigned color) {
  static const unsigned char strokes[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
  float em=0;
  for(const char *s=value;*s;s++)em+=ob_digit_advance(*s);
  if(!em)return;
  float h=fminf(height,width/em),left=cx-h*em*.5f,top=cy-h*.5f;
  for(;*value;value++) {
    float w=ob_digit_advance(*value)*h;
    int dot=*value=='.';
    unsigned mask=(*value>='0'&&*value<='9')?strokes[*value-'0']:0x40;
    for(int y=(int)top-1;y<=top+h+1;y++)for(int x=(int)left-1;x<=left+w+1;x++) {
      float v=(y+.5f-top)/h,u=(x+.5f-left)/h-.055f*(.5f-v),distance=1.f;
      if(dot)distance=hypotf(u-.12f,v-.93f)-.067f;
      else {
        /* The three horizontals and four uprights share mitred end caps. */
        static const float joints[7][2]={{.35f,.056f},{.58f,.278f},{.58f,.722f},{.35f,.944f},
                                         {.12f,.722f},{.12f,.278f},{.35f,.5f}};
        for(int k=0;k<7;k++)if(mask&(1<<k)) {
          float dx=fabsf(u-joints[k][0]),dy=fabsf(v-joints[k][1]);
          int horiz=k==0||k==3||k==6;
          float d=fmaxf((horiz?dy:dx)-.054f,(dx+dy-(horiz?.214f:.206f))*.7071f);
          distance=fminf(distance,d);
        }
      }
      float alpha=.5f-distance*h;
      if(alpha>0)html_view_fill_rect(x,y,1,1,OB_RGB(color),(int)(255*fminf(1,alpha)));
    }
    left+=w;
  }
}
