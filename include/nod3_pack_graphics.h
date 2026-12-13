/* M14 Blocco B capability pack: software graphics (General C11 only).
 * Included ONLY when the program uses a try_gfx_* builtin (normally via
 * std/graphics.n3); unused, it costs and links nothing. See
 * docs/graphics.md.
 *
 * The renderer is our own portable C11 framebuffer (RGB24): clear,
 * filled rect, box outline, line, circle, pixel and a 3x5 bitmap font,
 * all clipped, all validated before any pixel is touched. Output is
 * verifiable headless: try_gfx_present returns a deterministic word-wise FNV frame hash
 * and try_gfx_save writes PPM (P6) or PNG (own encoder: stored zlib
 * blocks, own CRC32/Adler32 -- no zlib dependency).
 *
 * A real window is best-effort and isolated: on POSIX the system
 * libX11 is loaded at runtime by base name through the native pack
 * loader (never linked, never vendored, no SDL); on Windows a
 * native Win32 backend (CreateWindowExW + StretchDIBits blit of
 * the same framebuffer, user32/gdi32 via MSVC pragma) is compiled
 * in only under _WIN32. mode "window" fails with the defined
 * error window_unavailable when no backend/display is available;
 * mode "auto" falls back to headless and says so in the result
 * (backend field: "win32" / "x11" / "headless"); mode "headless"
 * never touches a display. macOS has no Cocoa backend (evaluated
 * via the objc runtime and rejected as too fragile without
 * headers/run-loop ownership, docs/graphics.md): headless works,
 * XQuartz libX11 would take the X11 path, untested.
 *
 * Capability: `graphics` must be declared explicitly (like `native`,
 * legacy full access does NOT cover it: opening a window is an
 * outward act). try_gfx_save additionally needs file_write (roots
 * apply to its path argument).
 */
#ifndef NOD3_PACK_GRAPHICS_H
#define NOD3_PACK_GRAPHICS_H

#define N3G_GFX_MAX 4
#define N3G_GFX_MAX_PIXELS (1920*1080)
#define N3G_GFX_MAX_COMMANDS 10000

#define N3G_GFX_EVENT_QUEUE 256
typedef struct {
    int used; unsigned gen;
    int w,h; unsigned char* rgb; /* w*h*3 */
    unsigned long frame;
    int window;                 /* 1 = real native window */
    void* display; unsigned long win; void* gc; void* image;
    unsigned long wm_delete; int depth;
    void* hwnd;                 /* Win32 HWND, else NULL */
    unsigned char* xbuf;        /* BGRA32 copy for the blit */
    /* Win32 event queue (WndProc -> present). kind 0 key,
       1 mouse, 2 close. Overflow drops the newest event. */
    int ev_kind[N3G_GFX_EVENT_QUEUE];
    int ev_x[N3G_GFX_EVENT_QUEUE],ev_y[N3G_GFX_EVENT_QUEUE];
    int ev_button[N3G_GFX_EVENT_QUEUE];
    int ev_down[N3G_GFX_EVENT_QUEUE];
    char ev_key[N3G_GFX_EVENT_QUEUE][16];
    int ev_head,ev_count;
} N3Gfx;
static N3Gfx n3g_gfx_table[N3G_GFX_MAX];

static int n3g_gfx_int(N3GValue v,int lo,int hi,int* out){
    if(v.kind!=N3G_NUMBER)return 0;
    double d=v.as.number;
    if(floor(d)!=d||d<lo||d>hi)return 0;
    *out=(int)d;return 1;
}
static N3Gfx* n3g_gfx_slot(N3GValue v){
    int handle;
    if(!n3g_gfx_int(v,1,1000000,&handle))return NULL;
    int slot=(handle-1)%N3G_GFX_MAX;
    unsigned gen=(unsigned)((handle-1)/N3G_GFX_MAX);
    N3Gfx* g=&n3g_gfx_table[slot];
    if(!g->used||g->gen!=gen)return NULL;
    return g;
}
static void n3g_gfx_pixel(N3Gfx* g,int x,int y,int r,int gg,int b){
    if(x<0||y<0||x>=g->w||y>=g->h)return;
    unsigned char* p=g->rgb+((size_t)y*g->w+x)*3;
    p[0]=(unsigned char)r;p[1]=(unsigned char)gg;p[2]=(unsigned char)b;
}
static void n3g_gfx_rect(N3Gfx* g,int x,int y,int w,int h,
                         int r,int gg,int b){
    int x0=x<0?0:x,y0=y<0?0:y;
    int x1=x+w>g->w?g->w:x+w,y1=y+h>g->h?g->h:y+h;
    if(x1<=x0||y1<=y0)return;
    /* SUPERARE blocco 7: fill the first row by pattern doubling
     * (memcpy), then memcpy it down. Same pixels, same hash;
     * clear/rect stop being per-pixel loops. */
    unsigned char* first=g->rgb+((size_t)y0*g->w+x0)*3;
    size_t row_bytes=(size_t)(x1-x0)*3;
    first[0]=(unsigned char)r;first[1]=(unsigned char)gg;
    first[2]=(unsigned char)b;
    size_t filled=3;
    while(filled<row_bytes){
        size_t chunk=filled<row_bytes-filled?filled:row_bytes-filled;
        memcpy(first+filled,first,chunk);
        filled+=chunk;
    }
    for(int yy=y0+1;yy<y1;++yy)
        memcpy(g->rgb+((size_t)yy*g->w+x0)*3,first,row_bytes);
}
/* 3x5 font, rows top to bottom, 3 bits per row. Uppercase only:
 * lowercase input is folded. Unknown glyphs render as '?'. */
