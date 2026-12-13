/* NativeActivity glue for examples/mobile/sensor_app.n3
 * (SUPERARE2 blocco 5 + Blocco D + Blocco E Android,
 * docs/mobile.md).
 *
 * The NOD3 program is compiled from generated C11 with
 * -Dmain=nod3_app_main and linked into libmain.so. This glue is
 * the whole native API base of the app; no Java/Kotlin, no dex
 * (android.app.NativeActivity with hasCode=false):
 *
 *   input     touch down/move x -> threshold 50..99, re-run;
 *             double tap or Enter/DPAD-center -> one network
 *             probe run; DPAD left/right -> threshold -/+1;
 *             Back is left unhandled (system finishes).
 *   lifecycle onStart/onResume/onPause/onStop/onDestroy,
 *             onSaveInstanceState (threshold/touches/net probes
 *             restored after process death), window focus,
 *             configuration change, low memory: counted, logged
 *             to logcat (tag "nod3sensor"), persisted, and pause
 *             stops re-runs/drawing until resume.
 *   storage   app-internal sandbox (activity->internalDataPath):
 *             the glue chdirs there and passes "nod3_state.txt"
 *             to the NOD3 program, which reads/increments/writes
 *             its run count atomically; the glue persists its own
 *             lifecycle/input counters in "nod3_glue_state.txt"
 *             (tmp file + rename). External storage path is
 *             logged only; nothing is written outside the sandbox.
 *   network   only on the explicit gesture above: the NOD3
 *             program gets host/port argv and runs one TCP
 *             connect + HTTP HEAD probe (INTERNET permission in
 *             the manifest). Never on startup or plain touch.
 *   drawing   ANativeWindow software buffer: 8 bucket bars,
 *             threshold line, alarm share, plus text labels
 *             (built-in 5x7 bitmap font, no assets).
 *   audio     (Blocco E) long press, key A or MEDIA_PLAY_PAUSE
 *             plays one synthesized 0.6 s tone whose pitch maps
 *             the alarm share (440..880 Hz) through OpenSL ES
 *             (available at minSdk 24); AAudio presence is
 *             probed with dlopen (API 26+) and only reported,
 *             never linked, so the .so still loads on API 24.
 *             Volume keys adjust the tone gain; pause stops
 *             playback, destroy tears the engine down.
 *   sensors   (Blocco E) ASensorManager accelerometer (no
 *             permission), event queue on the app looper,
 *             enabled on resume / disabled on pause, smoothed
 *             values drawn; absent sensor = declared "ACC -".
 *             Key S toggles the sensor subscription.
 *   platform  (Blocco E) AConfiguration (density, orientation,
 *             locale, SDK) and AAssetManager (bundled
 *             assets/nod3sensor.txt, FNV-1a checksum) read at
 *             create and drawn/logged; key E exports a text
 *             report to the app-specific external storage dir
 *             (externalDataPath, no permission), atomically.
 *             Input adds long-press (audio), DPAD up/down
 *             (+/-5 threshold) and the keys above.
 *
 * parse/draw/state-serialize are pure and host-tested
 * (-DNOD3_GLUE_HOST_TEST, tests/android_blocco_d_integration.py).
 * The Android code below the #ifdef is compile-checked against
 * the NDK and packaged in the APK/AAB; running it needs a
 * device/emulator (declared in docs/mobile.md).
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    double threshold, mean, peak, alarm_pct, bars[8];
    long alarms, checksum;
    long runs;       /* storage line, -1 when absent */
    long net_bytes;  /* net line, -1 when absent */
    int net_state;   /* 0 = not probed, 1 = ok, 2 = error */
    long touches;    /* filled by the glue, not the program */
    int paused;      /* filled by the glue */
    /* Blocco E, filled by the glue: */
    int audio_state; /* 0 = idle, 1 = playing, 2 = error */
    int audio_hz;
    int aaudio;      /* 1 when libaaudio.so probes present */
    int sensor_state;/* 0 = absent/off, 1 = live */
    double acc_x, acc_y, acc_z;
    int density_dpi, orientation, sdk_version;
    char locale[8];
    long asset_bytes;/* -1 when the bundled asset is missing */
    int export_state;/* 0 = never, 1 = ok, 2 = error */
} Nod3Frame;

typedef struct {
    int threshold;
    long touches, launches, resumes, pauses, net_probes;
    /* Blocco E counters; absent in Blocco D state files, which
     * still parse (the new fields default to 0). */
    long audio_plays, exports, sensor_events;
} Nod3AppState;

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

static int nod3_parse_frame(const char* text, Nod3Frame* f) {
    memset(f, 0, sizeof(*f));
    f->runs = -1;
    f->net_bytes = -1;
    f->asset_bytes = -1;
    if (!strstr(text, "nod3sensor")) return 0;
    if (!parse_field(text, "threshold ", &f->threshold)) return 0;
    if (!parse_field(text, "mean ", &f->mean)) return 0;
    if (!parse_field(text, "peak ", &f->peak)) return 0;
    if (!parse_field(text, "alarm_pct ", &f->alarm_pct)) return 0;
    double alarms = 0, checksum = 0;
    if (!parse_field(text, "alarms ", &alarms)) return 0;
    if (!parse_field(text, "checksum ", &checksum)) return 0;
    f->alarms = (long)alarms;
    f->checksum = (long)checksum;
    for (int i = 0; i < 8; ++i) {
        char label[8] = {'b', 'a', 'r', (char)('0' + i), ' ', 0, 0, 0};
        if (!parse_field(text, label, &f->bars[i])) return 0;
    }
    double runs = 0;
    if (parse_field(text, "storage ok runs ", &runs))
        f->runs = (long)runs;
    double net_bytes = 0;
    if (parse_field(text, "net ok bytes ", &net_bytes)) {
        f->net_state = 1;
        f->net_bytes = (long)net_bytes;
    } else if (strstr(text, "net error")) {
        f->net_state = 2;
    }
    return 1;
}

/* Glue state <-> one text line (persisted in the sandbox). */
static int nod3_state_serialize(const Nod3AppState* s, char* buf,
                                size_t cap) {
    int n = snprintf(buf, cap,
                     "threshold %d touches %ld launches %ld "
                     "resumes %ld pauses %ld net_probes %ld "
                     "audio_plays %ld exports %ld "
                     "sensor_events %ld\n",
                     s->threshold, s->touches, s->launches,
                     s->resumes, s->pauses, s->net_probes,
                     s->audio_plays, s->exports,
                     s->sensor_events);
    return n > 0 && (size_t)n < cap;
}

static int nod3_state_parse(const char* text, Nod3AppState* s) {
    double threshold = 0, touches = 0, launches = 0, resumes = 0,
           pauses = 0, net_probes = 0;
    if (!parse_field(text, "threshold ", &threshold)) return 0;
    if (!parse_field(text, "touches ", &touches)) return 0;
    if (!parse_field(text, "launches ", &launches)) return 0;
    if (!parse_field(text, "resumes ", &resumes)) return 0;
    if (!parse_field(text, "pauses ", &pauses)) return 0;
    if (!parse_field(text, "net_probes ", &net_probes)) return 0;
    s->threshold = (int)threshold;
    if (s->threshold < 50) s->threshold = 50;
    if (s->threshold > 99) s->threshold = 99;
    s->touches = (long)touches;
    s->launches = (long)launches;
    s->resumes = (long)resumes;
    s->pauses = (long)pauses;
    s->net_probes = (long)net_probes;
    /* Optional Blocco E fields (Blocco D files lack them). */
    double v = 0;
    s->audio_plays = parse_field(text, "audio_plays ", &v)
                         ? (long)v : 0;
    s->exports = parse_field(text, "exports ", &v) ? (long)v : 0;
    s->sensor_events =
        parse_field(text, "sensor_events ", &v) ? (long)v : 0;
    return 1;
}

