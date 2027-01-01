#include "nearclip.h"
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int failed;
#define CHECK(v) do { if (!(v)) { fprintf(stderr,"line %d: %s\n",__LINE__,#v);failed++; } } while (0)

int main(int argc, char **argv)
{
    /* Exact integer crossing plus the negative projection's lost low byte. */
    const int32_t front[3] = { 0x12345, -0x12345, 0x20001 };
    const int32_t behind[3] = { 0x12344, -0x12346, -0x10000 };
    int32_t coarse[2] = { 99, 99 };
    double fine[2] = { 99, 99 };
    CHECK(present_near_crossing(front,behind,coarse,fine)==1);
    CHECK(coarse[0]==582 && coarse[1]==-584);
    CHECK(fine[0]==0x12345/128.0 && fine[1]==-0x12345/128.0);
    CHECK(fine[0]>=coarse[0] && fine[0]<coarse[0]+2);
    CHECK(fine[1]>=coarse[1] && fine[1]<coarse[1]+2);
    CHECK(front[0]==0x12345 && behind[1]==-0x12346);

    /* ADD overflow occurs before SAR: this is not a wide analytic average. */
    const int32_t wrapf[3] = { INT32_MAX, INT32_MIN, 0x20000 };
    const int32_t wrapb[3] = { INT32_MAX, INT32_MIN, -0x10000 };
    CHECK(present_near_crossing(wrapf,wrapb,coarse,fine)==1);
    CHECK(coarse[0]==-2 && coarse[1]==0 && fine[0]==-1/128.0 && fine[1]==0);

    /* One halving updates the visible endpoint, then finds the accepted z band. */
    const int32_t deepf[3] = { 1024, 2048, 0x80000 };
    const int32_t deepb[3] = { 0, 0, -0x20000 };
    CHECK(present_near_crossing(deepf,deepb,coarse,fine)==2);
    CHECK(coarse[0]==2 && coarse[1]==4 && fine[0]==2 && fine[1]==4);

    /* A pair which never reaches the accepted band must leave outputs alone. */
    const int32_t invalid[3] = { 0, 0, 0x20000 };
    const int32_t saved[2] = { coarse[0], coarse[1] };
    const double saved_fine[2] = { fine[0], fine[1] };
    CHECK(present_near_crossing(invalid,invalid,coarse,fine)==0);
    CHECK(!memcmp(saved,coarse,sizeof saved) && !memcmp(saved_fine,fine,sizeof saved_fine));
    /* Orthographic icons can have Z=0. SAR rounds from the last high-word
     * bit toward positive infinity, including negative half-way values. */
    const int32_t ortho[3] = { 5*65536+32768, -5*65536+32768, 0 };
    CHECK(present_ortho_project(ortho,17,coarse,fine));
    CHECK(coarse[0]==3 && coarse[1]==-2 && fine[0]==2.75 && fine[1]==-2.25);
    CHECK(present_ortho_project(ortho,16,coarse,fine));
    CHECK(coarse[0]==5 && coarse[1]==-5 && fine[0]==5.5 && fine[1]==-4.5);
    const int32_t icon[3] = { -25*2097152+524288, 25*2097152+524288, 0 };
    CHECK(present_ortho_project(icon,21,coarse,fine));
    CHECK(coarse[0]==-25 && coarse[1]==25 && fine[0]==-24.75 && fine[1]==25.25);
    CHECK(present_ortho_project(icon,31,coarse,fine));
    CHECK(coarse[0]==0 && coarse[1]==0);
    for(int shift=1;shift<16;shift++) {
        CHECK(present_ortho_project(icon,shift,coarse,fine));
        for(int k=0;k<2;k++) {
            const int32_t expected=(int16_t)((uint16_t)((uint32_t)icon[k]>>16)<<(16-shift));
            CHECK(coarse[k]==expected && fine[k]==expected);
        }
    }
    CHECK(!present_ortho_project(icon,0,coarse,fine));
    /* D220: two 128 km pieces of the map, side by side, at every zoom (shift 0Eh at the closest). Each is 1,024 units to a side of its middle;
     * the middle goes through the camera's short "1.0" (7FFEh), the corner through that times the piece's own (7FFCh); up, 8000h and 7FFEh. The original leaves a gap at
     * the two closest zooms; placed exactly, both edges are the same number, and it is the map's own. */
    for (int shift = 14; shift <= 21; shift++)
        for (int middle = -3000; middle <= 1000; middle += 37) {
            /* the map's centre a quarter, a half or three quarters of a unit on */
            const int part = (middle & 3) * 0x2000, place = (middle & 3);
            const int32_t left[3] = { middle*0x7FFE + 1024*0x7FFC + part, -(middle*0x8000 + 1024*0x7FFE + part), 0 };
            const int32_t right[3] = { (middle+2048)*0x7FFE - 1024*0x7FFC + part, -((middle+2048)*0x8000 - 1024*0x7FFE + part), 0 };
            double l[2], r[2]; int32_t cl[2], cr[2];
            CHECK(present_ortho_exact(left,shift,l) && present_ortho_exact(right,shift,r));
            CHECK(l[0]==r[0] && l[1]==r[1] && l[0]==(middle+1024+place/4.0)*32768.0/(1u<<shift) && l[1]==-l[0]);
            CHECK(present_ortho_project(left,shift,cl,fine) && present_ortho_project(right,shift,cr,fine));
            if (shift < 16 && middle+1024 > 0) CHECK(cl[0] <= cr[0]);
        }
    /* A turned part's corner, between two units, keeps its place; so does one the original wrapped. */
    const int32_t turned[3] = { 100*32768 + 4096, -(100*32768 + 4096), 0 }, wrapped[3] = { 20000*32766, 0, 0 };
    double exact[2];
    CHECK(present_ortho_exact(turned,17,exact) && exact[0]==25.03125 && exact[1]==-25.03125);
    CHECK(present_ortho_exact(wrapped,14,exact) && present_ortho_project(wrapped,14,coarse,fine) && exact[0]==fine[0]);
    CHECK(!present_ortho_exact(icon,0,exact));
    CHECK(!present_ortho_project(icon,32,coarse,fine));
    if (argc > 1) {
        FILE *cases = fopen(argv[1],"r");
        if (!cases) { fprintf(stderr,"cannot read %s\n",argv[1]);return 2; }
        int count = 0, got;
        int32_t f[3], b[3], original[2];
        while ((got=fscanf(cases,"%"SCNd32" %"SCNd32" %"SCNd32" %"SCNd32" %"SCNd32" %"SCNd32" %"SCNd32" %"SCNd32,
                    &f[0],&f[1],&f[2],&b[0],&b[1],&b[2],&original[0],&original[1]))==8) {
            CHECK(present_near_crossing(f,b,coarse,fine)>0);
            CHECK(coarse[0]==original[0] && coarse[1]==original[1]);
            count++;
        }
        CHECK(got==EOF && count>0);
        fclose(cases);
        printf("original retained crossings checked: %d\n",count);
    }
    if (!failed) puts("camera-plane crossing: all checks passed");
    return failed ? 1 : 0;
}