static const char* n3g_gfx_glyph(int c){
    if(c>='a'&&c<='z')c-=32;
    switch(c){
    case 'A':return "010101111101101";case 'B':return "110101110101110";
    case 'C':return "011100100100011";case 'D':return "110101101101110";
    case 'E':return "111100110100111";case 'F':return "111100110100100";
    case 'G':return "011100101101011";case 'H':return "101101111101101";
    case 'I':return "111010010010111";case 'J':return "001001001101010";
    case 'K':return "101101110101101";case 'L':return "100100100100111";
    case 'M':return "101111101101101";case 'N':return "101111111101101";
    case 'O':return "010101101101010";case 'P':return "110101110100100";
    case 'Q':return "010101101110011";case 'R':return "110101110101101";
    case 'S':return "011100010001110";case 'T':return "111010010010010";
    case 'U':return "101101101101111";case 'V':return "101101101101010";
    case 'W':return "101101111111101";case 'X':return "101101010101101";
    case 'Y':return "101101010010010";case 'Z':return "111001010100111";
    case '0':return "111101101101111";case '1':return "010110010010111";
    case '2':return "110001010100111";case '3':return "110001010001110";
    case '4':return "101101111001001";case '5':return "111100110001110";
    case '6':return "011100110101010";case '7':return "111001010010010";
    case '8':return "010101010101010";case '9':return "010101011001110";
    case ' ':return "000000000000000";case ':':return "000010000010000";
    case '.':return "000000000000010";case '-':return "000000111000000";
    case '/':return "001001010100100";case '+':return "000010111010000";
    case '!':return "010010010000010";case '?':return "110001010000010";
    case '(':return "001010010010001";case ')':return "100010010010100";
    case '\'':return "010010000000000";case '%':return "101001010100101";
    case '=':return "000111000111000";case '_':return "000000000000111";
    case ',':return "000000000010100";case '*':return "000101010101000";
    case '<':return "001010100010001";case '>':return "100010001010100";
    default:return "110001010000010";
    }
}
static void n3g_gfx_text(N3Gfx* g,int x,int y,int scale,
                         int r,int gg,int b,const char* s){
    for(int i=0;s[i];++i){
        const char* glyph=n3g_gfx_glyph((unsigned char)s[i]);
        int gx=x+i*4*scale;
        for(int row=0;row<5;++row)for(int col=0;col<3;++col)
            if(glyph[row*3+col]=='1')
                n3g_gfx_rect(g,gx+col*scale,y+row*scale,scale,scale,r,gg,b);
    }
}
/* Validate one command; on success fill args[8] and *text. */
static int n3g_gfx_validate(N3GValue cmd,int args[8],const char** text,
                            const char** kind){
    *text=NULL;
    if(cmd.kind!=N3G_LIST||cmd.as.list->len<1)return 0;
    N3GValue name=cmd.as.list->data[0];
    if(name.kind!=N3G_STRING)return 0;
    *kind=name.as.str;
    struct {const char* name;int nargs;int lo[8];int hi[8];} spec;
    memset(&spec,0,sizeof(spec));
    if(!strcmp(name.as.str,"clear")){spec.nargs=3;
        for(int i=0;i<3;++i){spec.lo[i]=0;spec.hi[i]=255;}}
    else if(!strcmp(name.as.str,"pixel")){spec.nargs=5;
        spec.lo[0]=spec.lo[1]=-10000;spec.hi[0]=spec.hi[1]=10000;
        for(int i=2;i<5;++i){spec.lo[i]=0;spec.hi[i]=255;}}
    else if(!strcmp(name.as.str,"rect")||!strcmp(name.as.str,"box")){
        spec.nargs=!strcmp(name.as.str,"rect")?7:8;
        spec.lo[0]=spec.lo[1]=-10000;spec.hi[0]=spec.hi[1]=10000;
        spec.lo[2]=spec.lo[3]=0;spec.hi[2]=spec.hi[3]=10000;
        int c=spec.nargs-3;
        if(spec.nargs==8){spec.lo[4]=1;spec.hi[4]=64;}
        for(int i=c;i<spec.nargs;++i){spec.lo[i]=0;spec.hi[i]=255;}}
    else if(!strcmp(name.as.str,"line")){spec.nargs=8;
        for(int i=0;i<4;++i){spec.lo[i]=-10000;spec.hi[i]=10000;}
        spec.lo[4]=1;spec.hi[4]=64;
        for(int i=5;i<8;++i){spec.lo[i]=0;spec.hi[i]=255;}}
    else if(!strcmp(name.as.str,"circle")){spec.nargs=7;
        spec.lo[0]=spec.lo[1]=-10000;spec.hi[0]=spec.hi[1]=10000;
        spec.lo[2]=0;spec.hi[2]=10000;spec.lo[3]=0;spec.hi[3]=1;
        for(int i=4;i<7;++i){spec.lo[i]=0;spec.hi[i]=255;}}
    else if(!strcmp(name.as.str,"text")){spec.nargs=6;
        spec.lo[0]=spec.lo[1]=-10000;spec.hi[0]=spec.hi[1]=10000;
        spec.lo[2]=1;spec.hi[2]=16;
        for(int i=3;i<6;++i){spec.lo[i]=0;spec.hi[i]=255;}
        if(cmd.as.list->len!=8)return 0;
        N3GValue t=cmd.as.list->data[7];
        if(t.kind!=N3G_STRING||strlen(t.as.str)>256)return 0;
        *text=t.as.str;}
    else return 0;
    if((int)cmd.as.list->len!=spec.nargs+1&&strcmp(name.as.str,"text"))
        return 0;
    for(int i=0;i<spec.nargs;++i)
        if(!n3g_gfx_int(cmd.as.list->data[i+1],spec.lo[i],spec.hi[i],
                        &args[i]))return 0;
    return 1;
}
static void n3g_gfx_apply(N3Gfx* g,const char* kind,int a[8],
                          const char* text){
    if(!strcmp(kind,"clear"))n3g_gfx_rect(g,0,0,g->w,g->h,a[0],a[1],a[2]);
    else if(!strcmp(kind,"pixel"))n3g_gfx_pixel(g,a[0],a[1],a[2],a[3],a[4]);
    else if(!strcmp(kind,"rect"))
        n3g_gfx_rect(g,a[0],a[1],a[2],a[3],a[4],a[5],a[6]);
    else if(!strcmp(kind,"box")){
        n3g_gfx_rect(g,a[0],a[1],a[2],a[4],a[5],a[6],a[7]);
        n3g_gfx_rect(g,a[0],a[1]+a[3]-a[4],a[2],a[4],a[5],a[6],a[7]);
        n3g_gfx_rect(g,a[0],a[1],a[4],a[3],a[5],a[6],a[7]);
        n3g_gfx_rect(g,a[0]+a[2]-a[4],a[1],a[4],a[3],a[5],a[6],a[7]);}
    else if(!strcmp(kind,"line")){
        int x0=a[0],y0=a[1],x1=a[2],y1=a[3];
        int dx=abs(x1-x0),sx=x0<x1?1:-1,dy=-abs(y1-y0),sy=y0<y1?1:-1;
        int err=dx+dy,guard=0;
        for(;;){
            n3g_gfx_rect(g,x0-a[4]/2,y0-a[4]/2,a[4],a[4],a[5],a[6],a[7]);
            if(x0==x1&&y0==y1)break;
            if(++guard>40000)break;
            int e2=2*err;
            if(e2>=dy){err+=dy;x0+=sx;}
            if(e2<=dx){err+=dx;y0+=sy;}
        }}
    else if(!strcmp(kind,"circle")){
        int cx=a[0],cy=a[1],rad=a[2];
        for(int y=cy-rad;y<=cy+rad;++y)for(int x=cx-rad;x<=cx+rad;++x){
            int d2=(x-cx)*(x-cx)+(y-cy)*(y-cy);
            if(a[3]?d2<=rad*rad:(d2<=rad*rad&&d2>(rad-1)*(rad-1)))
                n3g_gfx_pixel(g,x,y,a[4],a[5],a[6]);
        }}
    else if(!strcmp(kind,"text"))
        n3g_gfx_text(g,a[0],a[1],a[2],a[3],a[4],a[5],text);
}
static uint64_t n3g_gfx_hash(N3Gfx* g){
    /* SUPERARE blocco 7: word-wise FNV-1a. The byte-wise chain
     * (xor+multiply per byte, latency-bound) cost ~0.9 ms on a
     * 640x480 frame and capped headless fps; consuming 8 bytes
     * per step (little-endian assembly, identical value on every
     * machine) keeps the same determinism contract at ~1/8 the
     * chain length. Hash VALUES differ from the pre-blocco-7
     * byte-wise definition; no golden hash was ever promised. */
    uint64_t h=1469598103934665603ULL;
    size_t n=(size_t)g->w*g->h*3;
    size_t i=0;
    for(;i+8<=n;i+=8){
        uint64_t word=(uint64_t)g->rgb[i]|
            ((uint64_t)g->rgb[i+1]<<8)|((uint64_t)g->rgb[i+2]<<16)|
            ((uint64_t)g->rgb[i+3]<<24)|((uint64_t)g->rgb[i+4]<<32)|
            ((uint64_t)g->rgb[i+5]<<40)|((uint64_t)g->rgb[i+6]<<48)|
            ((uint64_t)g->rgb[i+7]<<56);
        h^=word;h*=1099511628211ULL;
    }
    for(;i<n;++i){h^=g->rgb[i];h*=1099511628211ULL;}
    return h;
}

