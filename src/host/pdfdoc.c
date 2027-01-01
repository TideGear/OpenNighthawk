/* pdfdoc.c - Windows.Data.Pdf from C (see pdfdoc.h).
 *
 * The few interfaces used are declared here, from the published Windows SDK interface definitions: only the SDK's C++ headers hold them, and
 * the Zig build that players run has no such headers. */
#include "pdfdoc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <objidl.h>

typedef struct { float x, y, w, h; } pdf_rect;
typedef struct { float w, h; } pdf_size;
typedef struct { uint8_t a, r, g, b; } pdf_colour;
typedef struct obj obj;
/* The six methods every Windows Runtime interface begins with. */
#define INSPECTABLE \
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(obj *, REFIID, void **); \
    ULONG (STDMETHODCALLTYPE *AddRef)(obj *); \
    ULONG (STDMETHODCALLTYPE *Release)(obj *); \
    void *iids, *class_name, *trust
typedef struct { INSPECTABLE; HRESULT (STDMETHODCALLTYPE *ActivateInstance)(obj *, obj **); } factory_vt;
typedef struct { INSPECTABLE; void *from_file, *from_file_password; HRESULT (STDMETHODCALLTYPE *LoadFromStreamAsync)(obj *, obj *, obj **); void *from_stream_password; } statics_vt;
typedef struct { INSPECTABLE; void *put_completed, *get_completed; HRESULT (STDMETHODCALLTYPE *GetResults)(obj *, obj **); } operation_vt;      /* IAsyncOperation; IAsyncAction's GetResults has no result */
typedef struct { INSPECTABLE; void *get_id; HRESULT (STDMETHODCALLTYPE *get_Status)(obj *, int *); HRESULT (STDMETHODCALLTYPE *get_ErrorCode)(obj *, HRESULT *); void *cancel, *close; } async_vt;
typedef struct { INSPECTABLE; HRESULT (STDMETHODCALLTYPE *GetPage)(obj *, UINT32, obj **); HRESULT (STDMETHODCALLTYPE *get_PageCount)(obj *, UINT32 *); void *get_password; } document_vt;
typedef struct { INSPECTABLE; void *render; HRESULT (STDMETHODCALLTYPE *RenderWithOptionsToStreamAsync)(obj *, obj *, obj *, obj **); void *prepare, *get_index;
    HRESULT (STDMETHODCALLTYPE *get_Size)(obj *, pdf_size *); void *get_dimensions, *get_rotation, *get_zoom; } page_vt;
typedef struct { INSPECTABLE; void *get_rect, *put_rect, *get_width; HRESULT (STDMETHODCALLTYPE *put_DestinationWidth)(obj *, UINT32); void *get_height;
    HRESULT (STDMETHODCALLTYPE *put_DestinationHeight)(obj *, UINT32); void *get_colour; HRESULT (STDMETHODCALLTYPE *put_BackgroundColor)(obj *, pdf_colour);
    void *get_contrast; HRESULT (STDMETHODCALLTYPE *put_IsIgnoringHighContrast)(obj *, unsigned char); void *get_encoder; HRESULT (STDMETHODCALLTYPE *put_BitmapEncoderId)(obj *, GUID); } options_vt;
struct obj { const void *vt; };
#define VT(type, o) ((const type *)(o)->vt)

