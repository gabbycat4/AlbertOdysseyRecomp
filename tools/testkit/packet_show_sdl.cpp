#include "saturn.h"
#include "video.h"
#include "vdp2_gpu.h"
#include "packet_io.h"
#include <SDL3/SDL.h>
#include <GL/glcorearb.h>
#include <cstdarg>
#include <cstring>
#include <string>
SaturnConfig g_cfg; static std::vector<RasterWrite> g_r0; static const uint8_t* g_st; static const uint16_t* g_fbp; const std::vector<RasterWrite>& video_raster_writes(){return g_r0;} const uint8_t* video_field_regs(){return g_st;} const uint16_t* vdp1_display(){return g_fbp;} uint64_t sat_vblanks(){return 0;}
void sat_note(const char* f,...){va_list a;va_start(a,f);vprintf(f,a);puts("");va_end(a);}
int main(int c,char**v){ g_cfg.out=getenv("OUT");
 SDL_Init(SDL_INIT_VIDEO); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,4); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,5); SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE);
 SDL_Window* win=SDL_CreateWindow("x",64,64,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN); if(!SDL_GL_CreateContext(win)){puts(SDL_GetError());return 1;}
 if(!gpu_open([](const char*n){return (void*)SDL_GL_GetProcAddress(n);}))return 1;
 auto get=(PFNGLGETTEXTURESUBIMAGEPROC)SDL_GL_GetProcAddress("glGetTextureSubImage"); auto err=(PFNGLGETERRORPROC)SDL_GL_GetProcAddress("glGetError");
 g_calm_map = !getenv("OLD"); for(int i=1;i<c;++i){ FieldPacket p; FILE*f=fopen(v[i],"rb"); packet_io(f,p,false); fclose(f);
  std::string nm=v[i]; nm=nm.substr(nm.rfind('/')+1); nm=nm.substr(0,nm.rfind('.'));
  memcpy(g_vdp2_vram,p.vram.data(),0x80000); memcpy(g_vdp2_cram,p.raw.data(),0x1000); memcpy(g_vdp2_regs,p.raw.data()+0x1000,0x200); g_st=p.raw.data()+0x1200; g_fbp=p.fb.data(); 
  bool ok=gpu_receive(p); int S=p.scale,W=p.ref.w*S,H=p.ref.h*S; std::vector<uint32_t> px(W*H);
  auto rd=[&]{ get(gpu_texture(),0,0,0,0,W,H,1,GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,W*H*4,px.data()); };
  long bad=0,end=0; auto cmp=[&]{long b=0; for(int y=0;y<H;++y)for(int X=0;X<W;++X) b+=(px[y*W+X]&0xFFFFFF)!=p.ref.px[(y/S)*p.ref.w+X/S]; return b;};
  { FieldPacket z=p; z.moves=false; gpu_receive(z); gpu_draw(z,1); rd(); bad=cmp(); }
  gpu_receive(p);
  gpu_draw(p,1); rd(); end=cmp();
  printf("%-14s exact %d sprites %zu; still picture differs from the game's enlarged in %.1f%%, the end of the motion in %.2f%%; moves %d nbg0 %.2f,%.2f -> %.2f,%.2f gl %x\n",nm.c_str(),ok,p.spr.size(),100.0*bad/(W*H),100.0*end/(W*H),p.moves,p.nbg[0][0],p.nbg[0][1],p.nbg[0][2],p.nbg[0][3],err());
  for(int k=1;k<=4;++k){ gpu_draw(p,k/4.f); rd(); std::string o=std::string(getenv("OUT"))+"/"+nm+"-"+std::to_string(k)+".ppm"; FILE*g=fopen(o.c_str(),"wb"); fprintf(g,"P6 %d %d 255\n",W,H); for(uint32_t P:px){uint8_t b[3]={(uint8_t)(P>>16),(uint8_t)(P>>8),(uint8_t)P};fwrite(b,1,3,g);} fclose(g);} 
 } gpu_report(); }