static N3GValue n3g_gfx_event(const char* kind){
    N3GValue e=n3g_map();
    n3g_set(e,n3g_str("kind"),n3g_str(kind));
    return e;
}

/* ---- X11 window backend (POSIX, runtime-loaded, isolated) -------- */
#if !defined(_WIN32)&&!defined(__wasi__)
typedef void* (*N3GXOpen)(const char*);
typedef int (*N3GXInt)(void*);
typedef unsigned long (*N3GXULong)(void*);
typedef void* (*N3GXVisual)(void*,int);
typedef unsigned long (*N3GXCreateWin)(void*,unsigned long,int,int,
    unsigned,unsigned,unsigned,unsigned long,unsigned long);
typedef void* (*N3GXCreateGC)(void*,unsigned long,unsigned long,void*);
typedef void* (*N3GXCreateImage)(void*,void*,unsigned,int,int,char*,
    unsigned,unsigned,int,int);
typedef int (*N3GXPutImage)(void*,unsigned long,void*,void*,int,int,
    int,int,unsigned,unsigned);
typedef int (*N3GXWinOp)(void*,unsigned long);
typedef int (*N3GXSelect)(void*,unsigned long,long);
typedef int (*N3GXPending)(void*);
typedef int (*N3GXNext)(void*,void*);
typedef int (*N3GXLookup)(void*,char*,int,unsigned long*,void*);
typedef int (*N3GXStoreName)(void*,unsigned long,const char*);
typedef unsigned long (*N3GXIntern)(void*,const char*,int);
typedef int (*N3GXSetProto)(void*,unsigned long,unsigned long*,int);
typedef int (*N3GXDestroyImage)(void*);
typedef int (*N3GXFreeGC)(void*,void*);
typedef int (*N3GXClose)(void*);
typedef struct {
    N3GXOpen open;N3GXInt screen,depth_of,pending,flush;
    N3GXULong root;N3GXVisual visual;N3GXCreateWin create_win;
    N3GXCreateGC create_gc;N3GXCreateImage create_image;
    N3GXPutImage put_image;N3GXWinOp map_win,destroy_win;
    N3GXSelect select_input;N3GXNext next;N3GXLookup lookup;
    N3GXStoreName store_name;N3GXIntern intern;N3GXSetProto set_proto;
    N3GXDestroyImage destroy_image;N3GXFreeGC free_gc;N3GXClose close;
    int tried,ok;
} N3GX11;
static N3GX11 n3g_x11;
static int n3g_gfx_x11_load(void){
    if(n3g_x11.tried)return n3g_x11.ok;
    n3g_x11.tried=1;
    void* lib=n3g_native_open("X11");
    if(!lib)return 0;
#define N3G_XSYM(field,name) do{ \
    n3g_x11.field=(void*)n3g_native_sym(lib,name); \
    if(!n3g_x11.field)return 0;}while(0)
    /* depth_of is XDefaultDepth(display,screen): two args, cast below */
    N3G_XSYM(open,"XOpenDisplay");N3G_XSYM(screen,"XDefaultScreen");
    N3G_XSYM(root,"XDefaultRootWindow");
    N3G_XSYM(visual,"XDefaultVisual");
    N3G_XSYM(create_win,"XCreateSimpleWindow");
    N3G_XSYM(create_gc,"XCreateGC");
    N3G_XSYM(create_image,"XCreateImage");
    N3G_XSYM(put_image,"XPutImage");N3G_XSYM(map_win,"XMapWindow");
    N3G_XSYM(destroy_win,"XDestroyWindow");
    N3G_XSYM(select_input,"XSelectInput");
    N3G_XSYM(pending,"XPending");N3G_XSYM(next,"XNextEvent");
    N3G_XSYM(lookup,"XLookupString");N3G_XSYM(store_name,"XStoreName");
    N3G_XSYM(intern,"XInternAtom");N3G_XSYM(set_proto,"XSetWMProtocols");
    N3G_XSYM(destroy_image,"XDestroyImage");
    N3G_XSYM(free_gc,"XFreeGC");N3G_XSYM(close,"XCloseDisplay");
    N3G_XSYM(flush,"XFlush");
    n3g_x11.depth_of=(N3GXInt)(void*)n3g_native_sym(lib,"XDefaultDepth");
    if(!n3g_x11.depth_of)return 0;
