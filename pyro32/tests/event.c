#include "d_event.h"
int main(void) {
    event_t event;
    event.type = ev_keydown;
    event.data1 = 42;
    event.data2 = event.data3 = event.data4 = 0;
    D_PostEvent(&event);
    event.data1 = 0;
    event_t *p = D_PopEvent();
    if (!p) return 1;
    if (D_PopEvent()) return 2;
    return p->data1;
}
