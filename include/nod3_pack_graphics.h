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
 * (backend field: "win32" / "cocoa" / "x11" / "headless");
 * mode "headless" never touches a display, and the environment
 * variable NOD3_GFX_HEADLESS=1 forces the headless fallback on
 * every platform. macOS gets a real Cocoa window (blocco A):
 * AppKit/CoreGraphics/libobjc are dlopened by framework path at
 * runtime and driven through objc_msgSend with typed casts --
 * no Objective-C compilation, no headers, nothing linked. The
 * framebuffer is blitted as a CGImage into the content view's
 * layer each present; events are polled non-blockingly from
 * NSApplication (the app owns the frame loop, not [NSApp run]).
 * A session with no GUI (CGSessionCopyCurrentDictionary NULL,
 * or kCGSessionOnConsoleKey explicitly false, e.g. plain SSH)
 * is the defined window_unavailable, checked before
 * NSApplication is touched; so is opening from a non-main
 * thread (AppKit is main-thread only), and that refusal is not
 * cached, so a later open on the main thread can still work.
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
    void* ns_window;            /* Cocoa NSWindow, else NULL */
    void* ns_view;              /* Cocoa content NSView */
    int cocoa_visible;          /* close-event edge detect */
    unsigned char* xbuf;        /* BGRA32 copy for the blit */
    /* Native event queue (Win32 WndProc / Cocoa pump ->
       present). kind 0 key,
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

/* Shared native event queue: producers (Win32 WndProc, Cocoa
 * event pump) enqueue; present drains into event maps. Overflow
 * drops the newest event. kind 0 key, 1 mouse, 2 close. */