/* ---- Blocco E pure helpers (host-tested) ---- */

/* FNV-1a 32-bit, for the bundled-asset checksum. */
static uint32_t nod3_fnv1a(const unsigned char* data, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

/* Alarm share -> tone pitch: 0% = 440 Hz, 100% = 880 Hz. */
static int nod3_alarm_tone_hz(double alarm_pct) {
    if (alarm_pct < 0) alarm_pct = 0;
    if (alarm_pct > 100) alarm_pct = 100;
    return 440 + (int)(440.0 * alarm_pct / 100.0);
}

/* Sine without libm (the glue links no extra math on host):
 * range-reduce to [-pi, pi], 7th-order Taylor is < 1e-4 there. */
static double nod3_sin(double x) {
    const double pi = 3.141592653589793;
    while (x > pi) x -= 2 * pi;
    while (x < -pi) x += 2 * pi;
    double x2 = x * x;
    return x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42)));
}

/* Synthesizes a mono 16-bit tone with a raised-cosine-ish
 * attack/release envelope (first/last samples are ~0, so no
 * click). Returns the peak absolute sample. */
static int nod3_synth_tone(int16_t* out, int frames, int rate_hz,
                           double hz, double gain) {
    if (gain < 0) gain = 0;
    if (gain > 1) gain = 1;
    int peak = 0;
    int fade = rate_hz / 50; /* 20 ms */
    if (fade > frames / 2) fade = frames / 2;
    for (int i = 0; i < frames; ++i) {
        double env = 1.0;
        if (fade > 0 && i < fade) env = (double)i / fade;
        if (fade > 0 && i >= frames - fade)
            env = (double)(frames - 1 - i) / fade;
        double v = nod3_sin(6.283185307179586 * hz * i / rate_hz) *
                   gain * env;
        int sample = (int)(v * 32767.0);
        if (sample > 32767) sample = 32767;
        if (sample < -32768) sample = -32768;
        out[i] = (int16_t)sample;
        int a = sample < 0 ? -sample : sample;
        if (a > peak) peak = a;
    }
    return peak;
}

enum Nod3Gesture {
    NOD3_GESTURE_NONE = 0,
    NOD3_GESTURE_TAP = 1,
    NOD3_GESTURE_LONG_PRESS = 2,
    NOD3_GESTURE_DRAG = 3
};

/* Classifies a finished touch from duration and travel. */
static int nod3_classify_gesture(int64_t duration_ms, float dx,
                                 float dy) {
    float dist2 = dx * dx + dy * dy;
    if (dist2 > 60.0f * 60.0f) return NOD3_GESTURE_DRAG;
    if (duration_ms >= 500) return NOD3_GESTURE_LONG_PRESS;
    return NOD3_GESTURE_TAP;
}

/* Exponential smoothing for accelerometer samples. */
static double nod3_acc_smooth(double prev, double sample,
                              double alpha) {
    return prev + alpha * (sample - prev);
}

/* Text report written by the export gesture (key E). */
static int nod3_export_serialize(const Nod3AppState* s,
                                 const Nod3Frame* f, char* buf,
                                 size_t cap) {
    int n = snprintf(
        buf, cap,
        "nod3sensor export\n"
        "threshold %d mean %.4f peak %.4f alarms %ld "
        "alarm_pct %.4f checksum %ld\n"
        "runs %ld touches %ld launches %ld resumes %ld "
        "pauses %ld net_probes %ld\n"
        "audio_plays %ld exports %ld sensor_events %ld\n"
        "acc %.3f %.3f %.3f sensor_state %d\n"
        "density_dpi %d orientation %d locale %s sdk %d "
        "asset_bytes %ld aaudio %d\n",
        s->threshold, f->mean, f->peak, f->alarms, f->alarm_pct,
        f->checksum, f->runs, s->touches, s->launches, s->resumes,
        s->pauses, s->net_probes, s->audio_plays, s->exports,
        s->sensor_events, f->acc_x, f->acc_y, f->acc_z,
        f->sensor_state, f->density_dpi, f->orientation,
        f->locale[0] ? f->locale : "-", f->sdk_version,
        f->asset_bytes, f->aaudio);
    return n > 0 && (size_t)n < cap;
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

/* 5x7 bitmap font, rows top to bottom, '1' = pixel on.
 * Charset order must match nod3_font_chars. */
static const char nod3_font_chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:%/-+()_=";
static const char* const nod3_font[][7] = {
    {"01110","10001","10001","11111","10001","10001","10001"}, /* A */
    {"11110","10001","10001","11110","10001","10001","11110"}, /* B */
    {"01110","10001","10000","10000","10000","10001","01110"}, /* C */
    {"11100","10010","10001","10001","10001","10010","11100"}, /* D */
    {"11111","10000","10000","11110","10000","10000","11111"}, /* E */
    {"11111","10000","10000","11110","10000","10000","10000"}, /* F */
    {"01110","10001","10000","10111","10001","10001","01111"}, /* G */
    {"10001","10001","10001","11111","10001","10001","10001"}, /* H */
    {"01110","00100","00100","00100","00100","00100","01110"}, /* I */
    {"00111","00010","00010","00010","00010","10010","01100"}, /* J */
    {"10001","10010","10100","11000","10100","10010","10001"}, /* K */
    {"10000","10000","10000","10000","10000","10000","11111"}, /* L */
    {"10001","11011","10101","10101","10001","10001","10001"}, /* M */
    {"10001","11001","10101","10011","10001","10001","10001"}, /* N */
    {"01110","10001","10001","10001","10001","10001","01110"}, /* O */
    {"11110","10001","10001","11110","10000","10000","10000"}, /* P */
    {"01110","10001","10001","10001","10101","10010","01101"}, /* Q */
    {"11110","10001","10001","11110","10100","10010","10001"}, /* R */
    {"01111","10000","10000","01110","00001","00001","11110"}, /* S */
    {"11111","00100","00100","00100","00100","00100","00100"}, /* T */
    {"10001","10001","10001","10001","10001","10001","01110"}, /* U */
    {"10001","10001","10001","10001","10001","01010","00100"}, /* V */
    {"10001","10001","10001","10101","10101","11011","10001"}, /* W */
    {"10001","01010","00100","00100","00100","01010","10001"}, /* X */
    {"10001","01010","00100","00100","00100","00100","00100"}, /* Y */
    {"11111","00001","00010","00100","01000","10000","11111"}, /* Z */
    {"01110","10001","10011","10101","11001","10001","01110"}, /* 0 */
    {"00100","01100","00100","00100","00100","00100","01110"}, /* 1 */
    {"01110","10001","00001","00110","01000","10000","11111"}, /* 2 */
    {"11111","00010","00100","00010","00001","10001","01110"}, /* 3 */
    {"00010","00110","01010","10010","11111","00010","00010"}, /* 4 */
    {"11111","10000","11110","00001","00001","10001","01110"}, /* 5 */
    {"00110","01000","10000","11110","10001","10001","01110"}, /* 6 */
    {"11111","00001","00010","00100","01000","01000","01000"}, /* 7 */
    {"01110","10001","10001","01110","10001","10001","01110"}, /* 8 */
    {"01110","10001","10001","01111","00001","00010","01100"}, /* 9 */
    {"00000","00000","00000","00000","00000","01100","01100"}, /* . */
    {"00000","01100","01100","00000","01100","01100","00000"}, /* : */
    {"11001","11010","00010","00100","01000","01011","10011"}, /* % */
    {"00001","00010","00010","00100","01000","01000","10000"}, /* / */
    {"00000","00000","00000","01110","00000","00000","00000"}, /* - */
    {"00000","00100","00100","01110","00100","00100","00000"}, /* + */
    {"00010","00100","01000","01000","01000","00100","00010"}, /* ( */
    {"01000","00100","00010","00010","00010","00100","01000"}, /* ) */
    {"00000","00000","00000","00000","00000","00000","11111"}, /* _ */
    {"00000","00000","11111","00000","11111","00000","00000"}, /* = */
};

static void draw_text(uint32_t* px, int w, int h, int stride,
                      int x, int y, int scale, uint32_t c,
                      const char* text) {
    for (const char* p = text; *p; ++p) {
        char ch = *p;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        const char* hit = strchr(nod3_font_chars, ch);
        if (hit) {
            const char* const* glyph =
                nod3_font[hit - nod3_font_chars];
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col)
                    if (glyph[row][col] == '1')
                        fill_rect(px, w, h, stride,
                                  x + col * scale, y + row * scale,
                                  x + (col + 1) * scale,
                                  y + (row + 1) * scale, c);
        }
        x += 6 * scale;
        if (x > w) break;
    }
}

