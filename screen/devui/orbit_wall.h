/* SPDX-License-Identifier: GPL-3.0-or-later
 * Agent writes fixed-size raw frames by atomic rename. Watch inode changes,
 * not the render loop; a missing, reset or truncated frame uses built-in Earth. */
static uint16_t ob_wall[2][W*H];
static int ob_wall_valid[2];
static unsigned ob_wall_rev;
#ifndef SCREEN_PREVIEW
static void ob_wall_update(void) {
  static const char *path[]={"/data/local/tmp/openui-devui/home.rgb565","/data/local/tmp/openui-devui/wake.rgb565"};
  static ino_t seen[2];
  for(int k=0;k<2;k++) {
    struct stat st;
    ino_t ino=!lstat(path[k],&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&st.st_size==(off_t)sizeof(ob_wall[k])?st.st_ino:0;
    if(ino==seen[k])continue;
    ob_wall_valid[k]=0;seen[k]=0;
    if(ino) {
      int fd=open(path[k],O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
      if(fd>=0) {
        if(!fstat(fd,&st)&&st.st_ino==ino&&read(fd,ob_wall[k],sizeof(ob_wall[k]))==(ssize_t)sizeof(ob_wall[k])) {
          ob_wall_valid[k]=1;seen[k]=ino;
        }
        close(fd);
      }
    }
    ob_wall_rev++;need_draw=1;
  }
}
#endif
