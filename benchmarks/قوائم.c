#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
int main(void) {
    for (int r = 0; r < 200; r++) {
        int64_t *a = malloc(sizeof *a * 5000), sum = 0;
        for (int i = 0; i < 5000; i++) a[i] = i + 1;
        for (int i = 0; i < 5000; i++) sum += a[i];
        printf("%lld\n", (long long)sum);
        free(a);
    }
}