/* Draws: dark background, title + stats text, 8 bucket bars
 * (orange; red above the threshold), threshold line, hint text,
 * alarm share bar at the bottom. */
static void nod3_draw_frame(uint32_t* px, int w, int h, int stride,
                            const Nod3Frame* f) {
    fill_rect(px, w, h, stride, 0, 0, w, h, rgb(16, 16, 20));
    int scale = w / 270;
    if (scale < 1) scale = 1;
    if (scale > 4) scale = 4;
    int line_h = 9 * scale;
    char buf[96];
    draw_text(px, w, h, stride, 8 * scale, 6 * scale, scale,
              rgb(245, 140, 30), "NOD3 SENSOR");
    snprintf(buf, sizeof(buf), "THR %.0f MEAN %.1f PEAK %.0f",
             f->threshold, f->mean, f->peak);
    draw_text(px, w, h, stride, 8 * scale, 6 * scale + line_h,
              scale, rgb(240, 240, 240), buf);
    snprintf(buf, sizeof(buf), "ALARMS %ld (%.1f%%)",
             f->alarms, f->alarm_pct);
    draw_text(px, w, h, stride, 8 * scale, 6 * scale + 2 * line_h,
              scale, rgb(240, 240, 240), buf);
    if (f->net_state == 1)
        snprintf(buf, sizeof(buf), "RUNS %ld TOUCH %ld NET OK %ldB",
                 f->runs, f->touches, f->net_bytes);
    else if (f->net_state == 2)
        snprintf(buf, sizeof(buf), "RUNS %ld TOUCH %ld NET ERROR",
                 f->runs, f->touches);
    else
        snprintf(buf, sizeof(buf), "RUNS %ld TOUCH %ld NET -",
                 f->runs, f->touches);
    draw_text(px, w, h, stride, 8 * scale, 6 * scale + 3 * line_h,
              scale, rgb(160, 200, 160), buf);
    if (f->paused)
        draw_text(px, w, h, stride, 8 * scale, 6 * scale + 4 * line_h,
                  scale, rgb(230, 60, 50), "PAUSED");
    /* Blocco E status lines: sensor, audio, platform, asset. */
    if (f->sensor_state == 1)
        snprintf(buf, sizeof(buf), "ACC %.1f %.1f %.1f",
                 f->acc_x, f->acc_y, f->acc_z);
    else
        snprintf(buf, sizeof(buf), "ACC -");
    draw_text(px, w, h, stride, 8 * scale, 6 * scale + 5 * line_h,
              scale, rgb(160, 190, 230), buf);
    snprintf(buf, sizeof(buf), "AUDIO %s %dHZ AAUDIO %s",
             f->audio_state == 1 ? "PLAY"
             : f->audio_state == 2 ? "ERROR" : "-",
             f->audio_hz, f->aaudio ? "YES" : "NO");
    draw_text(px, w, h, stride, 8 * scale, 6 * scale + 6 * line_h,
              scale, rgb(160, 190, 230), buf);
    snprintf(buf, sizeof(buf), "CFG %dDPI OR%d %s SDK%d",
             f->density_dpi, f->orientation,
             f->locale[0] ? f->locale : "-", f->sdk_version);
    draw_text(px, w, h, stride, 8 * scale, 6 * scale + 7 * line_h,
              scale, rgb(150, 150, 160), buf);
    snprintf(buf, sizeof(buf), "ASSET %ldB EXP %s",
             f->asset_bytes,
             f->export_state == 1 ? "OK"
             : f->export_state == 2 ? "ERROR" : "-");
    draw_text(px, w, h, stride, 8 * scale, 6 * scale + 8 * line_h,
              scale, rgb(150, 150, 160), buf);

    int chart_top = h * 3 / 8;
    int base = h * 13 / 16;
    int chart_h = base - chart_top;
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
    draw_text(px, w, h, stride, 8 * scale, base + 4 * scale, scale,
              rgb(150, 150, 160),
              "DRAG THR  2TAP NET  HOLD AUDIO");
    int alarm_w = (int)(f->alarm_pct / 100.0 * w);
    fill_rect(px, w, h, stride, 0, h - h / 16, alarm_w, h,
              rgb(230, 60, 50));
}