static const GUID ID_STATICS = { 0x433a0b5f, 0xc007, 0x4788, { 0x90, 0xf2, 0x08, 0x14, 0x3d, 0x92, 0x25, 0x99 } };
static const GUID ID_OPTIONS = { 0x3c98056f, 0xb7cf, 0x4c29, { 0x9a, 0x04, 0x52, 0xd9, 0x02, 0x67, 0xf4, 0x25 } };
static const GUID ID_FACTORY = { 0x00000035, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID ID_ASYNC = { 0x00000036, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID ID_RSTREAM = { 0x905a0fe1, 0xbc53, 0x11df, { 0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda } };
static const GUID ID_BMP = { 0x69be8bb4, 0xd66d, 0x47c8, { 0x86, 0x5a, 0xed, 0x15, 0x89, 0x43, 0x37, 0x82 } };   /* the BMP encoder */

static struct {
    int state;                                        /* 0 not tried, 1 loaded, -1 not there */
    HRESULT (WINAPI *init)(int);
    void (WINAPI *uninit)(void);
    HRESULT (WINAPI *make_string)(const wchar_t *, UINT32, void **);
    HRESULT (WINAPI *free_string)(void *);
    HRESULT (WINAPI *factory)(void *, REFIID, void **);
    HRESULT (WINAPI *stream_on_file)(const wchar_t *, DWORD, REFIID, void **);
    HRESULT (WINAPI *stream_over)(IStream *, int, REFIID, void **);
    HRESULT (WINAPI *stream_on_memory)(HGLOBAL, BOOL, IStream **);
    HRESULT (WINAPI *memory_of)(IStream *, HGLOBAL *);
    void (WINAPI *free_libraries)(DWORD, DWORD);
} W;

struct pdfdoc { obj *doc, *options; int pages, inited; double scale; };   /* scale: what Windows multiplies an asked size by (the display's scaling) */

static FARPROC proc(HMODULE m, const char *name) { return m ? GetProcAddress(m, name) : NULL; }
static int load_system(void)
{
    if (W.state) return W.state > 0;
    const HMODULE base = LoadLibraryExW(L"combase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32), core = LoadLibraryExW(L"shcore.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32),
                  ole = LoadLibraryExW(L"ole32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
#define GET(field, module, name) *(FARPROC *)(void *)&W.field = proc(module, name)
    GET(init, base, "RoInitialize"); GET(uninit, base, "RoUninitialize"); GET(make_string, base, "WindowsCreateString"); GET(free_string, base, "WindowsDeleteString");
    GET(factory, base, "RoGetActivationFactory"); GET(stream_on_file, core, "CreateRandomAccessStreamOnFile"); GET(stream_over, core, "CreateRandomAccessStreamOverStream");
    GET(stream_on_memory, ole, "CreateStreamOnHGlobal"); GET(memory_of, ole, "GetHGlobalFromStream");
    GET(free_libraries, ole, "CoFreeUnusedLibrariesEx");
#undef GET
    W.state = W.init && W.uninit && W.make_string && W.free_string && W.factory && W.stream_on_file && W.stream_over && W.stream_on_memory && W.memory_of && W.free_libraries ? 1 : -1;
    return W.state > 0;
}

static void drop(obj **o) { if (*o) { VT(factory_vt, *o)->Release(*o); *o = NULL; } }

/* The factory of a Windows Runtime class, as the interface asked for. */
static obj *class_factory(const wchar_t *name, const GUID *id)
{
    void *s = NULL, *f = NULL;
    if (FAILED(W.make_string(name, (UINT32)wcslen(name), &s))) return NULL;
    if (FAILED(W.factory(s, id, &f))) f = NULL;
    W.free_string(s);
    return (obj *)f;
}

/* Wait for an asynchronous call (this is a worker thread: it may sleep). 1 when it completed. */
static int finished(obj *op)
{
    void *p = NULL;
    int status = 0;
    if (FAILED(VT(factory_vt, op)->QueryInterface(op, &ID_ASYNC, &p)) || !p) return 0;
    obj *info = (obj *)p;
    while (SUCCEEDED(VT(async_vt, info)->get_Status(info, &status)) && status == 0) Sleep(1);
    drop(&info);
    return status == 1;
}

pdfdoc *pdfdoc_open(const char *path, char *err, size_t errlen)
{
    wchar_t wide[1024];
    pdfdoc *d = NULL;
    obj *stream = NULL, *statics = NULL, *op = NULL, *factory = NULL, *made = NULL;
    void *p = NULL;
    UINT32 pages = 0;
    const char *why = "This Windows has no PDF component, so the manual cannot be shown here.";
    if (!load_system()) goto out;
    if (!(d = (pdfdoc *)calloc(1, sizeof *d))) goto out;
    d->inited = SUCCEEDED(W.init(1));                 /* a multithreaded apartment: the calls below complete without a message loop */
    why = "The manual file could not be opened.";
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1024)) goto out;
    if (FAILED(W.stream_on_file(wide, 0, &ID_RSTREAM, &p)) || !(stream = (obj *)p)) goto out;
    why = "This Windows has no PDF component, so the manual cannot be shown here.";      /* the "N" editions without the media pack */
    if (!(statics = class_factory(L"Windows.Data.Pdf.PdfDocument", &ID_STATICS))) goto out;
    if (!(factory = class_factory(L"Windows.Data.Pdf.PdfPageRenderOptions", &ID_FACTORY))) goto out;
    if (FAILED(VT(factory_vt, factory)->ActivateInstance(factory, &made)) || !made) goto out;
    p = NULL;
    if (FAILED(VT(factory_vt, made)->QueryInterface(made, &ID_OPTIONS, &p)) || !(d->options = (obj *)p)) goto out;
    why = "The manual file is not a PDF that Windows can read.";
    if (FAILED(VT(statics_vt, statics)->LoadFromStreamAsync(statics, stream, &op)) || !op || !finished(op)) goto out;
    if (FAILED(VT(operation_vt, op)->GetResults(op, &d->doc)) || !d->doc) goto out;
    if (FAILED(VT(document_vt, d->doc)->get_PageCount(d->doc, &pages)) || !pages) goto out;
    d->pages = (int)pages;
    d->scale = 1.0;
    why = NULL;
out:
    drop(&op); drop(&statics); drop(&factory); drop(&made); drop(&stream);
    if (why) { if (err && errlen) snprintf(err, errlen, "%s", why); pdfdoc_close(d); return NULL; }
    return d;
}

void pdfdoc_close(pdfdoc *d)
{
    if (!d) return;
    drop(&d->doc); drop(&d->options);
    if (d->inited) { W.free_libraries(0, 0); W.uninit(); }
    if (getenv("F117_PDF_TRACE")) fprintf(stderr, "[manual] closed; Windows' PDF component is %s\n", GetModuleHandleW(L"Windows.Data.Pdf.dll") ? "still loaded" : "unloaded");
    free(d);
}

int pdfdoc_pages(const pdfdoc *d) { return d ? d->pages : 0; }

static obj *get_page(pdfdoc *d, int page)
{
    obj *p = NULL;
    if (!d || page < 0 || page >= d->pages || FAILED(VT(document_vt, d->doc)->GetPage(d->doc, (UINT32)page, &p))) return NULL;
    return p;
}

int pdfdoc_page_size(pdfdoc *d, int page, float *w, float *h)
{
    pdf_size s = { 0, 0 };
    obj *p = get_page(d, page);
    if (!p) return 0;
    const int ok = SUCCEEDED(VT(page_vt, p)->get_Size(p, &s)) && s.w > 0 && s.h > 0;
    drop(&p);
    if (ok) { *w = s.w * 72 / 96; *h = s.h * 72 / 96; }              /* Windows counts in 96ths of an inch */
    return ok;
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* The BMP Windows wrote (24 or 32 bits a pixel, uncompressed, either row order), as ARGB: malloc'd, its size in w and h. */
static uint32_t *read_bmp(const uint8_t *b, size_t n, int *w, int *h)
{
    if (n < 54 || b[0] != 'B' || b[1] != 'M') return NULL;
    const uint32_t at = le32(b + 10), bits = (uint32_t)b[28] | (uint32_t)b[29] << 8;
    const int bw = (int)le32(b + 18), signed_h = (int)le32(b + 22), bh = signed_h < 0 ? -signed_h : signed_h;
    if (bw < 1 || bh < 1 || bw > 32768 || bh > 32768 || (bits != 24 && bits != 32)) return NULL;
    const size_t row = ((size_t)bw * bits / 8 + 3) & ~(size_t)3;
    if (at > n || (n - at) / row < (size_t)bh) return NULL;
    uint32_t *argb = (uint32_t *)malloc((size_t)bw * (size_t)bh * 4);
    if (!argb) return NULL;
    for (int y = 0; y < bh; y++) {
        const uint8_t *s = b + at + row * (size_t)(signed_h < 0 ? y : bh - 1 - y);
        uint32_t *t = argb + (size_t)y * (size_t)bw;
        if (bits == 32) for (int x = 0; x < bw; x++, s += 4) t[x] = 0xFF000000u | le32(s);
        else for (int x = 0; x < bw; x++, s += 3) t[x] = 0xFF000000u | (uint32_t)s[2] << 16 | (uint32_t)s[1] << 8 | s[0];
    }
    *w = bw; *h = bh;
    return argb;
}

static uint32_t *render(pdfdoc *d, obj *p, UINT32 w, UINT32 h, int *got_w, int *got_h)
{
    const pdf_colour white = { 255, 255, 255, 255 };
    const options_vt *o = VT(options_vt, d->options);
    IStream *memory = NULL;
    void *q = NULL;
    obj *out = NULL, *op = NULL;
    HGLOBAL block = NULL;
    STATSTG st;
    uint32_t *argb = NULL;
    if (FAILED(o->put_DestinationWidth(d->options, w)) || FAILED(o->put_DestinationHeight(d->options, h)) ||
        FAILED(o->put_BackgroundColor(d->options, white)) || FAILED(o->put_IsIgnoringHighContrast(d->options, 1)) || FAILED(o->put_BitmapEncoderId(d->options, ID_BMP))) return NULL;
    if (FAILED(W.stream_on_memory(NULL, TRUE, &memory)) || !memory) return NULL;
    if (SUCCEEDED(W.stream_over(memory, 0, &ID_RSTREAM, &q)) && (out = (obj *)q) != NULL &&
        SUCCEEDED(VT(page_vt, p)->RenderWithOptionsToStreamAsync(p, out, d->options, &op)) && op && finished(op) &&
        SUCCEEDED(IStream_Stat(memory, &st, STATFLAG_NONAME)) && SUCCEEDED(W.memory_of(memory, &block)) && block) {
        const uint8_t *b = (const uint8_t *)GlobalLock(block);
        if (b) { argb = read_bmp(b, (size_t)st.cbSize.QuadPart, got_w, got_h); GlobalUnlock(block); }
    }
    drop(&op); drop(&out);
    IStream_Release(memory);
    return argb;
}

uint32_t *pdfdoc_render(pdfdoc *d, int page, int w, int h, int *got_w, int *got_h)
{
    uint32_t *argb = NULL;
    obj *p = w > 0 && h > 0 && w <= 16384 && h <= 16384 ? get_page(d, page) : NULL;
    if (!p) return NULL;
    /* Windows draws an asked size times the display's scaling (180% here: 1,000 asked, 1,800 drawn). The factor is not told, so it is taken from
     * what came back, and a page drawn with a wrong one (the first, or after a move to another display) is drawn again. */
    for (int attempt = 0; attempt < 3; attempt++) {
        const double aw = w / d->scale, ah = h / d->scale;
        const UINT32 iw = aw < 1 ? 1 : (UINT32)aw, ih = ah < 1 ? 1 : (UINT32)ah;
        free(argb);
        if (!(argb = render(d, p, iw, ih, got_w, got_h))) break;
        const double seen = (double)*got_h / ih, off = seen > d->scale ? seen - d->scale : d->scale - seen;
        if (off * ih < 2.5) break;
        d->scale = seen;
    }
    drop(&p);
    return argb;
}

#elif defined(__APPLE__)
/* macOS: CoreGraphics reads PDFs itself. Declared from Apple's published headers and loaded at run time, as on Windows. */
#include <dlfcn.h>
#include <math.h>
typedef const void *cf;
typedef struct { double x, y, w, h; } cg_rect;
static struct {
    int state;
    cf (*url)(cf, const uint8_t *, long, unsigned char);
    void (*release)(cf);
    cf (*open)(cf);
    void (*close)(cf);
    size_t (*pages)(cf);
    unsigned char (*unlocked)(cf);
    cf (*page)(cf, size_t);
    cg_rect (*box)(cf, int);
    int (*rotation)(cf);
    cf (*space)(void);
    void (*space_end)(cf);
    cf (*bitmap)(void *, size_t, size_t, size_t, size_t, cf, uint32_t);
    void (*bitmap_end)(cf);
    void (*white)(cf, double, double, double, double);
    void (*fill)(cf, cg_rect);
    void (*scale)(cf, double, double);
    void (*move)(cf, double, double);
    void (*turn)(cf, double);
    void (*draw)(cf, cf);
    void (*quality)(cf, int);
} M;

struct pdfdoc { cf doc; int pages; };

static int load_system(void)
{
    if (M.state) return M.state > 0;
    void *c = dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", RTLD_NOW);
    void *g = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_NOW);
    int all = 1;
#define GET(f, from, symbol) all &= (*(void **)(void *)&M.f = from ? dlsym(from, symbol) : NULL) != NULL
    GET(url, c, "CFURLCreateFromFileSystemRepresentation"); GET(release, c, "CFRelease");
    GET(open, g, "CGPDFDocumentCreateWithURL"); GET(close, g, "CGPDFDocumentRelease"); GET(pages, g, "CGPDFDocumentGetNumberOfPages"); GET(unlocked, g, "CGPDFDocumentIsUnlocked");
    GET(page, g, "CGPDFDocumentGetPage"); GET(box, g, "CGPDFPageGetBoxRect"); GET(rotation, g, "CGPDFPageGetRotationAngle");
    GET(space, g, "CGColorSpaceCreateDeviceRGB"); GET(space_end, g, "CGColorSpaceRelease"); GET(bitmap, g, "CGBitmapContextCreate"); GET(bitmap_end, g, "CGContextRelease");
    GET(white, g, "CGContextSetRGBFillColor"); GET(fill, g, "CGContextFillRect"); GET(scale, g, "CGContextScaleCTM"); GET(move, g, "CGContextTranslateCTM");
    GET(turn, g, "CGContextRotateCTM"); GET(draw, g, "CGContextDrawPDFPage"); GET(quality, g, "CGContextSetInterpolationQuality");
#undef GET
    M.state = all ? 1 : -1;
    return all;
}

pdfdoc *pdfdoc_open(const char *path, char *err, size_t errlen)
{
    const char *why = "macOS' PDF reader did not load, so the manual cannot be shown here.";
    pdfdoc *d = NULL;
    if (load_system() && (d = (pdfdoc *)calloc(1, sizeof *d)) != NULL) {
        cf url = M.url(NULL, (const uint8_t *)path, (long)strlen(path), 0);
        why = "The manual file could not be opened, or is not a PDF that macOS can read.";
        if (url) { d->doc = M.open(url); M.release(url); }
        if (d->doc && M.unlocked(d->doc)) d->pages = (int)M.pages(d->doc);
        if (d->pages > 0) return d;
    }
    if (err && errlen) snprintf(err, errlen, "%s", why);
    pdfdoc_close(d);
    return NULL;
}

void pdfdoc_close(pdfdoc *d)
{
    if (!d) return;
    if (d->doc) M.close(d->doc);
    free(d);
}

/* A page with the part of it that is shown and its turn in quarters, clockwise. The document owns the page. */
static cf get_page(const pdfdoc *d, int page, cg_rect *box, int *quarters)
{
    cf p = d && page >= 0 && page < d->pages ? M.page(d->doc, (size_t)page + 1) : NULL;
    if (!p) return NULL;
    *box = M.box(p, 1);                                     /* kCGPDFCropBox; the whole page when the file names none */
    *quarters = ((M.rotation(p) / 90) % 4 + 4) % 4;
    return box->w > 0 && box->h > 0 ? p : NULL;
}

int pdfdoc_page_size(pdfdoc *d, int page, float *w, float *h)
{
    cg_rect b;
    int q;
    if (!get_page(d, page, &b, &q)) return 0;
    *w = (float)(q & 1 ? b.h : b.w); *h = (float)(q & 1 ? b.w : b.h);
    return 1;
}

uint32_t *pdfdoc_render(pdfdoc *d, int page, int w, int h, int *got_w, int *got_h)
{
    cg_rect b;
    int q;
    cf p = w > 0 && h > 0 && w <= 16384 && h <= 16384 ? get_page(d, page, &b, &q) : NULL;
    uint32_t *argb = p ? (uint32_t *)malloc((size_t)w * (size_t)h * 4) : NULL;
    if (!argb) return NULL;
    cf space = M.space(), c = space ? M.bitmap(argb, (size_t)w, (size_t)h, 8, (size_t)w * 4, space, 6 | 2 << 12) : NULL;   /* no alpha (skip first), 32-bit little endian: ARGB */
    if (space) M.space_end(space);
    if (!c) { free(argb); return NULL; }
    const cg_rect all = { 0, 0, w, h };
    M.white(c, 1, 1, 1, 1);
    M.fill(c, all);
    M.quality(c, 3);                                        /* kCGInterpolationHigh: the manual's pages are scans */
    M.scale(c, w / (q & 1 ? b.h : b.w), h / (q & 1 ? b.w : b.h));
    if (q == 1) M.move(c, 0, b.w); else if (q == 2) M.move(c, b.w, b.h); else if (q == 3) M.move(c, b.h, 0);
    if (q) M.turn(c, -q * 1.57079632679489661923);
    M.move(c, -b.x, -b.y);
    M.draw(c, p);
    M.bitmap_end(c);
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) argb[i] |= 0xFF000000u;
    *got_w = w; *got_h = h;
    return argb;
}