#if defined(__GNUC__)||defined(__clang__)
__attribute__((unused))
#endif
static void n3g_gfx_queue(N3Gfx* g,int kind,int x,int y,
                          int button,int down,const char* key){
    if(g->ev_count>=N3G_GFX_EVENT_QUEUE)return;
    int at=(g->ev_head+g->ev_count)%N3G_GFX_EVENT_QUEUE;
    g->ev_kind[at]=kind;g->ev_x[at]=x;g->ev_y[at]=y;
    g->ev_button[at]=button;g->ev_down[at]=down;
    if(key)snprintf(g->ev_key[at],sizeof(g->ev_key[at]),"%s",key);
    else g->ev_key[at][0]=0;
    g->ev_count++;
}
#if defined(__GNUC__)||defined(__clang__)
__attribute__((unused))
#endif
static void n3g_gfx_drain_events(N3Gfx* g,N3GValue events){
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

/* ---- Cocoa window backend (macOS, blocco A) ----------------------
 * A real NSWindow driven from C11: AppKit, CoreGraphics and
 * libobjc are dlopened by absolute framework path through the
 * native pack loader (never linked, no Objective-C compilation,
 * no SDK headers -- the same isolation rule as libX11). Every
 * message goes through objc_msgSend cast to the exact typed
 * signature, so struct arguments (NSRect) and returns (NSPoint)
 * follow the platform ABI on both arm64 and x86_64.
 *
 * Drawing: each present converts the RGB framebuffer to RGBA,
 * wraps it in a CGImage (data provider owns the copy) and sets
 * it as the content view layer's contents. Events: present polls
 * NSApplication's queue non-blockingly (distantPast), translates
 * key/mouse events for whichever of our windows they target into
 * the shared event queue, and re-sends mouse events so titlebar
 * buttons and dragging keep working; key events are consumed
 * (sending them on would just beep). The close button is
 * detected by the isVisible edge (releasedWhenClosed is NO, so
 * the object stays valid). No [NSApp run]: the NOD3 frame loop
 * owns pacing, exactly like X11/Win32 present.
 *
 * Boundaries, declared: printable keys are ASCII (keyCode map
 * for named keys, same names as X11/Win32); modifier-only
 * presses and scroll-wheel events are not reported; the window
 * is fixed-size at framebuffer points (Retina scales the
 * layer); one NSApplication per process, created on first
 * window; a session without a GUI (no session dictionary, or
 * not on the console) is refused up front so "auto" can fall
 * back instead of aborting inside AppKit. AppKit is
 * main-thread only: open from another thread is the defined
 * window_unavailable (not cached -- retry on the main thread
 * works), present from another thread skips the blit and the
 * event pump and only drains already-queued events, and close
 * from another thread leaks the NSWindow rather than touching
 * AppKit off-thread. Mouse coordinates are framebuffer pixels
 * with (0,0) at the top-left, like X11/Win32. */
#if defined(__APPLE__)&&!defined(__wasi__)
#define N3G_GFX_BACKEND_NAME "cocoa"
typedef struct { double x,y; } N3GCocoaPoint;
typedef struct { double x,y,w,h; } N3GCocoaRect;
typedef void* (*N3GObjcClass)(const char*);
typedef void* (*N3GObjcSel)(const char*);
typedef void* (*N3GMsgId)(void*,void*);
typedef void* (*N3GMsgIdId)(void*,void*,void*);
typedef void* (*N3GMsgIdCStr)(void*,void*,const char*);
typedef void (*N3GMsgVoid)(void*,void*);
typedef void (*N3GMsgVoidId)(void*,void*,void*);
typedef void (*N3GMsgVoidLong)(void*,void*,long);
typedef void (*N3GMsgVoidBool)(void*,void*,signed char);
typedef signed char (*N3GMsgBool)(void*,void*);
typedef signed char (*N3GMsgBoolId)(void*,void*,void*);
typedef unsigned long (*N3GMsgULong)(void*,void*);
typedef unsigned short (*N3GMsgUShort)(void*,void*);
typedef const char* (*N3GMsgCStr)(void*,void*);
typedef N3GCocoaPoint (*N3GMsgPoint)(void*,void*);
typedef N3GCocoaPoint (*N3GMsgPointFrom)(void*,void*,
                                         N3GCocoaPoint,void*);
typedef void* (*N3GMsgWindowInit)(void*,void*,N3GCocoaRect,
                                  unsigned long,long,signed char);
typedef void* (*N3GMsgEvent)(void*,void*,unsigned long long,
                             void*,void*,signed char);
typedef void* (*N3GCGColorSpace)(void);
typedef void (*N3GCGRelease)(void*);
typedef void (*N3GCGDataRelease)(void*,const void*,size_t);
typedef void* (*N3GCGProvider)(void*,const void*,size_t,
                               N3GCGDataRelease);
typedef void* (*N3GCGImage)(size_t,size_t,size_t,size_t,size_t,
                            void*,unsigned int,void*,
                            const double*,signed char,int);
typedef void* (*N3GCGSession)(void);
typedef void* (*N3GCFDictGet)(void*,void*);
typedef signed char (*N3GCFBoolGet)(void*);
typedef struct {
    int tried,ok;
    void* msg_send;
    N3GObjcClass get_class;N3GObjcSel sel;
    N3GCGColorSpace cg_colorspace;N3GCGRelease cg_release;
    N3GCGRelease cg_provider_release;
    N3GCGProvider cg_provider;N3GCGImage cg_image;
    N3GCGSession cg_session;N3GCGRelease cf_release;
    N3GCFDictGet cf_dict_get;N3GCFBoolGet cf_bool_get;
    void* on_console_key; /* kCGSessionOnConsoleKey value */
    void* app;void* colorspace;void* runloop_mode;
    /* Classes */
    void* cls_app, *cls_window, *cls_string, *cls_date, *cls_pool;
    void* cls_thread;
    /* Selectors */
    void* s_shared_app,*s_set_policy,*s_finish_launching;
    void* s_activate,*s_alloc,*s_init_window,*s_set_title;
    void* s_set_released,*s_set_mouse_moved,*s_content_view;
    void* s_set_wants_layer,*s_layer,*s_set_contents;
    void* s_make_key,*s_center,*s_close,*s_release;
    void* s_is_visible,*s_is_miniaturized,*s_string_utf8;
    void* s_distant_past,*s_next_event,*s_send_event;
    void* s_type,*s_window,*s_key_code,*s_characters;
    void* s_utf8,*s_location,*s_convert_point,*s_drain;
    void* s_is_main,*s_init,*s_retain,*s_responds,*s_activate_new;
} N3GCocoa;
static N3GCocoa n3g_cocoa;
#define N3G_MSG(type) ((type)n3g_cocoa.msg_send)
static void n3g_cocoa_free_data(void* info,const void* data,
                                size_t size){
    (void)info;(void)size;free((void*)data);
}
static int n3g_cocoa_is_main(void){
    if(!n3g_cocoa.msg_send||!n3g_cocoa.cls_thread||
       !n3g_cocoa.s_is_main)return 0;
    return N3G_MSG(N3GMsgBool)(n3g_cocoa.cls_thread,
                                n3g_cocoa.s_is_main)!=0;
}
static int n3g_cocoa_load(void){
    if(n3g_cocoa.tried)return n3g_cocoa.ok;
    void* objc=n3g_native_open_candidate("/usr/lib/libobjc.A.dylib");
    if(!objc){n3g_cocoa.tried=1;return 0;}
    n3g_cocoa.get_class=(N3GObjcClass)(void*)
        n3g_native_sym(objc,"objc_getClass");
    n3g_cocoa.sel=(N3GObjcSel)(void*)
        n3g_native_sym(objc,"sel_registerName");
    n3g_cocoa.msg_send=n3g_native_sym(objc,"objc_msgSend");
    if(!n3g_cocoa.get_class||!n3g_cocoa.sel||
       !n3g_cocoa.msg_send){n3g_cocoa.tried=1;return 0;}
    n3g_cocoa.cls_thread=n3g_cocoa.get_class("NSThread");
    n3g_cocoa.s_is_main=n3g_cocoa.sel("isMainThread");
    if(!n3g_cocoa.cls_thread||!n3g_cocoa.s_is_main){
        n3g_cocoa.tried=1;return 0;}
    /* AppKit is main-thread only. Refuse before NSApplication
       exists, and do not cache the refusal: a later open on the
       main thread re-runs the load and can succeed. */
    if(!n3g_cocoa_is_main())return 0;
    n3g_cocoa.tried=1;
    void* appkit=n3g_native_open_candidate(
        "/System/Library/Frameworks/AppKit.framework/AppKit");
    void* cg=n3g_native_open_candidate(
        "/System/Library/Frameworks/CoreGraphics.framework/"
        "CoreGraphics");
    void* cf=n3g_native_open_candidate(
        "/System/Library/Frameworks/CoreFoundation.framework/"
        "CoreFoundation");
    if(!appkit||!cg)return 0;
    n3g_cocoa.cg_colorspace=(N3GCGColorSpace)(void*)
        n3g_native_sym(cg,"CGColorSpaceCreateDeviceRGB");
    n3g_cocoa.cg_release=(N3GCGRelease)(void*)
        n3g_native_sym(cg,"CGImageRelease");
    n3g_cocoa.cg_provider_release=(N3GCGRelease)(void*)
        n3g_native_sym(cg,"CGDataProviderRelease");
    n3g_cocoa.cg_provider=(N3GCGProvider)(void*)
        n3g_native_sym(cg,"CGDataProviderCreateWithData");
    n3g_cocoa.cg_image=(N3GCGImage)(void*)
        n3g_native_sym(cg,"CGImageCreate");
    n3g_cocoa.cg_session=(N3GCGSession)(void*)
        n3g_native_sym(cg,"CGSessionCopyCurrentDictionary");
    if(cf){
        n3g_cocoa.cf_release=(N3GCGRelease)(void*)
            n3g_native_sym(cf,"CFRelease");
        n3g_cocoa.cf_dict_get=(N3GCFDictGet)(void*)
            n3g_native_sym(cf,"CFDictionaryGetValue");
        n3g_cocoa.cf_bool_get=(N3GCFBoolGet)(void*)
            n3g_native_sym(cf,"CFBooleanGetValue");
    }
    /* kCGSessionOnConsoleKey is a CFStringRef constant: dlsym
       yields the address of the variable, not the value. */
    void** on_console=(void**)n3g_native_sym(
        cg,"kCGSessionOnConsoleKey");
    if(on_console)n3g_cocoa.on_console_key=*on_console;
    if(!n3g_cocoa.cg_colorspace||!n3g_cocoa.cg_release||
       !n3g_cocoa.cg_provider_release||!n3g_cocoa.cg_provider||
       !n3g_cocoa.cg_image||!n3g_cocoa.cg_session)return 0;
    /* No GUI session (SSH, launchd daemon): refuse before
       AppKit aborts the process trying to reach WindowServer.
       The session probe is required -- without it we cannot
       tell, and guessing would risk the abort this check
       exists to prevent, so absence is window_unavailable.
       A dictionary that says explicitly not-on-console (SSH
       while another user holds the GUI) is refused too; a
       dictionary without the key keeps the previous behavior. */
    {
        void* session=n3g_cocoa.cg_session();
        if(!session)return 0;
        int on_console_session=1;
        if(n3g_cocoa.cf_dict_get&&n3g_cocoa.cf_bool_get&&
           n3g_cocoa.on_console_key){
            void* value=n3g_cocoa.cf_dict_get(
                session,n3g_cocoa.on_console_key);
            if(value&&!n3g_cocoa.cf_bool_get(value))
                on_console_session=0;
        }
        if(n3g_cocoa.cf_release)n3g_cocoa.cf_release(session);
        if(!on_console_session)return 0;
    }
#define N3G_CLS(field,name) do{ \
    n3g_cocoa.field=n3g_cocoa.get_class(name); \
    if(!n3g_cocoa.field)return 0;}while(0)
    N3G_CLS(cls_app,"NSApplication");
    N3G_CLS(cls_window,"NSWindow");
    N3G_CLS(cls_string,"NSString");
    N3G_CLS(cls_date,"NSDate");
    N3G_CLS(cls_pool,"NSAutoreleasePool");
#undef N3G_CLS
#define N3G_SEL(field,name) do{ \
    n3g_cocoa.field=n3g_cocoa.sel(name); \
    if(!n3g_cocoa.field)return 0;}while(0)
    N3G_SEL(s_shared_app,"sharedApplication");
    N3G_SEL(s_set_policy,"setActivationPolicy:");
    N3G_SEL(s_finish_launching,"finishLaunching");
    N3G_SEL(s_activate,"activateIgnoringOtherApps:");
    N3G_SEL(s_alloc,"alloc");
    N3G_SEL(s_init_window,"initWithContentRect:styleMask:"
                           "backing:defer:");
    N3G_SEL(s_set_title,"setTitle:");
    N3G_SEL(s_set_released,"setReleasedWhenClosed:");
    N3G_SEL(s_set_mouse_moved,"setAcceptsMouseMovedEvents:");
    N3G_SEL(s_content_view,"contentView");
    N3G_SEL(s_set_wants_layer,"setWantsLayer:");
    N3G_SEL(s_layer,"layer");
    N3G_SEL(s_set_contents,"setContents:");
    N3G_SEL(s_make_key,"makeKeyAndOrderFront:");
    N3G_SEL(s_center,"center");
    N3G_SEL(s_close,"close");
    N3G_SEL(s_release,"release");
    N3G_SEL(s_is_visible,"isVisible");
    N3G_SEL(s_is_miniaturized,"isMiniaturized");
    N3G_SEL(s_string_utf8,"stringWithUTF8String:");
    N3G_SEL(s_distant_past,"distantPast");
    N3G_SEL(s_next_event,"nextEventMatchingMask:untilDate:"
                         "inMode:dequeue:");
    N3G_SEL(s_send_event,"sendEvent:");
    N3G_SEL(s_type,"type");
    N3G_SEL(s_window,"window");
    N3G_SEL(s_key_code,"keyCode");
    N3G_SEL(s_characters,"characters");
    N3G_SEL(s_utf8,"UTF8String");
    N3G_SEL(s_location,"locationInWindow");
    N3G_SEL(s_convert_point,"convertPoint:fromView:");
    N3G_SEL(s_drain,"drain");
    N3G_SEL(s_init,"init");
    N3G_SEL(s_retain,"retain");
    N3G_SEL(s_responds,"respondsToSelector:");
    N3G_SEL(s_activate_new,"activate");
