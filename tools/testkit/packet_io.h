// scratch: a FieldPacket to and from a file
#pragma once
#include "vdp2_gpu.h"
#include <cstdio>
template<class T> void pio(FILE* f, std::vector<T>& v, bool w){ uint32_t n=(uint32_t)v.size(); if(w){fwrite(&n,4,1,f);fwrite(v.data(),sizeof(T),n,f);} else {if(fread(&n,4,1,f)!=1)return;v.resize(n);if(fread(v.data(),sizeof(T),n,f)!=n)return;} }
template<class T> void pio1(FILE* f, T& v, bool w){ if(w)fwrite(&v,sizeof v,1,f); else if(fread(&v,sizeof v,1,f)!=1)return; }
inline void pio(FILE* f, GField& g, bool w){ pio1(f,g.w,w);pio1(f,g.h,w);pio1(f,g.on,w);pio(f,g.setups,w);pio(f,g.lines,w);pio1(f,g.cram,w); }
inline void packet_io(FILE* f, FieldPacket& p, bool w){ pio1(f,p.vblank,w);pio1(f,p.ref.w,w);pio1(f,p.ref.h,w);pio(f,p.ref.px,w);pio1(f,p.gpu,w);pio1(f,p.scale,w);pio(f,p.check,w);pio(f,p.show,w);pio(f,p.vram,w);pio(f,p.fb,w);pio(f,p.spr_px,w);pio(f,p.spr,w);pio1(f,p.spr_ok,w);pio1(f,p.moves,w);pio1(f,p.nbg,w);pio(f,p.rot_from,w);pio1(f,p.rot_u0,w);pio1(f,p.rot_u1,w);pio1(f,p.rot,w);pio1(f,p.soften0,w);pio1(f,p.soften1,w);pio(f,p.raw,w); }