#else
/* Linux: PDFium, the PDF reader of the Chrome browser. Setup puts its one library beside the program; a player who removes it only loses the pages. The
 * few functions used are declared here, from its published fpdfview.h. */
#include <dlfcn.h>
#include <unistd.h>
static struct {
    void *lib;
    void (*init)(void), (*end)(void);
    void *(*open)(const char *, const char *);
    void (*close)(void *);
    int (*pages)(void *);
    void *(*page)(void *, int);
    void (*page_end)(void *);
    float (*width)(void *), (*height)(void *);
    void *(*bitmap)(int, int, int, void *, int);
    void (*bitmap_end)(void *);
    int (*fill)(void *, int, int, int, int, unsigned long);
    void (*draw)(void *, void *, int, int, int, int, int, int);
} M;

struct pdfdoc { void *doc; int pages; };

static int load_system(void)
{
    char path[1100];
    const ssize_t n = readlink("/proc/self/exe", path, 1024);
    char *slash;
    if (n <= 0) return 0;
    path[n] = 0;
    if (!(slash = strrchr(path, '/'))) return 0;
    strcpy(slash + 1, "libpdfium.so");
    int all = (M.lib = dlopen(path, RTLD_NOW | RTLD_LOCAL)) != NULL;
#define GET(f, symbol) all &= (*(void **)(void *)&M.f = M.lib ? dlsym(M.lib, symbol) : NULL) != NULL
    GET(init, "FPDF_InitLibrary"); GET(end, "FPDF_DestroyLibrary"); GET(open, "FPDF_LoadDocument"); GET(close, "FPDF_CloseDocument"); GET(pages, "FPDF_GetPageCount");
    GET(page, "FPDF_LoadPage"); GET(page_end, "FPDF_ClosePage"); GET(width, "FPDF_GetPageWidthF"); GET(height, "FPDF_GetPageHeightF");
    GET(bitmap, "FPDFBitmap_CreateEx"); GET(bitmap_end, "FPDFBitmap_Destroy"); GET(fill, "FPDFBitmap_FillRect"); GET(draw, "FPDF_RenderPageBitmap");
#undef GET
    if (all) { M.init(); return 1; }
    if (M.lib) dlclose(M.lib);
    M.lib = NULL;
    return 0;
}

