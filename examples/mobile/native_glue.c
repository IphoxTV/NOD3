/* NativeActivity glue for examples/mobile/sensor_app.n3
 * (SUPERARE2 blocco 5, docs/mobile.md).
 *
 * The NOD3 program is compiled from generated C11 with
 * -Dmain=nod3_app_main and linked into libmain.so. This glue runs
 * it, captures its single output line through a pipe, parses the
 * UI-data fields (8 bucket bars, mean, peak, alarm share,
 * threshold), draws them into the ANativeWindow software buffer,
 * and maps touch x position to a new threshold input (50..99),
 * re-running the program on every touch. No Java/Kotlin, no dex:
 * android.app.NativeActivity with hasCode=false.
 *
 * parse_frame/draw_frame are pure and host-tested
 * (bench/superare/blocco5_bench.py compiles this file with
 * -DNOD3_GLUE_HOST_TEST and checks pixels + parsing on x86_64).
 * The Android lifecycle/input code below the #ifdef is compile-
 * checked against the NDK and packaged in the signed APK; running
 * it needs a device/emulator (declared in docs/mobile.md).
 */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    double threshold, mean, peak, alarm_pct, bars[8];
    long alarms, checksum;
} Nod3Frame;

static int parse_field(const char* line, const char* label,
                       double* out) {
    const char* p = strstr(line, label);
    if (!p) return 0;
    p += strlen(label);
    char* end = NULL;
    double v = strtod(p, &end);
    if (end == p) return 0;
    *out = v;
    return 1;
}

static int nod3_parse_frame(const char* line, Nod3Frame* f) {
    if (!strstr(line, "nod3sensor")) return 0;
    if (!parse_field(line, "threshold ", &f->threshold)) return 0;
    if (!parse_field(line, "mean ", &f->mean)) return 0;
    if (!parse_field(line, "peak ", &f->peak)) return 0;
    if (!parse_field(line, "alarm_pct ", &f->alarm_pct)) return 0;
    double alarms = 0, checksum = 0;
    if (!parse_field(line, "alarms ", &alarms)) return 0;
    if (!parse_field(line, "checksum ", &checksum)) return 0;
    f->alarms = (long)alarms;
    f->checksum = (long)checksum;
    for (int i = 0; i < 8; ++i) {
        char label[8] = {'b', 'a', 'r', (char)('0' + i), ' ', 0, 0, 0};
        if (!parse_field(line, label, &f->bars[i])) return 0;
    }
    return 1;
}

static uint32_t rgb(int r, int g, int b) {
    return 0xff000000u | ((uint32_t)b << 16) | ((uint32_t)g << 8) |
           (uint32_t)r; /* RGBA_8888 little-endian word */
}
static void fill_rect(uint32_t* px, int w, int h, int stride,
                      int x0, int y0, int x1, int y1, uint32_t c) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) px[y * stride + x] = c;
}
/* Draws: dark background, 8 bucket bars (orange; red above the
 * threshold), threshold line, alarm share bar at the bottom. */
static void nod3_draw_frame(uint32_t* px, int w, int h, int stride,
                            const Nod3Frame* f) {
    fill_rect(px, w, h, stride, 0, 0, w, h, rgb(16, 16, 20));
    int chart_h = h * 3 / 4;
    int base = chart_h;
    int slot = w / 8;
    for (int i = 0; i < 8; ++i) {
        double v = f->bars[i];
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        int bh = (int)(v / 100.0 * (chart_h - 8));
        uint32_t c = f->bars[i] > f->threshold ? rgb(230, 60, 50)
                                               : rgb(245, 140, 30);
        fill_rect(px, w, h, stride, i * slot + slot / 8, base - bh,
                  (i + 1) * slot - slot / 8, base, c);
    }
    int ty = base - (int)(f->threshold / 100.0 * (chart_h - 8));
    fill_rect(px, w, h, stride, 0, ty - 1, w, ty + 2,
              rgb(240, 240, 240));
    int alarm_w = (int)(f->alarm_pct / 100.0 * w);
    fill_rect(px, w, h, stride, 0, h - h / 16, alarm_w, h,
              rgb(230, 60, 50));
}

#ifdef NOD3_GLUE_HOST_TEST
#include <stdio.h>
int main(void) {
    const char* line =
        "nod3sensor threshold 95 steps 200000 mean 53.5 peak 100 "
        "alarms 32000 alarm_pct 16 bar0 50 bar1 52 bar2 54 bar3 56 "
        "bar4 58 bar5 60 bar6 62 bar7 96 checksum 123456 gc 0\n";
    Nod3Frame f;
    if (!nod3_parse_frame(line, &f)) { puts("parse FAIL"); return 1; }
    if (f.threshold != 95 || f.bars[7] != 96 || f.alarms != 32000 ||
        f.checksum != 123456) { puts("fields FAIL"); return 1; }
    static uint32_t px[800 * 480];
    nod3_draw_frame(px, 800, 480, 800, &f);
    /* bar7 (96 > threshold) is red near its top; background dark */
    uint32_t bar7 = px[(360 - 300) * 800 + 750];
    uint32_t bg = px[2 * 800 + 2];
    uint32_t alarm = px[479 * 800 + 10];
    if (bar7 != rgb(230, 60, 50)) { puts("bar pixel FAIL"); return 1; }
    if (bg != rgb(16, 16, 20)) { puts("bg pixel FAIL"); return 1; }
    if (alarm != rgb(230, 60, 50)) { puts("alarm pixel FAIL"); return 1; }
    puts("glue host test PASS");
    return 0;
}
#endif

