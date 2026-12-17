// Insertion sort keeps equal keys in their original order.
void sort(int *v, int n) {
    for (int i = 1; i < n; ++i) {
        int key = v[i], j = i;
        while (j && v[j-1] > key) {
            v[j] = v[j-1];
            --j;
        }
        v[j] = key;
    }
}