#ifdef NOD3_GLUE_HOST_TEST
int main(int argc, char** argv) {
    const char* text =
        "nod3sensor threshold 95 steps 200000 mean 53.5 peak 100 "
        "alarms 32000 alarm_pct 16 checksum 123456 gc 0\n"
        "bar0 50 bar1 52 bar2 54 bar3 56 "
        "bar4 58 bar5 60 bar6 62 bar7 96\n"
        "storage ok runs 3 prev_threshold 80\n"
        "net ok bytes 512 status HTTP/1.0 200 OK\n";
    Nod3Frame f;
    if (!nod3_parse_frame(text, &f)) { puts("parse FAIL"); return 1; }
    if (f.threshold != 95 || f.bars[7] != 96 || f.alarms != 32000 ||
        f.checksum != 123456 || f.runs != 3 || f.net_state != 1 ||
        f.net_bytes != 512) { puts("fields FAIL"); return 1; }
    Nod3Frame f2;
    if (!nod3_parse_frame("nod3sensor threshold 80 mean 1 peak 2 "
                          "alarms 3 alarm_pct 4 checksum 5\n"
                          "bar0 1 bar1 1 bar2 1 bar3 1 bar4 1 "
                          "bar5 1 bar6 1 bar7 1\n"
                          "net error dns_failed\n", &f2) ||
        f2.net_state != 2 || f2.runs != -1) {
        puts("net error parse FAIL"); return 1;
    }
    Nod3AppState s = {87, 12, 3, 4, 2, 1, 5, 6, 7}, back;
    char buf[256];
    if (!nod3_state_serialize(&s, buf, sizeof(buf)) ||
        !nod3_state_parse(buf, &back) ||
        back.threshold != 87 || back.touches != 12 ||
        back.launches != 3 || back.resumes != 4 ||
        back.pauses != 2 || back.net_probes != 1 ||
        back.audio_plays != 5 || back.exports != 6 ||
        back.sensor_events != 7) {
        puts("state roundtrip FAIL"); return 1;
    }
    /* Blocco D state file (no Blocco E fields) still parses. */
    Nod3AppState old_back;
    if (!nod3_state_parse("threshold 80 touches 1 launches 2 "
                          "resumes 3 pauses 1 net_probes 0\n",
                          &old_back) ||
        old_back.threshold != 80 || old_back.audio_plays != 0 ||
        old_back.exports != 0 || old_back.sensor_events != 0) {
        puts("state backward compat FAIL"); return 1;
    }
    /* Blocco E pure helpers. */
    if (nod3_fnv1a((const unsigned char*)"", 0) != 2166136261u ||
        nod3_fnv1a((const unsigned char*)"a", 1) != 3826002220u) {
        puts("fnv FAIL"); return 1;
    }
    if (nod3_alarm_tone_hz(0) != 440 ||
        nod3_alarm_tone_hz(50) != 660 ||
        nod3_alarm_tone_hz(100) != 880 ||
        nod3_alarm_tone_hz(250) != 880) {
        puts("tone hz FAIL"); return 1;
    }
    static int16_t pcm[26460]; /* 0.6 s at 44100 Hz */
    int peak = nod3_synth_tone(pcm, 26460, 44100, 660.0, 0.5);
    long energy = 0;
    for (int i = 0; i < 26460; ++i) energy += pcm[i] < 0 ? -pcm[i]
                                                          : pcm[i];
    if (peak < 15000 || peak > 16384 || pcm[0] != 0 ||
        pcm[26459] > 200 || pcm[26459] < -200 || energy == 0) {
        printf("synth FAIL peak=%d first=%d last=%d\n", peak,
               pcm[0], pcm[26459]);
        return 1;
    }
    if (nod3_classify_gesture(100, 5, 5) != NOD3_GESTURE_TAP ||
        nod3_classify_gesture(600, 5, 5) !=
            NOD3_GESTURE_LONG_PRESS ||
        nod3_classify_gesture(600, 200, 0) != NOD3_GESTURE_DRAG ||
        nod3_classify_gesture(100, 0, 200) != NOD3_GESTURE_DRAG) {
        puts("gesture FAIL"); return 1;
    }
    double smoothed = nod3_acc_smooth(0.0, 9.81, 0.25);
    if (smoothed < 2.45 || smoothed > 2.46 ||
        nod3_acc_smooth(9.81, 9.81, 0.25) != 9.81) {
        puts("acc smooth FAIL"); return 1;
    }
    f.sensor_state = 1;
    f.acc_x = 0.1; f.acc_y = -0.2; f.acc_z = 9.8;
    f.density_dpi = 420; f.orientation = 1; f.sdk_version = 34;
    snprintf(f.locale, sizeof(f.locale), "it");
    f.asset_bytes = 128; f.aaudio = 1;
    char export_buf[1024];
    if (!nod3_export_serialize(&s, &f, export_buf,
                               sizeof(export_buf)) ||
        !strstr(export_buf, "audio_plays 5 exports 6") ||
        !strstr(export_buf, "locale it sdk 34") ||
        !strstr(export_buf, "asset_bytes 128 aaudio 1")) {
        puts("export serialize FAIL"); return 1;
    }
    f.touches = 12;
    static uint32_t px[800 * 480];
    nod3_draw_frame(px, 800, 480, 800, &f);
    long red = 0, orange = 0, white = 0;
    for (int i = 0; i < 800 * 480; ++i) {
        if (px[i] == rgb(230, 60, 50)) ++red;
        else if (px[i] == rgb(245, 140, 30)) ++orange;
        else if (px[i] == rgb(240, 240, 240)) ++white;
    }
    if (px[2 * 800 + 2] != rgb(16, 16, 20)) {
        puts("bg pixel FAIL"); return 1;
    }
    /* bar7 (96 > threshold) red, other bars + title orange,
     * threshold line + stats text white: all must be present */
    if (red < 1000 || orange < 1000 || white < 500) {
        printf("draw FAIL red=%ld orange=%ld white=%ld\n",
               red, orange, white);
        return 1;
    }
    printf("glue host test PASS red=%ld orange=%ld white=%ld "
           "peak=%d energy=%ld\n", red, orange, white, peak,
           energy);
    /* Optional store screenshot: argv[1] = PPM path, rendered by
     * the same draw code at phone resolution (1080x1920). The
     * frame values are the deterministic sample frame above,
     * declared as such in docs/android-store.md. */
    if (argc >= 2) {
        enum { SW = 1080, SH = 1920 };
        static uint32_t shot[SW * SH];
        f.audio_hz = nod3_alarm_tone_hz(f.alarm_pct);
        nod3_draw_frame(shot, SW, SH, SW, &f);
        FILE* fp = fopen(argv[1], "wb");
        if (!fp) { puts("screenshot open FAIL"); return 1; }
        fprintf(fp, "P6\n%d %d\n255\n", SW, SH);
        for (int i = 0; i < SW * SH; ++i) {
            unsigned char rgb_bytes[3] = {
                (unsigned char)(shot[i] & 0xff),
                (unsigned char)((shot[i] >> 8) & 0xff),
                (unsigned char)((shot[i] >> 16) & 0xff)};
            fwrite(rgb_bytes, 1, 3, fp);
        }
        fclose(fp);
        printf("screenshot PPM %s %dx%d\n", argv[1], SW, SH);
    }
    return 0;
}
#endif

#ifdef __ANDROID__
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <android/asset_manager.h>
#include <android/configuration.h>
#include <android/input.h>
#include <android/keycodes.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <android/sensor.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, \
                                     "nod3sensor", __VA_ARGS__)

int nod3_app_main(int argc, char** argv);

typedef struct {
    ANativeActivity* activity;
    ANativeWindow* window;
    AInputQueue* queue;
    ALooper* looper;
    pthread_t thread;
    pthread_mutex_t lock;
    volatile int running;
    volatile int dirty;   /* re-run the NOD3 program */
    volatile int redraw;  /* redraw only, no re-run */
    volatile int paused;
    volatile int net_pending;
    Nod3AppState state;
    Nod3Frame frame;
    int have_frame;
    int64_t last_down_ns;
    float last_down_x, last_down_y;
    char internal_path[512];
    char external_path[512];
    /* Blocco E platform state. */
    volatile int audio_pending;
    volatile int export_pending;
    double audio_gain;
    SLObjectItf sl_engine_obj;
    SLEngineItf sl_engine;
    SLObjectItf sl_mix_obj;
    SLObjectItf sl_player_obj;
    SLPlayItf sl_play;
    SLAndroidSimpleBufferQueueItf sl_queue;
    int16_t pcm[26460]; /* 0.6 s at 44100 Hz, mono */
    ASensorManager* sensor_manager;
    const ASensor* accelerometer;
    ASensorEventQueue* sensor_queue;
    volatile int sensor_enabled;
    volatile int sensor_wanted;
    double acc_x, acc_y, acc_z;
    int density_dpi, orientation, sdk_version;
    char locale[8];
    long asset_bytes;
    uint32_t asset_checksum;
    int aaudio;
    int export_state;
    int audio_state;
    int audio_hz;
} App;