#undef N3G_XSYM
    n3g_x11.ok=1;return 1;
}
typedef int (*N3GXDepth)(void*,int);
static int n3g_gfx_x11_open(N3Gfx* g,const char* title){
    if(!getenv("DISPLAY")||!n3g_gfx_x11_load())return 0;
    void* d=n3g_x11.open(NULL);
    if(!d)return 0;
    int scr=n3g_x11.screen(d);
    int depth=((N3GXDepth)(void*)n3g_x11.depth_of)(d,scr);
    if(depth!=24&&depth!=32){n3g_x11.close(d);return 0;}
    unsigned long win=n3g_x11.create_win(d,n3g_x11.root(d),0,0,
        (unsigned)g->w,(unsigned)g->h,1,0,0);
    if(!win){n3g_x11.close(d);return 0;}
    void* gc=n3g_x11.create_gc(d,win,0,NULL);
    g->xbuf=(unsigned char*)malloc((size_t)g->w*g->h*4);
    if(!gc||!g->xbuf){free(g->xbuf);g->xbuf=NULL;
        if(gc)n3g_x11.free_gc(d,gc);
        n3g_x11.destroy_win(d,win);n3g_x11.close(d);return 0;}
    memset(g->xbuf,0,(size_t)g->w*g->h*4);
    void* image=n3g_x11.create_image(d,n3g_x11.visual(d,scr),
        (unsigned)depth,2,0,(char*)g->xbuf,(unsigned)g->w,
        (unsigned)g->h,32,0);
    if(!image){free(g->xbuf);g->xbuf=NULL;n3g_x11.free_gc(d,gc);
        n3g_x11.destroy_win(d,win);n3g_x11.close(d);return 0;}
    /* KeyPress|KeyRelease|ButtonPress|ButtonRelease|
       PointerMotion|Exposure|StructureNotify masks. */
    n3g_x11.select_input(d,win,1L|2L|4L|8L|64L|32768L|131072L);
    n3g_x11.store_name(d,win,title);
    g->wm_delete=n3g_x11.intern(d,"WM_DELETE_WINDOW",0);
    if(g->wm_delete)n3g_x11.set_proto(d,win,&g->wm_delete,1);
    n3g_x11.map_win(d,win);
    n3g_x11.flush(d);
    g->display=d;g->win=win;g->gc=gc;g->image=image;g->depth=depth;
    g->window=1;
    return 1;
}
static void n3g_gfx_x11_close(N3Gfx* g){
    if(!g->window)return;
    if(g->image){
        /* XImage.data is the 3rd pointer-sized field; detach our
           buffer so XDestroyImage does not free it. */
        ((char**)g->image)[2]=NULL;
        n3g_x11.destroy_image(g->image);g->image=NULL;
    }
    free(g->xbuf);g->xbuf=NULL;
    if(g->gc)n3g_x11.free_gc(g->display,g->gc);
    if(g->win)n3g_x11.destroy_win(g->display,g->win);
    if(g->display)n3g_x11.close(g->display);
    g->display=NULL;g->win=0;g->gc=NULL;g->window=0;
}
static void n3g_gfx_x11_present(N3Gfx* g,N3GValue events){
    size_t n=(size_t)g->w*g->h;
    for(size_t i=0;i<n;++i){
        g->xbuf[i*4+0]=g->rgb[i*3+2];
        g->xbuf[i*4+1]=g->rgb[i*3+1];
        g->xbuf[i*4+2]=g->rgb[i*3+0];
        g->xbuf[i*4+3]=0;
    }
    n3g_x11.put_image(g->display,g->win,g->gc,g->image,0,0,0,0,
                      (unsigned)g->w,(unsigned)g->h);
    n3g_x11.flush(g->display);
    int guard=0;
    while(n3g_x11.pending(g->display)>0&&guard++<256){
        unsigned char ev[192];memset(ev,0,sizeof(ev));
        n3g_x11.next(g->display,ev);
        int type;memcpy(&type,ev,sizeof(type));
        if(type==2||type==3){ /* KeyPress / KeyRelease */
            char buf[16];unsigned long keysym=0;
            int got=n3g_x11.lookup(ev,buf,sizeof(buf)-1,&keysym,NULL);
            if(got<0)got=0;
            buf[got]=0;
            const char* key=buf;
            char named[16];
            if(keysym==0xff51)key="Left";else if(keysym==0xff53)key="Right";
            else if(keysym==0xff52)key="Up";else if(keysym==0xff54)key="Down";
            else if(keysym==0xff1b)key="Escape";
            else if(keysym==0xff0d)key="Return";
            else if(keysym==0xff09)key="Tab";
            else if(keysym==0xff08)key="BackSpace";
            else if(keysym==0xffff)key="Delete";
            else if(keysym==0xff50)key="Home";
            else if(keysym==0xff57)key="End";
            else if(keysym==0xff55)key="PageUp";
            else if(keysym==0xff56)key="PageDown";
            else if(keysym==0x0020)key="space";
            else if(!buf[0]){snprintf(named,sizeof(named),"key%lu",keysym);
                key=named;}
            N3GValue e=n3g_gfx_event("key");
            n3g_set(e,n3g_str("key"),n3g_str(n3g_copy(key)));
            n3g_set(e,n3g_str("down"),n3g_bool(type==2));
            n3g_push(events,e);
        }else if(type==4||type==5){ /* ButtonPress / Release */
            int x,y;unsigned button;
            memcpy(&x,ev+64,4);memcpy(&y,ev+68,4);
            memcpy(&button,ev+84,4);
            N3GValue e=n3g_gfx_event("mouse");
            n3g_set(e,n3g_str("x"),n3g_num(x));
            n3g_set(e,n3g_str("y"),n3g_num(y));
            n3g_set(e,n3g_str("button"),n3g_num(button));
            n3g_set(e,n3g_str("down"),n3g_bool(type==4));
            n3g_push(events,e);
        }else if(type==6){ /* MotionNotify */
            int x,y;
            memcpy(&x,ev+64,4);memcpy(&y,ev+68,4);
            N3GValue e=n3g_gfx_event("mouse");
            n3g_set(e,n3g_str("x"),n3g_num(x));
            n3g_set(e,n3g_str("y"),n3g_num(y));
            n3g_set(e,n3g_str("button"),n3g_num(0));
            n3g_set(e,n3g_str("down"),n3g_bool(0));
            n3g_push(events,e);
        }else if(type==33){ /* ClientMessage */
            unsigned long data0;memcpy(&data0,ev+56,sizeof(data0));
            if(data0==g->wm_delete)n3g_push(events,n3g_gfx_event("close"));
        }
    }
}
#define N3G_GFX_BACKEND_NAME "x11"
static int n3g_gfx_backend_open(N3Gfx* g,const char* title){
    return n3g_gfx_x11_open(g,title);
}
static void n3g_gfx_backend_close(N3Gfx* g){n3g_gfx_x11_close(g);}
static void n3g_gfx_backend_present(N3Gfx* g,N3GValue events){
    n3g_gfx_x11_present(g,events);
}
#elif defined(_WIN32)
/* ---- Win32 window backend (sistema GUI) --------------------------
 * Native window, our framebuffer: CreateWindowExW, StretchDIBits
 * blit of the BGRA copy each present, WM_* events queued by the
 * WndProc and drained by present into the same event maps the
 * X11 backend produces. windows.h is already included by the
 * runtime on _WIN32; user32/gdi32 are linked by MSVC pragma
 * (MinGW: add -luser32 -lgdi32, declared in docs/graphics.md).
 * Conservative C11 for MSVC: no GNU extensions in this branch.
 * Printable keys arrive as WM_CHAR (down only, ASCII; space is
 * reported as "space" to match X11), named keys as WM_KEYDOWN/UP
 * pairs. The window is fixed-size (the framebuffer size). */
