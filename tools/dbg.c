#include "game.h"
#include <stdio.h>
int main(void) {
    World w; world_init(&w);
    printf("spawn=%d,%d h=%d mat=%d\n", w.spawnX, w.spawnY, w.heights[(w.spawnY<<10)|w.spawnX], w.materials[(w.spawnY<<10)|w.spawnX]);
    printf("h[0]=%d m[0]=%d cloud[0]=%d\n", w.heights[0], w.materials[0], w.cloudMap[0]);
    Game* g = game_create(FB_W, FB_H);
    Fb* fb = game_render(g);
    Fb f2 = *fb;
    printf("fb=%dx%d\n", f2.width, f2.height);
    return 0;
}
