// The store icon (512 x 512): the flower of 花开时光 in the middle of its rose ground, drawn with main/art.c's own petals.
// A tool, not firmware: it includes art.c to reach its drawing. test/render.sh writes it as build/art/icon.png.
#include <stdio.h>
#include <stdlib.h>

#include "../main/art.c"

#define N 512

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: render_icon <out.ppm>\n"); return 2; }
    uint8_t *px = malloc((size_t)N * N * 3);
    cv_t c = {px, 0, 0, N, {0, 0, N, N}};
    const float C0 = N / 2.f;
    const stop_t g[] = {{0, mixc(ROSE, CREAM, .6f), 1}, {.32f, mixc(ROSE, CREAM, .18f), 1},
                        {.75f, mixc(ROSE, PAPER, .3f), 1}, {1, mixc(ROSE, PAPER, .62f), 1}};
    radial(&c, C0, C0, 380, 1, g, 4, true);
    const float open = .85f, k = 1.32f, rot = .3f;  // a little larger than on the screen: the icon is all flower
    for (int i = 0; i < 6; i++) petal(&c, C0, C0, rot + i * TAU / 6, (54 + 98 * open) * k, (32 + 52 * open) * k, .52f);
    for (int i = 0; i < 5; i++)
        petal(&c, C0, C0, -rot * 1.3f + TAU / 10 + i * TAU / 5, (36 + 64 * open) * k, (24 + 36 * open) * k, .46f);
    const stop_t heart[] = {{0, CREAM, .8f}, {1, CREAM, 0}};
    radial(&c, C0, C0, (26 + 22 * open) * k, 1, heart, 2, false);
    for (int i = 0; i < 12; i++) {
        const float a = i * TAU / 12 + rot * 2, rr = (9 + 9 * open) * k;
        disc(&c, C0 + cosf(a) * rr, C0 + sinf(a) * rr, 2.3f, AMBER, .9f);
    }
    FILE *f = fopen(argv[1], "wb");
    if (!f) { perror(argv[1]); return 1; }
    fprintf(f, "P6\n%d %d\n255\n", N, N);
    fwrite(px, 1, (size_t)N * N * 3, f);
    fclose(f);
    free(px);
    return 0;
}