#if defined(_MSC_VER)
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#endif
#define N3G_GFX_BACKEND_NAME "win32"
static void n3g_gfx_win_queue(N3Gfx* g,int kind,int x,int y,
                              int button,int down,const char* key){
    if(g->ev_count>=N3G_GFX_EVENT_QUEUE)return;
    int at=(g->ev_head+g->ev_count)%N3G_GFX_EVENT_QUEUE;
    g->ev_kind[at]=kind;g->ev_x[at]=x;g->ev_y[at]=y;
    g->ev_button[at]=button;g->ev_down[at]=down;
    if(key)snprintf(g->ev_key[at],sizeof(g->ev_key[at]),"%s",key);
    else g->ev_key[at][0]=0;
    g->ev_count++;
}
static const char* n3g_gfx_win_key_name(WPARAM vk){
    switch(vk){
    case VK_LEFT:return "Left";case VK_RIGHT:return "Right";
    case VK_UP:return "Up";case VK_DOWN:return "Down";
    case VK_ESCAPE:return "Escape";case VK_RETURN:return "Return";
    case VK_TAB:return "Tab";case VK_BACK:return "BackSpace";
    case VK_DELETE:return "Delete";case VK_HOME:return "Home";
    case VK_END:return "End";case VK_PRIOR:return "PageUp";
    case VK_NEXT:return "PageDown";
    default:return NULL;
    }
}
static LRESULT CALLBACK n3g_gfx_win_proc(HWND hwnd,UINT msg,
                                         WPARAM wp,LPARAM lp){
    N3Gfx* g=(N3Gfx*)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
    if(!g)return DefWindowProcW(hwnd,msg,wp,lp);
    switch(msg){
    case WM_CLOSE:
        n3g_gfx_win_queue(g,2,0,0,0,0,NULL);return 0;
    case WM_DESTROY:
        n3g_gfx_win_queue(g,2,0,0,0,0,NULL);return 0;
    case WM_PAINT:
        ValidateRect(hwnd,NULL);return 0;
    case WM_KEYDOWN:case WM_SYSKEYDOWN:{
        const char* name=n3g_gfx_win_key_name(wp);
        if(name)n3g_gfx_win_queue(g,0,0,0,0,1,name);
        return 0;}
    case WM_KEYUP:case WM_SYSKEYUP:{
        const char* name=n3g_gfx_win_key_name(wp);
        if(name)n3g_gfx_win_queue(g,0,0,0,0,0,name);
        return 0;}
    case WM_CHAR:
        if(wp>=32&&wp<127){
            char buf[2];buf[0]=(char)wp;buf[1]=0;
            n3g_gfx_win_queue(g,0,0,0,0,1,wp==32?"space":buf);
        }
        return 0;
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        n3g_gfx_win_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          1,1,NULL);return 0;
    case WM_MBUTTONDOWN:
        SetCapture(hwnd);
        n3g_gfx_win_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          2,1,NULL);return 0;
    case WM_RBUTTONDOWN:
        SetCapture(hwnd);
        n3g_gfx_win_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          3,1,NULL);return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        n3g_gfx_win_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          1,0,NULL);return 0;
    case WM_MBUTTONUP:
        ReleaseCapture();
        n3g_gfx_win_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          2,0,NULL);return 0;
    case WM_RBUTTONUP:
        ReleaseCapture();
        n3g_gfx_win_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          3,0,NULL);return 0;
    case WM_MOUSEMOVE:
        n3g_gfx_win_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          0,0,NULL);return 0;
    default:
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
}
static int n3g_gfx_backend_open(N3Gfx* g,const char* title){
    static int registered=0;
    HINSTANCE inst=GetModuleHandleW(NULL);
    if(!registered){
        WNDCLASSW wc;memset(&wc,0,sizeof(wc));
        wc.style=CS_OWNDC;
        wc.lpfnWndProc=n3g_gfx_win_proc;
        wc.hInstance=inst;
        wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
        wc.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH);
        wc.lpszClassName=L"Nod3GfxWindow";
        if(!RegisterClassW(&wc))return 0;
        registered=1;
    }
    DWORD style=WS_OVERLAPPEDWINDOW&~(DWORD)WS_THICKFRAME&
                ~(DWORD)WS_MAXIMIZEBOX;
    RECT rect;rect.left=0;rect.top=0;rect.right=g->w;rect.bottom=g->h;
    if(!AdjustWindowRect(&rect,style,FALSE))return 0;
    wchar_t* wide_title=n3g_utf8_to_wide(title);
    if(!wide_title)return 0;
    HWND hwnd=CreateWindowExW(0,L"Nod3GfxWindow",wide_title,style,
        CW_USEDEFAULT,CW_USEDEFAULT,rect.right-rect.left,
        rect.bottom-rect.top,NULL,NULL,inst,NULL);
    free(wide_title);
    if(!hwnd)return 0;
    g->xbuf=(unsigned char*)malloc((size_t)g->w*g->h*4);
    if(!g->xbuf){DestroyWindow(hwnd);return 0;}
    memset(g->xbuf,0,(size_t)g->w*g->h*4);
    g->hwnd=(void*)hwnd;
    SetWindowLongPtrW(hwnd,GWLP_USERDATA,(LONG_PTR)g);
    ShowWindow(hwnd,SW_SHOW);
    UpdateWindow(hwnd);
    g->window=1;
    return 1;
}
static void n3g_gfx_backend_close(N3Gfx* g){
    if(!g->window)return;
    HWND hwnd=(HWND)g->hwnd;
    if(hwnd){
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
        DestroyWindow(hwnd);
    }
    free(g->xbuf);g->xbuf=NULL;
    g->hwnd=NULL;g->window=0;
}
static void n3g_gfx_backend_present(N3Gfx* g,N3GValue events){
    size_t n=(size_t)g->w*g->h;
    for(size_t i=0;i<n;++i){
        g->xbuf[i*4+0]=g->rgb[i*3+2];
        g->xbuf[i*4+1]=g->rgb[i*3+1];
        g->xbuf[i*4+2]=g->rgb[i*3+0];
        g->xbuf[i*4+3]=0;
    }
    HWND hwnd=(HWND)g->hwnd;
    HDC dc=GetDC(hwnd);
    if(dc){
        BITMAPINFO bmi;memset(&bmi,0,sizeof(bmi));
        bmi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth=g->w;
        bmi.bmiHeader.biHeight=-g->h; /* top-down */
        bmi.bmiHeader.biPlanes=1;
        bmi.bmiHeader.biBitCount=32;
        bmi.bmiHeader.biCompression=BI_RGB;
        StretchDIBits(dc,0,0,g->w,g->h,0,0,g->w,g->h,g->xbuf,
                      &bmi,DIB_RGB_COLORS,SRCCOPY);
        ReleaseDC(hwnd,dc);
    }
    MSG msg;int guard=0;
    while(guard++<256&&PeekMessageW(&msg,hwnd,0,0,PM_REMOVE)){
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    while(g->ev_count>0){
        int at=g->ev_head;
        if(g->ev_kind[at]==0){
            N3GValue e=n3g_gfx_event("key");
            n3g_set(e,n3g_str("key"),
                    n3g_str(n3g_copy(g->ev_key[at])));
            n3g_set(e,n3g_str("down"),n3g_bool(g->ev_down[at]));
            n3g_push(events,e);
        }else if(g->ev_kind[at]==1){
            N3GValue e=n3g_gfx_event("mouse");
            n3g_set(e,n3g_str("x"),n3g_num(g->ev_x[at]));
            n3g_set(e,n3g_str("y"),n3g_num(g->ev_y[at]));
            n3g_set(e,n3g_str("button"),n3g_num(g->ev_button[at]));
            n3g_set(e,n3g_str("down"),n3g_bool(g->ev_down[at]));
            n3g_push(events,e);
        }else{
            n3g_push(events,n3g_gfx_event("close"));
        }
        g->ev_head=(g->ev_head+1)%N3G_GFX_EVENT_QUEUE;
        g->ev_count--;
    }
}
#else
#define N3G_GFX_BACKEND_NAME "headless"
static int n3g_gfx_backend_open(N3Gfx* g,const char* title){
    (void)g;(void)title;return 0;
}
static void n3g_gfx_backend_close(N3Gfx* g){(void)g;}
static void n3g_gfx_backend_present(N3Gfx* g,N3GValue events){
    (void)g;(void)events;
}
#endif

/* ---- PNG (own encoder, stored zlib) + PPM ------------------------ */
static uint32_t n3g_gfx_crc(const unsigned char* data,size_t len){
    uint32_t crc=0xffffffffu;
    for(size_t i=0;i<len;++i){
        crc^=data[i];
        for(int k=0;k<8;++k)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));
    }
    return crc^0xffffffffu;
}
static int n3g_gfx_write_all(FILE* f,const void* data,size_t len){
    return fwrite(data,1,len,f)==len;
}
static int n3g_gfx_png_chunk(FILE* f,const char* type,
                             const unsigned char* data,size_t len){
    unsigned char head[8];
    head[0]=(unsigned char)(len>>24);head[1]=(unsigned char)(len>>16);
    head[2]=(unsigned char)(len>>8);head[3]=(unsigned char)len;
    memcpy(head+4,type,4);
    if(!n3g_gfx_write_all(f,head,8))return 0;
    if(len&&!n3g_gfx_write_all(f,data,len))return 0;
    /* CRC over type+data without a second big buffer. */
    uint32_t crc=n3g_gfx_crc(head+4,4);
    /* recompute incrementally: undo final xor trick */
    crc^=0xffffffffu;
    for(size_t i=0;i<len;++i){
        crc^=data[i];
        for(int k=0;k<8;++k)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));
    }
    crc^=0xffffffffu;
    unsigned char tail[4]={(unsigned char)(crc>>24),
        (unsigned char)(crc>>16),(unsigned char)(crc>>8),
        (unsigned char)crc};
    return n3g_gfx_write_all(f,tail,4);
}
static int n3g_gfx_save_png(N3Gfx* g,FILE* f){
    static const unsigned char sig[8]={137,80,78,71,13,10,26,10};
    if(!n3g_gfx_write_all(f,sig,8))return 0;
    unsigned char ihdr[13]={(unsigned char)(g->w>>24),
        (unsigned char)(g->w>>16),(unsigned char)(g->w>>8),
        (unsigned char)g->w,(unsigned char)(g->h>>24),
        (unsigned char)(g->h>>16),(unsigned char)(g->h>>8),
        (unsigned char)g->h,8,2,0,0,0};
    if(!n3g_gfx_png_chunk(f,"IHDR",ihdr,13))return 0;
    size_t row=(size_t)g->w*3+1, raw_len=row*(size_t)g->h;
    unsigned char* raw=(unsigned char*)malloc(raw_len);
    if(!raw)return 0;
    for(int y=0;y<g->h;++y){
        raw[(size_t)y*row]=0;
        memcpy(raw+(size_t)y*row+1,g->rgb+(size_t)y*g->w*3,
               (size_t)g->w*3);
    }
    uint32_t adler_a=1,adler_b=0;
    for(size_t i=0;i<raw_len;++i){
        adler_a=(adler_a+raw[i])%65521;
        adler_b=(adler_b+adler_a)%65521;
    }
    size_t blocks=(raw_len+65534)/65535;
    size_t zlen=2+raw_len+blocks*5+4;
    unsigned char* z=(unsigned char*)malloc(zlen);
    if(!z){free(raw);return 0;}
    size_t zp=0,off=0;
    z[zp++]=0x78;z[zp++]=0x01;
    while(off<raw_len){
        size_t take=raw_len-off>65535?65535:raw_len-off;
        z[zp++]=(unsigned char)(off+take>=raw_len?1:0);
        z[zp++]=(unsigned char)take;z[zp++]=(unsigned char)(take>>8);
        unsigned nlen=(unsigned)(~take)&0xffffu;
        z[zp++]=(unsigned char)nlen;z[zp++]=(unsigned char)(nlen>>8);
        memcpy(z+zp,raw+off,take);zp+=take;off+=take;
    }
    uint32_t adler=(adler_b<<16)|adler_a;
    z[zp++]=(unsigned char)(adler>>24);z[zp++]=(unsigned char)(adler>>16);
    z[zp++]=(unsigned char)(adler>>8);z[zp++]=(unsigned char)adler;
    int ok=n3g_gfx_png_chunk(f,"IDAT",z,zp)&&
           n3g_gfx_png_chunk(f,"IEND",NULL,0);
    free(raw);free(z);
    return ok;
}