static App g_app;

static void save_state(App* app) {
    if (!app->internal_path[0]) return;
    char path[640], tmp[672], buf[256];
    snprintf(path, sizeof(path), "%s/nod3_glue_state.txt",
             app->internal_path);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (!nod3_state_serialize(&app->state, buf, sizeof(buf)))
        return;
    FILE* fp = fopen(tmp, "w");
    if (!fp) return;
    fputs(buf, fp);
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    rename(tmp, path);
}

static void load_state(App* app) {
    app->state.threshold = 95;
    if (!app->internal_path[0]) return;
    char path[640], buf[256];
    snprintf(path, sizeof(path), "%s/nod3_glue_state.txt",
             app->internal_path);
    FILE* fp = fopen(path, "r");
    if (!fp) return;
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = 0;
    Nod3AppState loaded;
    if (nod3_state_parse(buf, &loaded)) app->state = loaded;
}

static void sync_frame_platform(App* app);

/* Runs the NOD3 program in the app sandbox, capturing its output.
 * Storage argv is always passed; network argv only when the user
 * asked for a probe. Returns 1 when a frame was parsed. */
static int run_program(App* app) {
    if (app->internal_path[0]) chdir(app->internal_path);
    int fds[2];
    if (pipe(fds) != 0) return 0;
    int saved = dup(STDOUT_FILENO);
    dup2(fds[1], STDOUT_FILENO);
    char thr[16];
    snprintf(thr, sizeof(thr), "%d", app->state.threshold);
    char* argv_plain[] = {(char*)"sensor_app", thr,
                          (char*)"200000",
                          (char*)"nod3_state.txt", NULL};
    char* argv_net[] = {(char*)"sensor_app", thr,
                        (char*)"200000", (char*)"nod3_state.txt",
                        (char*)"example.com", (char*)"80", NULL};
    int probe = app->net_pending;
    app->net_pending = 0;
    int rc = probe ? nod3_app_main(6, argv_net)
                   : nod3_app_main(4, argv_plain);
    fflush(stdout);
    dup2(saved, STDOUT_FILENO);
    close(saved);
    close(fds[1]);
    char buf[2048];
    size_t total = 0;
    ssize_t n;
    while (total < sizeof(buf) - 1 &&
           (n = read(fds[0], buf + total,
                     sizeof(buf) - 1 - total)) > 0)
        total += (size_t)n;
    close(fds[0]);
    if (total == 0) return 0;
    buf[total] = 0;
    LOGI("rc=%d probe=%d %s", rc, probe, buf);
    long touches = app->state.touches;
    int paused = app->paused;
    if (!nod3_parse_frame(buf, &app->frame)) return 0;
    app->frame.touches = touches;
    app->frame.paused = paused;
    sync_frame_platform(app);
    return 1;
}

/* Copies glue-owned platform fields into the current frame
 * without re-running the NOD3 program (sensor/audio/export
 * updates must not increment its run counter). */
static void sync_frame_platform(App* app) {
    app->frame.audio_state = app->audio_state;
    app->frame.audio_hz = app->audio_hz;
    app->frame.aaudio = app->aaudio;
    app->frame.sensor_state =
        app->sensor_enabled && app->state.sensor_events > 0 ? 1 : 0;
    app->frame.acc_x = app->acc_x;
    app->frame.acc_y = app->acc_y;
    app->frame.acc_z = app->acc_z;
    app->frame.density_dpi = app->density_dpi;
    app->frame.orientation = app->orientation;
    app->frame.sdk_version = app->sdk_version;
    snprintf(app->frame.locale, sizeof(app->frame.locale), "%s",
             app->locale);
    app->frame.asset_bytes = app->asset_bytes;
    app->frame.export_state = app->export_state;
}

static void draw(App* app) {
    pthread_mutex_lock(&app->lock);
    ANativeWindow* window = app->window;
    if (window) ANativeWindow_acquire(window);
    pthread_mutex_unlock(&app->lock);
    if (!window || !app->have_frame) {
        if (window) ANativeWindow_release(window);
        return;
    }
    ANativeWindow_setBuffersGeometry(window, 0, 0,
                                     WINDOW_FORMAT_RGBA_8888);
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(window, &buffer, NULL) == 0) {
        nod3_draw_frame((uint32_t*)buffer.bits, buffer.width,
                        buffer.height, buffer.stride, &app->frame);
        ANativeWindow_unlockAndPost(window);
    }
    ANativeWindow_release(window);
}

/* ---- Blocco E: audio (OpenSL ES), sensors, platform, export ---- */

static void audio_teardown(App* app) {
    if (app->sl_player_obj) {
        (*app->sl_player_obj)->Destroy(app->sl_player_obj);
        app->sl_player_obj = NULL;
        app->sl_play = NULL;
        app->sl_queue = NULL;
    }
    if (app->sl_mix_obj) {
        (*app->sl_mix_obj)->Destroy(app->sl_mix_obj);
        app->sl_mix_obj = NULL;
    }
    if (app->sl_engine_obj) {
        (*app->sl_engine_obj)->Destroy(app->sl_engine_obj);
        app->sl_engine_obj = NULL;
        app->sl_engine = NULL;
    }
}

static int audio_init(App* app) {
    if (app->sl_engine) return 1;
    SLresult r = slCreateEngine(&app->sl_engine_obj, 0, NULL, 0,
                                NULL, NULL);
    if (r != SL_RESULT_SUCCESS) return 0;
    r = (*app->sl_engine_obj)->Realize(app->sl_engine_obj,
                                       SL_BOOLEAN_FALSE);
    if (r != SL_RESULT_SUCCESS) { audio_teardown(app); return 0; }
    r = (*app->sl_engine_obj)->GetInterface(
        app->sl_engine_obj, SL_IID_ENGINE, &app->sl_engine);
    if (r != SL_RESULT_SUCCESS) { audio_teardown(app); return 0; }
    r = (*app->sl_engine)->CreateOutputMix(app->sl_engine,
                                           &app->sl_mix_obj, 0,
                                           NULL, NULL);
    if (r != SL_RESULT_SUCCESS) { audio_teardown(app); return 0; }
    r = (*app->sl_mix_obj)->Realize(app->sl_mix_obj,
                                    SL_BOOLEAN_FALSE);
    if (r != SL_RESULT_SUCCESS) { audio_teardown(app); return 0; }
    SLDataLocator_AndroidSimpleBufferQueue locator = {
        SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, 2};
    SLDataFormat_PCM format = {
        SL_DATAFORMAT_PCM, 1, SL_SAMPLINGRATE_44_1,
        SL_PCMSAMPLEFORMAT_FIXED_16, SL_PCMSAMPLEFORMAT_FIXED_16,
        SL_SPEAKER_FRONT_CENTER, SL_BYTEORDER_LITTLEENDIAN};
    SLDataSource source = {&locator, &format};
    SLDataLocator_OutputMix mix_locator = {
        SL_DATALOCATOR_OUTPUTMIX, app->sl_mix_obj};
    SLDataSink sink = {&mix_locator, NULL};
    const SLInterfaceID ids[] = {SL_IID_BUFFERQUEUE};
    const SLboolean required[] = {SL_BOOLEAN_TRUE};
    r = (*app->sl_engine)->CreateAudioPlayer(
        app->sl_engine, &app->sl_player_obj, &source, &sink, 1,
        ids, required);
    if (r != SL_RESULT_SUCCESS) { audio_teardown(app); return 0; }
    r = (*app->sl_player_obj)->Realize(app->sl_player_obj,
                                       SL_BOOLEAN_FALSE);
    if (r != SL_RESULT_SUCCESS) { audio_teardown(app); return 0; }
    r = (*app->sl_player_obj)->GetInterface(
        app->sl_player_obj, SL_IID_PLAY, &app->sl_play);
    if (r != SL_RESULT_SUCCESS) { audio_teardown(app); return 0; }
    r = (*app->sl_player_obj)->GetInterface(
        app->sl_player_obj, SL_IID_BUFFERQUEUE, &app->sl_queue);
    if (r != SL_RESULT_SUCCESS) { audio_teardown(app); return 0; }
    LOGI("audio OpenSL ES ready (44100 Hz mono)");
    return 1;
}

