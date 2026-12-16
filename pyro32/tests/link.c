extern int shared, next(void);
static int counter = 3;
static int bump(void) { return ++counter; }
struct Item { unsigned char id; int value; };
static struct Item items[] = {{2, 42}, {3, -55}};
static int *ref = &items[1].value;
static const char *name = "A;@counter";
int main(void) {
    if (shared != 0) return 1;
    if (next() != 8) return 2;
    if (shared != 8) return 3;
    if (bump() != 4) return 4;
    if (*ref != -55) return 5;
    if (name[2] != '@') return 6;
    struct Item *p = items;
    if (p->id != 2) return 7;
    return p->value;
}
