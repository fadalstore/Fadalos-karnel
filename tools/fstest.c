
#include <stdio.h>
#include <fadal/kernel.h>
#include <fadal/fs.h>
int main(void){
  char o[96]; int bad=0;
  #define T(c,i,e) do{ rfs_resolve(c,i,o,96); if(strcmp(o,e)){printf("FAIL resolve(%s,%s)=%s want %s\n",c,i,o,e);bad++;} }while(0)
  T("/home/fadal","~","/home/fadal"); T("/home/fadal","Documents","/home/fadal/Documents");
  T("/home/fadal","..","/home"); T("/home/fadal","../..","/"); T("/","..","/"); T("/a/b","../c/./d","/a/c/d"); T("/x","/etc/","/etc"); T("/x","~/Downloads","/home/fadal/Downloads");
  rfs_init();
  if(!rfs_find("/home/fadal/Documents/welcome.txt")) {printf("FAIL no welcome\n");bad++;}
  int n=0; while(rfs_child("/home/fadal",n)) n++; if(n!=2){printf("FAIL children %d\n",n);bad++;}
  n=0; while(rfs_child("/",n)) n++; if(n!=5){printf("FAIL root children %d\n",n);bad++;}
  char p[96]; rfs_parent("/home/fadal",p,96); if(strcmp(p,"/home")){printf("FAIL parent %s\n",p);bad++;}
  rfs_parent("/home",p,96); if(strcmp(p,"/")){printf("FAIL parent2 %s\n",p);bad++;}
  if(rfs_create("/nodir/x")){printf("FAIL create without parent\n");bad++;}
  if(rfs_delete("/home")!=-2){printf("FAIL delete nonempty\n");bad++;}
  if(strcmp(rfs_base("/a/b/c.txt"),"c.txt")){printf("FAIL base\n");bad++;}
  printf(bad?"fs: %d FAILED\n":"fs: all passed\n",bad); return bad;
}