static void audio_stop(App* app) {
    if (app->sl_play)
        (*app->sl_play)->SetPlayState(app->sl_play,
                                      SL_PLAYSTATE_STOPPED);
    if (app->sl_queue) (*app->sl_queue)->Clear(app->sl_queue);
    if (app->audio_state == 1) app->audio_state = 0;
}

/* Plays the alarm-pitch tone; called on the app thread only. */
static void audio_play_tone(App* app) {
    double alarm_pct = app->have_frame ? app->frame.alarm_pct : 0;
    app->audio_hz = nod3_alarm_tone_hz(alarm_pct);
    if (!audio_init(app)) {
        app->audio_state = 2;
        LOGI("audio init failed");
        return;
    }
    int frames = (int)(sizeof(app->pcm) / sizeof(app->pcm[0]));
    int peak = nod3_synth_tone(app->pcm, frames, 44100,
                               app->audio_hz, app->audio_gain);
    audio_stop(app);
    SLresult r = (*app->sl_queue)->Enqueue(
        app->sl_queue, app->pcm, (SLuint32)(frames * 2));
    if (r == SL_RESULT_SUCCESS)
        r = (*app->sl_play)->SetPlayState(app->sl_play,
                                          SL_PLAYSTATE_PLAYING);
    app->audio_state = r == SL_RESULT_SUCCESS ? 1 : 2;
    if (app->audio_state == 1) {
        app->state.audio_plays++;
        save_state(app);
    }
    LOGI("audio tone hz=%d gain=%.2f peak=%d state=%d plays=%ld",
         app->audio_hz, app->audio_gain, peak, app->audio_state,
         app->state.audio_plays);
}

static void request_audio(App* app) {
    app->audio_pending = 1;
    app->redraw = 1;
    LOGI("audio requested");
}

/* AAudio exists from API 26; probe it, never link it, so the
 * library still loads at minSdk 24. */
static int probe_aaudio(void) {
    void* handle = dlopen("libaaudio.so", RTLD_NOW);
    if (!handle) return 0;
    void* symbol = dlsym(handle, "AAudio_createStreamBuilder");
    dlclose(handle);
    return symbol != NULL;
}

static void sensor_set_enabled(App* app, int enabled) {
    if (!app->sensor_queue || !app->accelerometer) {
        app->sensor_enabled = 0;
        return;
    }
    if (enabled && !app->sensor_enabled) {
        ASensorEventQueue_enableSensor(app->sensor_queue,
                                       app->accelerometer);
        ASensorEventQueue_setEventRate(app->sensor_queue,
                                       app->accelerometer,
                                       200000); /* 5 Hz */
        app->sensor_enabled = 1;
        LOGI("sensor accelerometer enabled name=%s vendor=%s",
             ASensor_getName(app->accelerometer),
             ASensor_getVendor(app->accelerometer));
    } else if (!enabled && app->sensor_enabled) {
        ASensorEventQueue_disableSensor(app->sensor_queue,
                                        app->accelerometer);
        app->sensor_enabled = 0;
        LOGI("sensor accelerometer disabled events=%ld",
             app->state.sensor_events);
    }
}

static void drain_sensors(App* app) {
    if (!app->sensor_queue || !app->sensor_enabled) return;
    ASensorEvent events[16];
    ssize_t n;
    while ((n = ASensorEventQueue_getEvents(app->sensor_queue,
                                            events, 16)) > 0) {
        for (ssize_t i = 0; i < n; ++i) {
            if (events[i].type != ASENSOR_TYPE_ACCELEROMETER)
                continue;
            app->acc_x = nod3_acc_smooth(app->acc_x,
                                         events[i].acceleration.x,
                                         0.25);
            app->acc_y = nod3_acc_smooth(app->acc_y,
                                         events[i].acceleration.y,
                                         0.25);
            app->acc_z = nod3_acc_smooth(app->acc_z,
                                         events[i].acceleration.z,
                                         0.25);
            app->state.sensor_events++;
        }
        app->redraw = 1;
    }
}

/* AConfiguration + AAssetManager snapshot at create/config. */
static void read_platform(App* app, ANativeActivity* activity) {
    app->sdk_version = activity->sdkVersion;
    AConfiguration* config = AConfiguration_new();
    if (config) {
        AConfiguration_fromAssetManager(config,
                                        activity->assetManager);
        app->density_dpi = AConfiguration_getDensity(config);
        app->orientation = AConfiguration_getOrientation(config);
        char language[4] = {0, 0, 0, 0};
        char country[4] = {0, 0, 0, 0};
        AConfiguration_getLanguage(config, language);
        AConfiguration_getCountry(config, country);
        if (language[0])
            snprintf(app->locale, sizeof(app->locale), "%s%s%s",
                     language, country[0] ? "-" : "", country);
        AConfiguration_delete(config);
    }
    app->asset_bytes = -1;
    AAsset* asset = AAssetManager_open(activity->assetManager,
                                       "nod3sensor.txt",
                                       AASSET_MODE_BUFFER);
    if (asset) {
        off_t length = AAsset_getLength(asset);
        const void* data = AAsset_getBuffer(asset);
        if (data && length >= 0) {
            app->asset_bytes = (long)length;
            app->asset_checksum = nod3_fnv1a(
                (const unsigned char*)data, (size_t)length);
        }
        AAsset_close(asset);
    }
    LOGI("platform sdk=%d density=%d orientation=%d locale=%s "
         "asset_bytes=%ld asset_fnv=%u aaudio=%d",
         app->sdk_version, app->density_dpi, app->orientation,
         app->locale, app->asset_bytes, app->asset_checksum,
         app->aaudio);
}

/* Export to app-specific external storage (no permission). */
static void export_report(App* app) {
    if (!app->external_path[0] || !app->have_frame) {
        app->export_state = 2;
        LOGI("export failed: no external path or frame");
        return;
    }
    char path[640], tmp[672], buf[1024];
    snprintf(path, sizeof(path), "%s/nod3sensor_export.txt",
             app->external_path);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (!nod3_export_serialize(&app->state, &app->frame, buf,
                               sizeof(buf))) {
        app->export_state = 2;
        return;
    }
    FILE* fp = fopen(tmp, "w");
    if (!fp) {
        app->export_state = 2;
        LOGI("export failed: fopen %s", tmp);
        return;
    }
    fputs(buf, fp);
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    if (rename(tmp, path) != 0) {
        app->export_state = 2;
        LOGI("export failed: rename to %s", path);
        return;
    }
    app->export_state = 1;
    app->state.exports++;
    save_state(app);
    LOGI("export ok %s exports=%ld", path, app->state.exports);
}