pdfdoc *pdfdoc_open(const char *path, char *err, size_t errlen)
{
    const char *why = "libpdfium.so is not beside the game, so the manual cannot be shown. Setup installs it.";
    pdfdoc *d = (pdfdoc *)calloc(1, sizeof *d);
    if (d && load_system()) {
        why = "The manual file could not be opened, or is not a PDF that PDFium can read.";
        d->doc = M.open(path, NULL);
        if (d->doc && (d->pages = M.pages(d->doc)) > 0) return d;
    }
    if (err && errlen) snprintf(err, errlen, "%s", why);
    pdfdoc_close(d);
    return NULL;
}

void pdfdoc_close(pdfdoc *d)
{
    if (!d) return;
    if (d->doc) M.close(d->doc);
    if (M.lib) { M.end(); dlclose(M.lib); M.lib = NULL; }   /* one document at a time: the library goes with it */
    free(d);
}

int pdfdoc_page_size(pdfdoc *d, int page, float *w, float *h)
{
    void *p = d && page >= 0 && page < d->pages ? M.page(d->doc, page) : NULL;
    if (!p) return 0;
    *w = M.width(p); *h = M.height(p);
    M.page_end(p);
    return *w > 0 && *h > 0;
}

uint32_t *pdfdoc_render(pdfdoc *d, int page, int w, int h, int *got_w, int *got_h)
{
    void *p = d && page >= 0 && page < d->pages && w > 0 && h > 0 && w <= 16384 && h <= 16384 ? M.page(d->doc, page) : NULL;
    uint32_t *argb = p ? (uint32_t *)malloc((size_t)w * (size_t)h * 4) : NULL;
    void *b = argb ? M.bitmap(w, h, 3, argb, w * 4) : NULL; /* FPDFBitmap_BGRx: ARGB words with the top byte unused */
    if (b) {
        M.fill(b, 0, 0, w, h, 0xFFFFFFFFul);
        M.draw(b, p, 0, 0, w, h, 0, 1);                     /* FPDF_ANNOT: with its annotations, as Windows draws it */
        M.bitmap_end(b);
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++) argb[i] |= 0xFF000000u;
        *got_w = w; *got_h = h;
    } else { free(argb); argb = NULL; }
    if (p) M.page_end(p);
    return argb;
}
#endif

#ifndef _WIN32
int pdfdoc_pages(const pdfdoc *d) { return d ? d->pages : 0; }
#endif
