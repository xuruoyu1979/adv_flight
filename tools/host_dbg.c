#include "game.h"
#include <stdio.h>

// Host stand-in for the ESP-IDF EMBED_FILES symbol.
uint8_t _binary_world_bin_start[2461700];

static void load_world(void) {
    FILE* f = fopen("/home/roy/gitrepo/NDA/adv_flight/main/world.bin", "rb");
    if(!f) return;
    fread(_binary_world_bin_start, 1, sizeof(_binary_world_bin_start), f);
    fclose(f);
}

int main(int argc, char** argv) {
    load_world();
    { World w; world_init(&w); fprintf(stderr,"spawn=%d,%d h=%d mat=%d\n", w.spawnX,w.spawnY,w.heights[(w.spawnY<<10)|w.spawnX], w.materials[(w.spawnY<<10)|w.spawnX]); }
    load_world();
    const char* out = argc > 6 ? argv[6] : "/tmp/c.ppm";
    int frames = argc > 1 ? atoi(argv[1]) : 0;
    float turn = argc > 2 ? atof(argv[2]) : 0;
    float climb = argc > 3 ? atof(argv[3]) : 0;
    int boost = argc > 4 ? atoi(argv[4]) : 0;
    int view = argc > 5 ? atoi(argv[5]) : 0;
    Game* g = game_create(FB_W, FB_H);
    for(int i = 0; i < view; i++) game_next_view(g);
    game_set_keys(g, turn, climb, boost != 0);
    for(int i = 0; i < frames; i++) game_update(g, 1.0f / 60.0f);
    game_debug(g);
    Fb* fb = game_render(g);
    FILE* f = fopen(out, "wb");
    fprintf(f, "P6\n%d %d\n255\n", fb->width, fb->height);
    for(int i = 0; i < fb->width * fb->height; i++) {
        uint32_t c = fb->color[i];
        unsigned char p[3] = {(unsigned char)(c & 255), (unsigned char)((c >> 8) & 255), (unsigned char)((c >> 16) & 255)};
        fwrite(p, 1, 3, f);
    }
    fclose(f);
    printf("wrote %s (%dx%d) heap-free\n", out, fb->width, fb->height);
    return 0;
}
