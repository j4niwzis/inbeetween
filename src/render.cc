#include <cstdio>
#include <cstdlib>
extern "C" float angle(int);
extern "C" unsigned* render(int,float,float,float,int);
int main(int argc,char** argv){
 for(int i=0;i<(argc==1?96:1);++i){
  int frame=argc>1?std::atoi(argv[1]):i;
  float bend=argc>2?std::atof(argv[2]):angle(frame);
  float yaw=argc>3?std::atof(argv[3]):(frame-24)*3.75f;
  auto p=render(frame,bend,yaw,argc>4?std::atof(argv[4]):8,argc>5?std::atoi(argv[5]):1);
  if(std::fwrite(p,4,960*640,stdout)!=960*640)return 1;
 }
}