/* ---- builtins ----------------------------------------------------- */
N3G_COLD N3GValue n3g_try_gfx_open(N3GValue w_v,N3GValue h_v,
                                    const char* title,const char* mode){
    int w,h;
    if(!n3g_gfx_int(w_v,16,1920,&w)||!n3g_gfx_int(h_v,16,1080,&h)||
       w*h>N3G_GFX_MAX_PIXELS)
        return n3g_io_result(0,n3g_nil(),"invalid_size");
    if(strlen(title)>128)
        return n3g_io_result(0,n3g_nil(),"invalid_title");
    int want_window;
    if(!strcmp(mode,"headless"))want_window=0;
    else if(!strcmp(mode,"window"))want_window=1;
    else if(!strcmp(mode,"auto"))want_window=2;
    else return n3g_io_result(0,n3g_nil(),"invalid_mode");
    int slot=-1;
    for(int i=0;i<N3G_GFX_MAX;++i)
        if(!n3g_gfx_table[i].used){slot=i;break;}
    if(slot<0)return n3g_io_result(0,n3g_nil(),"too_many_windows");
    N3Gfx* g=&n3g_gfx_table[slot];
    unsigned gen=g->gen;
    memset(g,0,sizeof(*g));g->gen=gen;g->w=w;g->h=h;
    g->rgb=(unsigned char*)malloc((size_t)w*h*3);
    if(!g->rgb)return n3g_io_result(0,n3g_nil(),"out_of_memory");
    memset(g->rgb,0,(size_t)w*h*3);
    if(want_window&&!n3g_gfx_backend_open(g,title)){
        if(want_window==1){
            free(g->rgb);g->rgb=NULL;
            return n3g_io_result(0,n3g_nil(),"window_unavailable");
        }
        /* auto: declared fallback, reported via backend field */
    }
    g->used=1;
    N3GValue value=n3g_map();
    n3g_set(value,n3g_str("handle"),
            n3g_num((double)(gen*N3G_GFX_MAX+slot+1)));
    n3g_set(value,n3g_str("width"),n3g_num(w));
    n3g_set(value,n3g_str("height"),n3g_num(h));
    n3g_set(value,n3g_str("window"),n3g_bool(g->window));
    n3g_set(value,n3g_str("backend"),
            n3g_str(g->window?N3G_GFX_BACKEND_NAME:"headless"));
    return n3g_io_result(1,value,NULL);
}
N3G_COLD N3GValue n3g_try_gfx_draw(N3GValue handle_v,N3GValue commands){
    N3Gfx* g=n3g_gfx_slot(handle_v);
    if(!g)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    if(commands.kind!=N3G_LIST||
       commands.as.list->len>N3G_GFX_MAX_COMMANDS)
        return n3g_io_result(0,n3g_nil(),"invalid_command");
    /* Validate everything first: a bad batch draws nothing. */
    for(size_t i=0;i<commands.as.list->len;++i){
        int args[8];const char* text;const char* kind;
        if(!n3g_gfx_validate(commands.as.list->data[i],args,&text,&kind))
            return n3g_io_result(0,n3g_nil(),"invalid_command");
    }
    for(size_t i=0;i<commands.as.list->len;++i){
        int args[8];const char* text;const char* kind;
        (void)n3g_gfx_validate(commands.as.list->data[i],args,&text,&kind);
        n3g_gfx_apply(g,kind,args,text);
    }
    return n3g_io_result(1,n3g_num((double)commands.as.list->len),NULL);
}
N3G_COLD N3GValue n3g_try_gfx_present(N3GValue handle_v){
    N3Gfx* g=n3g_gfx_slot(handle_v);
    if(!g)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    N3GValue events=n3g_list();
    if(g->window)n3g_gfx_backend_present(g,events);
    g->frame++;
    char hash[17];
    snprintf(hash,sizeof(hash),"%016llx",
             (unsigned long long)n3g_gfx_hash(g));
    N3GValue value=n3g_map();
    n3g_set(value,n3g_str("frame"),n3g_num((double)g->frame));
    n3g_set(value,n3g_str("hash"),n3g_str(n3g_copy(hash)));
    n3g_set(value,n3g_str("width"),n3g_num(g->w));
    n3g_set(value,n3g_str("height"),n3g_num(g->h));
    n3g_set(value,n3g_str("window"),n3g_bool(g->window));
    n3g_set(value,n3g_str("events"),events);
    return n3g_io_result(1,value,NULL);
}
N3G_COLD N3GValue n3g_try_gfx_save(N3GValue handle_v,const char* path,
                                    const char* format){
    N3Gfx* g=n3g_gfx_slot(handle_v);
    if(!g)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    int png;
    if(!strcmp(format,"png"))png=1;
    else if(!strcmp(format,"ppm"))png=0;
    else return n3g_io_result(0,n3g_nil(),"invalid_format");
    if(!path[0])return n3g_io_result(0,n3g_nil(),"invalid_path");
    FILE* f=n3g_fopen(path,"wb");
    if(!f)return n3g_io_result(0,n3g_nil(),"open_failed");
    int ok;
    if(png)ok=n3g_gfx_save_png(g,f);
    else{
        ok=fprintf(f,"P6\n%d %d\n255\n",g->w,g->h)>0&&
           n3g_gfx_write_all(f,g->rgb,(size_t)g->w*g->h*3);
    }
    if(fclose(f)!=0)ok=0;
    if(!ok)return n3g_io_result(0,n3g_nil(),"write_failed");
    long size=0;
    FILE* back=n3g_fopen(path,"rb");
    if(back){if(fseek(back,0,SEEK_END)==0)size=ftell(back);fclose(back);}
    return n3g_io_result(1,n3g_num((double)size),NULL);
}
N3G_COLD N3GValue n3g_try_gfx_close(N3GValue handle_v){
    N3Gfx* g=n3g_gfx_slot(handle_v);
    if(!g)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    n3g_gfx_backend_close(g);
    free(g->rgb);g->rgb=NULL;g->used=0;g->gen++;
    return n3g_io_result(1,n3g_nil(),NULL);
}
#endif /* NOD3_PACK_GRAPHICS_H */