#ifdef __ANDROID__
#include <android/input.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

int nod3_app_main(int argc, char** argv);

typedef struct {
    ANativeActivity* activity;
    ANativeWindow* window;
    AInputQueue* queue;
    pthread_t thread;
    volatile int running;
    volatile int dirty;
    int threshold;
    Nod3Frame frame;
    int have_frame;
} App;

static App g_app;

/* Runs the NOD3 program with the current threshold, capturing its
 * output line. Returns 1 when a frame was parsed. */
static int run_program(App* app) {
    int fds[2];
    if (pipe(fds) != 0) return 0;
    int saved = dup(STDOUT_FILENO);
    dup2(fds[1], STDOUT_FILENO);
    char thr[16];
    snprintf(thr, sizeof(thr), "%d", app->threshold);
    char* argv[] = {(char*)"sensor_app", thr, (char*)"200000", NULL};
    int rc = nod3_app_main(3, argv);
    fflush(stdout);
    dup2(saved, STDOUT_FILENO);
    close(saved);
    close(fds[1]);
    char buf[1024];
    ssize_t n = read(fds[0], buf, sizeof(buf) - 1);
    close(fds[0]);
    if (n <= 0) return 0;
    buf[n] = 0;
    __android_log_print(ANDROID_LOG_INFO, "nod3sensor",
                        "rc=%d %s", rc, buf);
    return nod3_parse_frame(buf, &app->frame);
}

static void draw(App* app) {
    if (!app->window || !app->have_frame) return;
    ANativeWindow_setBuffersGeometry(app->window, 0, 0,
                                     WINDOW_FORMAT_RGBA_8888);
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(app->window, &buffer, NULL) != 0) return;
    nod3_draw_frame((uint32_t*)buffer.bits, buffer.width,
                    buffer.height, buffer.stride, &app->frame);
    ANativeWindow_unlockAndPost(app->window);
}

static void* app_thread(void* arg) {
    App* app = (App*)arg;
    while (app->running) {
        if (app->queue) {
            AInputEvent* event = NULL;
            while (AInputQueue_getEvent(app->queue, &event) >= 0) {
                if (AInputQueue_preDispatchEvent(app->queue, event))
                    continue;
                int handled = 0;
                if (AInputEvent_getType(event) ==
                        AINPUT_EVENT_TYPE_MOTION &&
                    app->window) {
                    float x = AMotionEvent_getX(event, 0);
                    int w = ANativeWindow_getWidth(app->window);
                    if (w > 0) {
                        int thr = 50 + (int)(49.0f * x / (float)w);
                        if (thr < 50) thr = 50;
                        if (thr > 99) thr = 99;
                        if (thr != app->threshold) {
                            app->threshold = thr;
                            app->dirty = 1;
                        }
                    }
                    handled = 1;
                }
                AInputQueue_finishEvent(app->queue, event, handled);
            }
        }
        if (app->dirty && app->window) {
            app->dirty = 0;
            app->have_frame = run_program(app);
            draw(app);
        }
        usleep(16000);
    }
    return NULL;
}

static void on_window_created(ANativeActivity* activity,
                              ANativeWindow* window) {
    App* app = (App*)activity->instance;
    app->window = window;
    app->dirty = 1;
}
static void on_window_destroyed(ANativeActivity* activity,
                                ANativeWindow* window) {
    App* app = (App*)activity->instance;
    (void)window;
    app->window = NULL;
}
static void on_queue_created(ANativeActivity* activity,
                             AInputQueue* queue) {
    App* app = (App*)activity->instance;
    app->queue = queue;
}
static void on_queue_destroyed(ANativeActivity* activity,
                               AInputQueue* queue) {
    App* app = (App*)activity->instance;
    (void)queue;
    app->queue = NULL;
}
static void on_destroy(ANativeActivity* activity) {
    App* app = (App*)activity->instance;
    app->running = 0;
    pthread_join(app->thread, NULL);
}

void ANativeActivity_onCreate(ANativeActivity* activity,
                              void* saved_state,
                              size_t saved_state_size) {
    (void)saved_state;
    (void)saved_state_size;
    memset(&g_app, 0, sizeof(g_app));
    g_app.activity = activity;
    g_app.threshold = 95;
    g_app.running = 1;
    g_app.dirty = 1;
    activity->instance = &g_app;
    activity->callbacks->onNativeWindowCreated = on_window_created;
    activity->callbacks->onNativeWindowDestroyed =
        on_window_destroyed;
    activity->callbacks->onInputQueueCreated = on_queue_created;
    activity->callbacks->onInputQueueDestroyed = on_queue_destroyed;
    activity->callbacks->onDestroy = on_destroy;
    pthread_create(&g_app.thread, NULL, app_thread, &g_app);
}
#endif /* __ANDROID__ */