static void request_net_probe(App* app) {
    app->state.net_probes++;
    app->net_pending = 1;
    app->dirty = 1;
    save_state(app);
    LOGI("net probe requested (%ld)", app->state.net_probes);
}

static int handle_motion(App* app, AInputEvent* event) {
    int32_t action = AMotionEvent_getAction(event) &
                     AMOTION_EVENT_ACTION_MASK;
    if (action != AMOTION_EVENT_ACTION_DOWN &&
        action != AMOTION_EVENT_ACTION_MOVE &&
        action != AMOTION_EVENT_ACTION_UP)
        return 1;
    float x = AMotionEvent_getX(event, 0);
    float y = AMotionEvent_getY(event, 0);
    if (action == AMOTION_EVENT_ACTION_UP) {
        int64_t duration_ms =
            (AMotionEvent_getEventTime(event) -
             app->last_down_ns) / 1000000LL;
        int gesture = nod3_classify_gesture(
            duration_ms, x - app->last_down_x,
            y - app->last_down_y);
        LOGI("touch up gesture=%d duration_ms=%lld", gesture,
             (long long)duration_ms);
        if (gesture == NOD3_GESTURE_LONG_PRESS)
            request_audio(app);
        return 1;
    }
    if (action == AMOTION_EVENT_ACTION_DOWN) {
        int64_t now = AMotionEvent_getEventTime(event);
        float dx = x - app->last_down_x;
        float dy = y - app->last_down_y;
        int double_tap =
            app->last_down_ns > 0 &&
            now - app->last_down_ns < 400000000LL &&
            dx * dx + dy * dy < 120.0f * 120.0f;
        app->last_down_ns = now;
        app->last_down_x = x;
        app->last_down_y = y;
        app->state.touches++;
        if (double_tap) {
            request_net_probe(app);
            return 1;
        }
        save_state(app);
    }
    pthread_mutex_lock(&app->lock);
    int w = app->window ? ANativeWindow_getWidth(app->window) : 0;
    pthread_mutex_unlock(&app->lock);
    if (w > 0) {
        int thr = 50 + (int)(49.0f * x / (float)w);
        if (thr < 50) thr = 50;
        if (thr > 99) thr = 99;
        if (thr != app->state.threshold) {
            app->state.threshold = thr;
            app->dirty = 1;
        }
    }
    return 1;
}

static int handle_key(App* app, AInputEvent* event) {
    if (AKeyEvent_getAction(event) != AKEY_EVENT_ACTION_DOWN)
        return 1;
    int32_t code = AKeyEvent_getKeyCode(event);
    switch (code) {
    case AKEYCODE_DPAD_LEFT:
        if (app->state.threshold > 50) app->state.threshold--;
        app->dirty = 1;
        return 1;
    case AKEYCODE_DPAD_RIGHT:
        if (app->state.threshold < 99) app->state.threshold++;
        app->dirty = 1;
        return 1;
    case AKEYCODE_DPAD_UP:
        app->state.threshold += 5;
        if (app->state.threshold > 99) app->state.threshold = 99;
        app->dirty = 1;
        return 1;
    case AKEYCODE_DPAD_DOWN:
        app->state.threshold -= 5;
        if (app->state.threshold < 50) app->state.threshold = 50;
        app->dirty = 1;
        return 1;
    case AKEYCODE_DPAD_CENTER:
    case AKEYCODE_ENTER:
    case AKEYCODE_NUMPAD_ENTER:
        request_net_probe(app);
        return 1;
    case AKEYCODE_A:
    case AKEYCODE_MEDIA_PLAY_PAUSE:
        request_audio(app);
        return 1;
    case AKEYCODE_E:
        app->export_pending = 1;
        app->redraw = 1;
        return 1;
    case AKEYCODE_S:
        app->sensor_wanted = !app->sensor_wanted;
        sensor_set_enabled(app, app->sensor_wanted &&
                                      !app->paused);
        app->redraw = 1;
        LOGI("sensor wanted=%d", app->sensor_wanted);
        return 1;
    case AKEYCODE_VOLUME_UP:
        app->audio_gain += 0.1;
        if (app->audio_gain > 1.0) app->audio_gain = 1.0;
        LOGI("audio gain %.2f", app->audio_gain);
        return 1;
    case AKEYCODE_VOLUME_DOWN:
        app->audio_gain -= 0.1;
        if (app->audio_gain < 0.0) app->audio_gain = 0.0;
        LOGI("audio gain %.2f", app->audio_gain);
        return 1;
    case AKEYCODE_BACK:
        return 0; /* system finishes the activity */
    default:
        return 0;
    }
}

static void drain_input(App* app) {
    pthread_mutex_lock(&app->lock);
    AInputQueue* queue = app->queue;
    pthread_mutex_unlock(&app->lock);
    if (!queue) return;
    AInputEvent* event = NULL;
    while (AInputQueue_getEvent(queue, &event) >= 0) {
        if (AInputQueue_preDispatchEvent(queue, event)) continue;
        int handled = 0;
        int32_t type = AInputEvent_getType(event);
        if (type == AINPUT_EVENT_TYPE_MOTION)
            handled = handle_motion(app, event);
        else if (type == AINPUT_EVENT_TYPE_KEY)
            handled = handle_key(app, event);
        AInputQueue_finishEvent(queue, event, handled);
    }
}

static void* app_thread(void* arg) {
    App* app = (App*)arg;
    app->looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    pthread_mutex_lock(&app->lock);
    if (app->queue && app->looper)
        AInputQueue_attachLooper(app->queue, app->looper, 1,
                                 NULL, NULL);
    pthread_mutex_unlock(&app->lock);
    /* Sensor event queue on this thread's looper (ident 2). */
    if (app->sensor_manager && app->accelerometer && app->looper) {
        app->sensor_queue = ASensorManager_createEventQueue(
            app->sensor_manager, app->looper, 2, NULL, NULL);
        if (app->sensor_queue && app->sensor_wanted &&
            !app->paused)
            sensor_set_enabled(app, 1);
    }
    while (app->running) {
        if (app->looper)
            ALooper_pollOnce(16, NULL, NULL, NULL);
        else
            usleep(16000);
        drain_input(app);
        drain_sensors(app);
        if (app->audio_pending && !app->paused) {
            app->audio_pending = 0;
            audio_play_tone(app);
            app->redraw = 1;
        }
        if (app->export_pending) {
            app->export_pending = 0;
            export_report(app);
            app->redraw = 1;
        }
        if (app->redraw && !app->paused && app->have_frame) {
            app->redraw = 0;
            sync_frame_platform(app);
            draw(app);
        }
        if (app->dirty && !app->paused) {
            pthread_mutex_lock(&app->lock);
            int have_window = app->window != NULL;
            pthread_mutex_unlock(&app->lock);
            if (have_window) {
                app->dirty = 0;
                app->have_frame = run_program(app);
                draw(app);
            }
        }
    }
    sensor_set_enabled(app, 0);
    if (app->sensor_queue) {
        ASensorManager_destroyEventQueue(app->sensor_manager,
                                         app->sensor_queue);
        app->sensor_queue = NULL;
    }
    audio_stop(app);
    audio_teardown(app);
    return NULL;
}

