/* Malloc'd struct tree; visit counter via a global (C has no
   closures; declared). Same values/order as the others. */
#include <stdio.h>
#include <stdlib.h>
typedef struct Node { int v; struct Node *l, *r; } Node;
static Node* build(int d, int v) {
    Node* node = malloc(sizeof(Node));
    node->v = v;
    if (d == 0) { node->l = node->r = NULL; return node; }
    node->l = build(d - 1, (v * 2 + 1) % 1000);
    node->r = build(d - 1, (v * 2 + 2) % 1000);
    return node;
}
static long visits = 0;
static long walk(Node* node) {
    if (!node) return 0;
    visits++;
    return node->v + walk(node->l) + walk(node->r);
}
int main(int argc, char** argv) {
    int d = argc > 1 ? atoi(argv[1]) : 17;
    Node* tree = build(d, 1);
    long total = walk(tree); /* separate: printf arg order is unspecified */
    printf("%ld %ld\n", total, visits);
    return 0;
}
