#include "m_bbox.h"

int main(void) {
    fixed_t box[4];
    M_ClearBox(box);
    M_AddToBox(box, 0, 0);
    M_AddToBox(box, -70000, 90000);
    M_AddToBox(box, 123456, -123456);
    if (box[BOXLEFT] != -70000) return 1;
    if (box[BOXRIGHT] != 123456) return 2;
    if (box[BOXBOTTOM] != -123456) return 3;
    if (box[BOXTOP] != 90000) return 4;
    return 42;
}
