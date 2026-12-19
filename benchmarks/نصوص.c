/* كما يكتبه مبرمج C: مخزن واحد يُمدّ، لا نسخة جديدة في كل وصل. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    for (int r = 0; r < 200; r++) {
        char *s = malloc(5001);
        size_t len = 0;
        for (int i = 0; i < 5000; i++) s[len++] = 's';
        s[len] = 0;
        printf("%zu\n", strlen(s));
        free(s);
    }
}
