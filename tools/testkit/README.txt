HOW THE MOTION IS TESTED WITHOUT A WINDOW (Claude's side; the user does not need this)
1. Work on a COPY of the project outside the user's folder (the build goes there too). Apply video-test-hooks.patch to saturnkit/runtime/video.cpp there
   and put packet_io.h beside it. NEVER commit the hooks into saturnkit/runtime.
   Without clang / SDL3 / OpenGL headers: gcc works (call it clang / clang++), SDL3 from its source with -DSDL_UNIX_CONSOLE_BUILD=ON.
2. Every start of the user leaves saves/play-DATE.txt (pad) and play-DATE.backup.bin (saves). Replay: copy the .backup.bin as backup.bin into an --out folder, then
     SAT_GLIDE=FROM:TO:PFROM:PTO  saturn --cue iso/*.cue --out DIR --headless --vblanks N --input @play-DATE.txt      (59.94 VBlanks a second)
   DIR/glide.csv = one line a field: vblank, sprites ok, moves, NBG0 x, y, its lag at t = 0 (x, y) and at t = 1 (x, y), then for every sprite: shown x0 y0 x1 y1 width height.
   PFROM:PTO = fields also written as pk-N.bin (a whole FieldPacket), for packet_show.cpp. Only the fields FROM:TO are composed: keep it under about 6000 for one call.
3. bounce.py CSV [N]   stops where the shown camera goes back       smooth.py CSV   evenness (its field numbers belong to play-20261217-053059)
   jit.py CSV          does a 48x48 thing (the Inn door) move against the ground       spr.py DIR A B N   VDP1's sprite list from --dump files
   cmpr.py A B         two folders of --shot pictures       ls.py FILE   the saves in a backup.bin
4. packet_show.cpp + saturnkit/runtime/gpu.cpp + vdp2.cpp + -lEGL: draws pk-N.bin with the real shaders on a software OpenGL (EGL_PLATFORM=surfaceless); steps.py measures
   how far ground and Pike moved from picture to picture.
5. back.py CSV   things that stood, stepped aside and came back while the ground moves (trembling): TREMBLES should be 0.   door.py CSV W H [FROM TO]   one W x H sprite
   near the top against its wall. Start from a state: --load-state FILE --input @play-DATE-N.txt; SAT_GLIDE counts the recording's own VBlanks.
6. shake.py CSV   shown things that turn round sharply (2 pixels a field one way, then 2 the other): the battle hits.
7. enc.py STATE FIRST KEYS/KEYS SEEDS LIMIT 1,2,3   walks from a state with other dice each time: how long until a random battle (run beside aob/saturn, P = the project).
8. packet_show_sdl.cpp   packet_show without EGL (a hidden SDL window under xvfb-run; OUT=folder, OLD=1 = without the mean under a pixel).
