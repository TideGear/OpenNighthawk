/* test_pdfdoc.c - the manual viewer's PDF reader with a made-up file of two pages: sizes, where things are drawn, a cropped and turned page, a file that
 * is no PDF. Uses what the system has: Windows' PDF component, macOS' CoreGraphics, PDFium beside the program on Linux. Without it, 77 (skipped).
 *
 *   test_pdfdoc FOLDER               writes its file there
 *   test_pdfdoc --pages FILE OUT N   draws the first N pages of a real PDF, 1000 dots high, to OUT0.ppm... (a developer's look at another reader's work) */
#include "pdfdoc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); fails++; } } while (0)

static int write_pdf(const char *path)
{
    /* page 1: 200 x 100 points, red in the lower left quarter. Page 2: the same drawing with blue, cropped to its left 100 x 100 points' lower half and turned a quarter clockwise */
    static const char *const body[] = {
        "<</Type/Catalog/Pages 2 0 R>>", "<</Type/Pages/Kids[3 0 R 4 0 R]/Count 2>>",
        "<</Type/Page/Parent 2 0 R/MediaBox[0 0 200 100]/Contents 5 0 R/Resources<<>>>>",
        "<</Type/Page/Parent 2 0 R/MediaBox[0 0 200 100]/CropBox[0 0 100 50]/Rotate 90/Contents 6 0 R/Resources<<>>>>",
        "<</Length 26>>\nstream\n1 0 0 rg 0 0 100 50 re f  \nendstream", "<</Length 26>>\nstream\n0 0 1 rg 0 0  50 25 re f  \nendstream" };
    long at[6];
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    fputs("%PDF-1.4\n", f);
    for (int i = 0; i < 6; i++) { at[i] = ftell(f); fprintf(f, "%d 0 obj\n%s\nendobj\n", i + 1, body[i]); }
    const long xref = ftell(f);
    fputs("xref\n0 7\n0000000000 65535 f \n", f);
    for (int i = 0; i < 6; i++) fprintf(f, "%010ld 00000 n \n", at[i]);
    fprintf(f, "trailer\n<</Size 7/Root 1 0 R>>\nstartxref\n%ld\n%%%%EOF\n", xref);
    return fclose(f) == 0;
}

static uint32_t dot(const uint32_t *p, int w, int h, double x, double y) { return p[(int)(y * h) * w + (int)(x * w)]; }

int main(int argc, char **argv)
{
    char path[1000], err[200] = "";
    int w = 0, h = 0;
    float pw = 0, ph = 0;
    if (argc == 5 && !strcmp(argv[1], "--pages")) {
        pdfdoc *d = pdfdoc_open(argv[2], err, sizeof err);
        if (!d) { printf("%s\n", err); return 1; }
        printf("%d pages\n", pdfdoc_pages(d));
        for (int i = 0; i < atoi(argv[4]) && i < pdfdoc_pages(d); i++) {
            pdfdoc_page_size(d, i, &pw, &ph);
            uint32_t *p = pdfdoc_render(d, i, (int)(1000 * pw / ph + 0.5f), 1000, &w, &h);
            printf("%d: %.2f x %.2f, %d x %d\n", i, pw, ph, w, h);
            snprintf(path, sizeof path, "%s%d.ppm", argv[3], i);
            FILE *f = p ? fopen(path, "wb") : NULL;
            if (!f) return 1;
            fprintf(f, "P6 %d %d 255\n", w, h);
            for (int k = 0; k < w * h; k++) { fputc(p[k] >> 16 & 255, f); fputc(p[k] >> 8 & 255, f); fputc(p[k] & 255, f); }
            fclose(f); free(p);
        }
        pdfdoc_close(d);
        return 0;
    }
    if (argc != 2) return 2;
    snprintf(path, sizeof path, "%s/test_pdfdoc.pdf", argv[1]);
    if (!write_pdf(path)) { printf("cannot write %s\n", path); return 1; }
    pdfdoc *d = pdfdoc_open(path, err, sizeof err);
    if (!d && (strstr(err, "no PDF component") || strstr(err, "libpdfium.so is not") || strstr(err, "did not load"))) { printf("skipped: %s\n", err); return 77; }
    if (!d) { printf("%s\n", err); return 1; }
    CHECK(pdfdoc_pages(d) == 2);
    CHECK(pdfdoc_page_size(d, 0, &pw, &ph) && pw > 199.5f && pw < 200.5f && ph > 99.5f && ph < 100.5f);
    uint32_t *p = pdfdoc_render(d, 0, 400, 200, &w, &h);
    CHECK(p && w >= 399 && w <= 401 && h >= 199 && h <= 201);
    if (p) {
        CHECK(dot(p, w, h, 0.25, 0.75) == 0xFFFF0000u); CHECK(dot(p, w, h, 0.25, 0.25) == 0xFFFFFFFFu);
        CHECK(dot(p, w, h, 0.75, 0.75) == 0xFFFFFFFFu); CHECK(dot(p, w, h, 0.75, 0.25) == 0xFFFFFFFFu);
    }
    free(p);
    CHECK(pdfdoc_page_size(d, 1, &pw, &ph) && pw > 49.5f && pw < 50.5f && ph > 99.5f && ph < 100.5f);
    p = pdfdoc_render(d, 1, 200, 400, &w, &h);           /* blue was at the lower left: turned clockwise, the upper left */
    CHECK(p != NULL);
    if (p) {
        CHECK(dot(p, w, h, 0.25, 0.25) == 0xFF0000FFu); CHECK(dot(p, w, h, 0.25, 0.75) == 0xFFFFFFFFu);
        CHECK(dot(p, w, h, 0.75, 0.25) == 0xFFFFFFFFu); CHECK(dot(p, w, h, 0.75, 0.75) == 0xFFFFFFFFu);
    }
    free(p);
    CHECK(!pdfdoc_render(d, 2, 100, 100, &w, &h));
    pdfdoc_close(d);
    FILE *f = fopen(path, "wb");
    if (f) { fputs("not a PDF", f); fclose(f); }
    err[0] = 0;
    d = pdfdoc_open(path, err, sizeof err);              /* and a second opening after a close */
    CHECK(!d && err[0]);
    pdfdoc_close(d);
    remove(path);
    printf(fails ? "%d checks failed\n" : "the PDF reader passed\n", fails);
    return fails != 0;
}
