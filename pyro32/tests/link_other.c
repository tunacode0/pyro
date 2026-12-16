int shared;
static int counter = 7;
static int bump(void) { return ++counter; }
int next(void) { return shared = bump(); }