static void lifecycle(App* app, const char* name) {
    LOGI("lifecycle %s threshold=%d touches=%ld launches=%ld "
         "resumes=%ld pauses=%ld net_probes=%ld",
         name, app->state.threshold, app->state.touches,
         app->state.launches, app->state.resumes,
         app->state.pauses, app->state.net_probes);
}

static void on_start(ANativeActivity* activity) {
    lifecycle((App*)activity->instance, "onStart");
}
static void on_resume(ANativeActivity* activity) {
    App* app = (App*)activity->instance;
    app->state.resumes++;
    app->paused = 0;
    if (app->sensor_wanted) sensor_set_enabled(app, 1);
    app->dirty = 1;
    lifecycle(app, "onResume");
}
static void on_pause(ANativeActivity* activity) {
    App* app = (App*)activity->instance;
    app->state.pauses++;
    app->paused = 1;
    sensor_set_enabled(app, 0);
    app->audio_pending = 0;
    audio_stop(app);
    if (app->have_frame) {
        app->frame.paused = 1;
        draw(app);
    }
    save_state(app);
    lifecycle(app, "onPause");
}
static void on_stop(ANativeActivity* activity) {
    App* app = (App*)activity->instance;
    save_state(app);
    lifecycle(app, "onStop");
}
static void* on_save_instance_state(ANativeActivity* activity,
                                    size_t* out_size) {
    App* app = (App*)activity->instance;
    Nod3AppState* saved = malloc(sizeof(*saved));
    if (!saved) {
        *out_size = 0;
        return NULL;
    }
    *saved = app->state;
    *out_size = sizeof(*saved);
    lifecycle(app, "onSaveInstanceState");
    return saved;
}
static void on_window_focus_changed(ANativeActivity* activity,
                                    int has_focus) {
    App* app = (App*)activity->instance;
    LOGI("lifecycle onWindowFocusChanged focus=%d", has_focus);
    if (has_focus) app->dirty = 1;
}
static void on_configuration_changed(ANativeActivity* activity) {
    App* app = (App*)activity->instance;
    read_platform(app, activity);
    app->dirty = 1;
    lifecycle(app, "onConfigurationChanged");
}
static void on_low_memory(ANativeActivity* activity) {
    lifecycle((App*)activity->instance, "onLowMemory");
}
static void on_window_created(ANativeActivity* activity,
                              ANativeWindow* window) {
    App* app = (App*)activity->instance;
    pthread_mutex_lock(&app->lock);
    app->window = window;
    pthread_mutex_unlock(&app->lock);
    app->dirty = 1;
    lifecycle(app, "onNativeWindowCreated");
}
static void on_window_resized(ANativeActivity* activity,
                              ANativeWindow* window) {
    (void)window;
    App* app = (App*)activity->instance;
    app->dirty = 1;
    lifecycle(app, "onNativeWindowResized");
}
static void on_window_destroyed(ANativeActivity* activity,
                                ANativeWindow* window) {
    App* app = (App*)activity->instance;
    (void)window;
    pthread_mutex_lock(&app->lock);
    app->window = NULL;
    pthread_mutex_unlock(&app->lock);
    lifecycle(app, "onNativeWindowDestroyed");
}
static void on_queue_created(ANativeActivity* activity,
                             AInputQueue* queue) {
    App* app = (App*)activity->instance;
    pthread_mutex_lock(&app->lock);
    app->queue = queue;
    if (app->looper)
        AInputQueue_attachLooper(queue, app->looper, 1, NULL, NULL);
    pthread_mutex_unlock(&app->lock);
    lifecycle(app, "onInputQueueCreated");
}
static void on_queue_destroyed(ANativeActivity* activity,
                               AInputQueue* queue) {
    App* app = (App*)activity->instance;
    pthread_mutex_lock(&app->lock);
    if (app->looper) AInputQueue_detachLooper(queue);
    app->queue = NULL;
    pthread_mutex_unlock(&app->lock);
    lifecycle(app, "onInputQueueDestroyed");
}
static void on_destroy(ANativeActivity* activity) {
    App* app = (App*)activity->instance;
    save_state(app);
    lifecycle(app, "onDestroy");
    app->running = 0;
    if (app->looper) ALooper_wake(app->looper);
    pthread_join(app->thread, NULL);
    pthread_mutex_destroy(&app->lock);
}

void ANativeActivity_onCreate(ANativeActivity* activity,
                              void* saved_state,
                              size_t saved_state_size) {
    memset(&g_app, 0, sizeof(g_app));
    g_app.activity = activity;
    g_app.running = 1;
    g_app.dirty = 1;
    pthread_mutex_init(&g_app.lock, NULL);
    if (activity->internalDataPath)
        snprintf(g_app.internal_path,
                 sizeof(g_app.internal_path), "%s",
                 activity->internalDataPath);
    if (activity->externalDataPath)
        snprintf(g_app.external_path,
                 sizeof(g_app.external_path), "%s",
                 activity->externalDataPath);
    g_app.audio_gain = 0.5;
    g_app.sensor_wanted = 1;
    g_app.asset_bytes = -1;
    g_app.aaudio = probe_aaudio();
    g_app.sensor_manager = ASensorManager_getInstance();
    if (g_app.sensor_manager)
        g_app.accelerometer = ASensorManager_getDefaultSensor(
            g_app.sensor_manager, ASENSOR_TYPE_ACCELEROMETER);
    LOGI("sensor accelerometer %s",
         g_app.accelerometer ? "present" : "absent");
    read_platform(&g_app, activity);
    load_state(&g_app);
    if (saved_state && saved_state_size == sizeof(Nod3AppState)) {
        /* Restored after process death: instance state wins. */
        g_app.state = *(Nod3AppState*)saved_state;
        LOGI("restored instance state threshold=%d",
             g_app.state.threshold);
    }
    g_app.state.launches++;
    LOGI("onCreate internal=%s external=%s sdk=%d",
         activity->internalDataPath ? activity->internalDataPath
                                    : "(null)",
         activity->externalDataPath ? activity->externalDataPath
                                    : "(null)",
         activity->sdkVersion);
    save_state(&g_app);
    activity->instance = &g_app;
    activity->callbacks->onStart = on_start;
    activity->callbacks->onResume = on_resume;
    activity->callbacks->onSaveInstanceState =
        on_save_instance_state;
    activity->callbacks->onPause = on_pause;
    activity->callbacks->onStop = on_stop;
    activity->callbacks->onDestroy = on_destroy;
    activity->callbacks->onWindowFocusChanged =
        on_window_focus_changed;
    activity->callbacks->onNativeWindowCreated = on_window_created;
    activity->callbacks->onNativeWindowResized = on_window_resized;
    activity->callbacks->onNativeWindowDestroyed =
        on_window_destroyed;
    activity->callbacks->onInputQueueCreated = on_queue_created;
    activity->callbacks->onInputQueueDestroyed = on_queue_destroyed;
    activity->callbacks->onConfigurationChanged =
        on_configuration_changed;
    activity->callbacks->onLowMemory = on_low_memory;
    pthread_create(&g_app.thread, NULL, app_thread, &g_app);
}
#endif /* __ANDROID__ */
