// Builds a littlefs 1 image as the nRF52 core's InternalFS made it (128-byte
// blocks, 224 of them): mkv1 <out.bin> then lines on stdin: "d <path>" or
// "f <path> <hexfile>".
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lfs.h"
#define BS 128
#define BC 224
static uint8_t img[BS*BC];
static int rd(const struct lfs_config *c, lfs_block_t b, lfs_off_t o, void *buf, lfs_size_t n){memcpy(buf,img+b*BS+o,n);return 0;}
static int pr(const struct lfs_config *c, lfs_block_t b, lfs_off_t o, const void *buf, lfs_size_t n){
  const uint8_t* s=buf; for(lfs_size_t i=0;i<n;i++){ img[b*BS+o+i] &= s[i]; } return 0;}   // NOR: 1->0 only
static int er(const struct lfs_config *c, lfs_block_t b){memset(img+b*BS,0xff,BS);return 0;}
static int sy(const struct lfs_config *c){return 0;}
static uint8_t rb[BS], pb[BS], lb[BC/8], fb[BS];
int main(int argc,char**argv){
  memset(img,0xff,sizeof img);
  struct lfs_config cfg={0};
  cfg.read=rd;cfg.prog=pr;cfg.erase=er;cfg.sync=sy;
  cfg.read_size=BS;cfg.prog_size=BS;cfg.block_size=BS;cfg.block_count=BC;cfg.lookahead=128;
  cfg.read_buffer=rb;cfg.prog_buffer=pb;cfg.lookahead_buffer=lb;cfg.file_buffer=fb;
  lfs_t lfs;
  if(lfs_format(&lfs,&cfg)||lfs_mount(&lfs,&cfg)){fprintf(stderr,"format/mount\n");return 1;}
  char line[512];
  while(fgets(line,sizeof line,stdin)){
    char kind, path[256], hex[256]={0};
    if(sscanf(line,"%c %255s %255s",&kind,path,hex)<2) continue;
    if(kind=='d'){ int e=lfs_mkdir(&lfs,path); if(e&&e!=LFS_ERR_EXIST){fprintf(stderr,"mkdir %s %d\n",path,e);return 1;} }
    else { FILE* h=fopen(hex,"rb"); uint8_t data[8192]; size_t n=fread(data,1,sizeof data,h); fclose(h);
      lfs_file_t f; int e=lfs_file_open(&lfs,&f,path,LFS_O_WRONLY|LFS_O_CREAT|LFS_O_TRUNC);
      if(e){fprintf(stderr,"open %s %d\n",path,e);return 1;}
      if(lfs_file_write(&lfs,&f,data,n)!=(lfs_ssize_t)n){fprintf(stderr,"write %s\n",path);return 1;}
      lfs_file_close(&lfs,&f); }
  }
  lfs_unmount(&lfs);
  FILE* o=fopen(argv[1],"wb"); fwrite(img,1,sizeof img,o); fclose(o); return 0;
}