#undef N3G_SEL
    n3g_cocoa.colorspace=n3g_cocoa.cg_colorspace();
    if(!n3g_cocoa.colorspace)return 0;
    /* NSDefaultRunLoopMode's value; retained for the process. */
    void* pool=N3G_MSG(N3GMsgId)(N3G_MSG(N3GMsgId)(
        n3g_cocoa.cls_pool,n3g_cocoa.s_alloc),n3g_cocoa.s_init);
    n3g_cocoa.runloop_mode=N3G_MSG(N3GMsgIdCStr)(
        n3g_cocoa.cls_string,n3g_cocoa.s_string_utf8,
        "kCFRunLoopDefaultMode");
    if(n3g_cocoa.runloop_mode)
        N3G_MSG(N3GMsgId)(n3g_cocoa.runloop_mode,
                          n3g_cocoa.s_retain);
    n3g_cocoa.app=N3G_MSG(N3GMsgId)(n3g_cocoa.cls_app,
                                    n3g_cocoa.s_shared_app);
    if(n3g_cocoa.app){
        /* NSApplicationActivationPolicyRegular = 0: a real app
           that can take keyboard focus without a bundle. */
        N3G_MSG(N3GMsgVoidLong)(n3g_cocoa.app,
                                n3g_cocoa.s_set_policy,0);
        N3G_MSG(N3GMsgVoid)(n3g_cocoa.app,
                            n3g_cocoa.s_finish_launching);
    }
    if(pool)N3G_MSG(N3GMsgVoid)(pool,n3g_cocoa.s_drain);
    if(!n3g_cocoa.app||!n3g_cocoa.runloop_mode)return 0;
    n3g_cocoa.ok=1;return 1;
}
static void* n3g_cocoa_pool(void){
    return N3G_MSG(N3GMsgId)(N3G_MSG(N3GMsgId)(
        n3g_cocoa.cls_pool,n3g_cocoa.s_alloc),n3g_cocoa.s_init);
}
static int n3g_gfx_backend_open(N3Gfx* g,const char* title){
    if(!n3g_cocoa_load())return 0;
    /* Load may have succeeded earlier on the main thread; a
       window created from a worker thread is still off-limits. */
    if(!n3g_cocoa_is_main())return 0;
    void* pool=n3g_cocoa_pool();
    N3GCocoaRect rect;rect.x=0;rect.y=0;
    rect.w=g->w;rect.h=g->h;
    void* window=N3G_MSG(N3GMsgId)(n3g_cocoa.cls_window,
                                   n3g_cocoa.s_alloc);
    if(window){
        /* titled|closable|miniaturizable, buffered, not deferred */
        window=N3G_MSG(N3GMsgWindowInit)(window,
            n3g_cocoa.s_init_window,rect,1UL|2UL|4UL,2,0);
    }
    void* view=NULL;void* layer=NULL;
    if(window){
        N3G_MSG(N3GMsgVoidBool)(window,n3g_cocoa.s_set_released,0);
        void* name=N3G_MSG(N3GMsgIdCStr)(n3g_cocoa.cls_string,
            n3g_cocoa.s_string_utf8,title);
        if(name)N3G_MSG(N3GMsgVoidId)(window,
                                      n3g_cocoa.s_set_title,name);
        N3G_MSG(N3GMsgVoidBool)(window,
                                n3g_cocoa.s_set_mouse_moved,1);
        view=N3G_MSG(N3GMsgId)(window,n3g_cocoa.s_content_view);
        if(view){
            N3G_MSG(N3GMsgVoidBool)(view,
                                    n3g_cocoa.s_set_wants_layer,1);
            layer=N3G_MSG(N3GMsgId)(view,n3g_cocoa.s_layer);
        }
    }
    if(!window||!view||!layer){
        if(window){
            N3G_MSG(N3GMsgVoid)(window,n3g_cocoa.s_close);
            N3G_MSG(N3GMsgVoid)(window,n3g_cocoa.s_release);
        }
        if(pool)N3G_MSG(N3GMsgVoid)(pool,n3g_cocoa.s_drain);
        return 0;
    }
    g->ns_window=window;g->ns_view=view;g->cocoa_visible=1;
    g->window=1;
    /* activateIgnoringOtherApps: is deprecated since macOS 14;
       use -[NSApplication activate] where it exists. */
    if(N3G_MSG(N3GMsgBoolId)(n3g_cocoa.app,n3g_cocoa.s_responds,
                             n3g_cocoa.s_activate_new))
        N3G_MSG(N3GMsgVoid)(n3g_cocoa.app,
                            n3g_cocoa.s_activate_new);
    else
        N3G_MSG(N3GMsgVoidBool)(n3g_cocoa.app,
                                n3g_cocoa.s_activate,1);
    N3G_MSG(N3GMsgVoid)(window,n3g_cocoa.s_center);
    N3G_MSG(N3GMsgVoidId)(window,n3g_cocoa.s_make_key,NULL);
    if(pool)N3G_MSG(N3GMsgVoid)(pool,n3g_cocoa.s_drain);
    return 1;
}
static void n3g_gfx_backend_close(N3Gfx* g){
    if(!g->window)return;
    if(!n3g_cocoa_is_main()){
        /* Declared boundary: closing off the main thread leaks
           the NSWindow instead of touching AppKit off-thread.
           Close on the thread that opened the window. */
        g->ns_window=NULL;g->ns_view=NULL;g->cocoa_visible=0;
        g->window=0;return;
    }
    void* pool=n3g_cocoa_pool();
    if(g->ns_window){
        N3G_MSG(N3GMsgVoid)(g->ns_window,n3g_cocoa.s_close);
        N3G_MSG(N3GMsgVoid)(g->ns_window,n3g_cocoa.s_release);
    }
    if(pool)N3G_MSG(N3GMsgVoid)(pool,n3g_cocoa.s_drain);
    g->ns_window=NULL;g->ns_view=NULL;g->cocoa_visible=0;
    g->window=0;
}
static const char* n3g_cocoa_key_name(unsigned short code){
    switch(code){
    case 123:return "Left";case 124:return "Right";
    case 126:return "Up";case 125:return "Down";
    case 53:return "Escape";case 36:return "Return";
    case 76:return "Return";case 48:return "Tab";
    case 51:return "BackSpace";case 117:return "Delete";
    case 115:return "Home";case 119:return "End";
    case 116:return "PageUp";case 121:return "PageDown";
    case 49:return "space";
    default:return NULL;
    }
}
static void n3g_cocoa_translate(N3Gfx* g,void* event,
                                unsigned long type){
    /* NSEventType: leftDown 1 leftUp 2 rightDown 3 rightUp 4
       moved 5 leftDragged 6 rightDragged 7 keyDown 10 keyUp 11
       otherDown 25 otherUp 26 otherDragged 27 */
    if(type==10||type==11){
        unsigned short code=N3G_MSG(N3GMsgUShort)(event,
            n3g_cocoa.s_key_code);
        const char* name=n3g_cocoa_key_name(code);
        char buf[2];buf[0]=0;buf[1]=0;
        if(!name){
            void* chars=N3G_MSG(N3GMsgId)(event,
                                          n3g_cocoa.s_characters);
            const char* utf8=chars?N3G_MSG(N3GMsgCStr)(chars,
                n3g_cocoa.s_utf8):NULL;
            if(utf8&&utf8[0]>=32&&utf8[0]<127&&!utf8[1]){
                buf[0]=utf8[0];name=buf;
            }
        }
        if(name)n3g_gfx_queue(g,0,0,0,0,type==10,name);
        return;
    }
    int button=0,down=0,is_mouse=1;
    if(type==1){button=1;down=1;}
    else if(type==2){button=1;}
    else if(type==3){button=3;down=1;}
    else if(type==4){button=3;}
    else if(type==25){button=2;down=1;}
    else if(type==26){button=2;}
    else if(type==5||type==6||type==7||type==27){button=0;}
    else is_mouse=0;
    if(!is_mouse)return;
    N3GCocoaPoint point=N3G_MSG(N3GMsgPoint)(event,
                                             n3g_cocoa.s_location);
    if(g->ns_view)
        point=N3G_MSG(N3GMsgPointFrom)(g->ns_view,
            n3g_cocoa.s_convert_point,point,NULL);
    /* View points have a bottom-left origin; framebuffer
       pixels are top-left, so the top row is y in [h-1,h)
       points and must map to pixel row 0, not 1. */
    n3g_gfx_queue(g,1,(int)floor(point.x),
                  (g->h-1)-(int)floor(point.y),button,down,NULL);
}
static void n3g_gfx_backend_present(N3Gfx* g,N3GValue events){
    if(!n3g_cocoa_is_main()){
        /* Declared boundary: off the main thread there is no
           blit and no event pump, only the already-queued
           events are drained. The frame hash is unaffected. */
        n3g_gfx_drain_events(g,events);return;
    }
    void* pool=n3g_cocoa_pool();
    /* Blit: RGB -> RGBA copy owned by the data provider. */
    size_t n=(size_t)g->w*g->h;
    unsigned char* rgba=(unsigned char*)malloc(n*4);
    if(rgba){
        for(size_t i=0;i<n;++i){
            rgba[i*4+0]=g->rgb[i*3+0];
            rgba[i*4+1]=g->rgb[i*3+1];
            rgba[i*4+2]=g->rgb[i*3+2];
            rgba[i*4+3]=255;
        }
        void* provider=n3g_cocoa.cg_provider(NULL,rgba,n*4,
                                             n3g_cocoa_free_data);
        void* image=NULL;
        if(provider){
            /* premultipliedLast | byteOrder32Big = RGBA bytes */
            image=n3g_cocoa.cg_image((size_t)g->w,(size_t)g->h,
                8,32,(size_t)g->w*4,n3g_cocoa.colorspace,
                1u|(4u<<12),provider,NULL,0,0);
        }
        if(image){
            void* layer=N3G_MSG(N3GMsgId)(g->ns_view,
                                          n3g_cocoa.s_layer);
            if(layer)N3G_MSG(N3GMsgVoidId)(layer,
                n3g_cocoa.s_set_contents,image);
            n3g_cocoa.cg_release(image);
        }
        if(provider)n3g_cocoa.cg_provider_release(provider);
        else free(rgba);
    }
    /* Pump the application queue without blocking. */
    int guard=0;
    while(guard++<256){
        void* past=N3G_MSG(N3GMsgId)(n3g_cocoa.cls_date,
                                     n3g_cocoa.s_distant_past);
        void* event=N3G_MSG(N3GMsgEvent)(n3g_cocoa.app,
            n3g_cocoa.s_next_event,~0ULL,past,
            n3g_cocoa.runloop_mode,1);
        if(!event)break;
        unsigned long type=N3G_MSG(N3GMsgULong)(event,
                                                n3g_cocoa.s_type);
        void* target=N3G_MSG(N3GMsgId)(event,n3g_cocoa.s_window);
        for(int i=0;i<N3G_GFX_MAX;++i){
            N3Gfx* owner=&n3g_gfx_table[i];
            if(owner->window&&owner->ns_window&&
               owner->ns_window==target){
                n3g_cocoa_translate(owner,event,type);
                break;
            }
        }
        /* Mouse (and system) events go back to AppKit so the
           titlebar, dragging and menus behave; keys are ours. */
        if(type!=10&&type!=11)
            N3G_MSG(N3GMsgVoidId)(n3g_cocoa.app,
                                  n3g_cocoa.s_send_event,event);
    }
    /* Close-button edge: visible -> not visible (and not just
       miniaturized) queues one close event for the owner. */
    for(int i=0;i<N3G_GFX_MAX;++i){
        N3Gfx* owner=&n3g_gfx_table[i];
        if(!owner->window||!owner->ns_window)continue;
        signed char visible=N3G_MSG(N3GMsgBool)(owner->ns_window,
            n3g_cocoa.s_is_visible);
        signed char mini=N3G_MSG(N3GMsgBool)(owner->ns_window,
            n3g_cocoa.s_is_miniaturized);
        if(owner->cocoa_visible&&!visible&&!mini){
            n3g_gfx_queue(owner,2,0,0,0,0,NULL);
            owner->cocoa_visible=0;
        }else if(visible)owner->cocoa_visible=1;
    }
    if(pool)N3G_MSG(N3GMsgVoid)(pool,n3g_cocoa.s_drain);
    n3g_gfx_drain_events(g,events);
}
#elif !defined(_WIN32)&&!defined(__wasi__)
/* ---- X11 window backend (POSIX, runtime-loaded, isolated) -------- */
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
        n3g_gfx_queue(g,2,0,0,0,0,NULL);return 0;
    case WM_DESTROY:
        n3g_gfx_queue(g,2,0,0,0,0,NULL);return 0;
    case WM_PAINT:
        ValidateRect(hwnd,NULL);return 0;
    case WM_KEYDOWN:case WM_SYSKEYDOWN:{
        const char* name=n3g_gfx_win_key_name(wp);
        if(name)n3g_gfx_queue(g,0,0,0,0,1,name);
        return 0;}
    case WM_KEYUP:case WM_SYSKEYUP:{
        const char* name=n3g_gfx_win_key_name(wp);
        if(name)n3g_gfx_queue(g,0,0,0,0,0,name);
        return 0;}
    case WM_CHAR:
        if(wp>=32&&wp<127){
            char buf[2];buf[0]=(char)wp;buf[1]=0;
            n3g_gfx_queue(g,0,0,0,0,1,wp==32?"space":buf);
        }
        return 0;
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        n3g_gfx_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          1,1,NULL);return 0;
    case WM_MBUTTONDOWN:
        SetCapture(hwnd);
        n3g_gfx_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          2,1,NULL);return 0;
    case WM_RBUTTONDOWN:
        SetCapture(hwnd);
        n3g_gfx_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          3,1,NULL);return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        n3g_gfx_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          1,0,NULL);return 0;
    case WM_MBUTTONUP:
        ReleaseCapture();
        n3g_gfx_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          2,0,NULL);return 0;
    case WM_RBUTTONUP:
        ReleaseCapture();
        n3g_gfx_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
                          3,0,NULL);return 0;
    case WM_MOUSEMOVE:
        n3g_gfx_queue(g,1,(short)LOWORD(lp),(short)HIWORD(lp),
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
    n3g_gfx_drain_events(g,events);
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
    const char* force_headless=getenv("NOD3_GFX_HEADLESS");
    if(force_headless&&!strcmp(force_headless,"1"))want_window=0;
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
    /* Trusted interop handles (0 headless): native_handle is
       the HWND / NSWindow / X11 Window, native_aux the Cocoa
       content NSView / X11 Display* / 0 on Win32. They exist so
       a program can declare e.g. WGL/NSOpenGL/GLX through typed
       native declarations against the real window; the pack
       still owns the window's lifetime (gfx_close). */
    double native_handle=0,native_aux=0;
    if(g->window){
#if defined(_WIN32)
        native_handle=(double)(uintptr_t)g->hwnd;
#elif defined(__APPLE__)&&!defined(__wasi__)
        native_handle=(double)(uintptr_t)g->ns_window;
        native_aux=(double)(uintptr_t)g->ns_view;
#elif !defined(__wasi__)
        native_handle=(double)g->win;
        native_aux=(double)(uintptr_t)g->display;
#endif
    }
    n3g_set(value,n3g_str("native_handle"),n3g_num(native_handle));
    n3g_set(value,n3g_str("native_aux"),n3g_num(native_aux));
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
