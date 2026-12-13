/* qsort with a comparator function: the C analogue of sort_with. */
#include <stdio.h>
#include <stdlib.h>
typedef struct { int id, grp, val; } Row;
static int cmp(const void* a, const void* b) {
    const Row* p = a; const Row* q = b;
    if (p->grp != q->grp) return p->grp - q->grp;
    if (p->val != q->val) return q->val - p->val;
    return p->id - q->id; /* qsort is unstable: id tie-break = stable order */
}
int main(int argc, char** argv) {
    long n = argc > 1 ? atol(argv[1]) : 50000;
    Row* rows = malloc(sizeof(Row) * n);
    long x = 12345;
    for (long i = 0; i < n; i++) {
        x = (x * 1664525L + 1013904223L) % 2147483648L;
        rows[i] = (Row){(int)i, (int)(i % 50), (int)(x % 1000)};
    }
    qsort(rows, n, sizeof(Row), cmp);
    long check = 0;
    for (long i = 0; i < n; i++)
        check = (check + (long)rows[i].id * (i % 97)) % 1000000007L;
    printf("%d %d %ld\n", rows[0].id, rows[n - 1].id, check);
    free(rows);
    return 0;
}
