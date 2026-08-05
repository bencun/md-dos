#include <stdio.h>

int main(int argc, char **argv)
{
    int i;

    printf("MD-DOS Markdown Editor\n");
    printf("Hello from 16-bit DOS C.\n");

    if (argc > 1) {
        printf("\nArguments:\n");
        for (i = 1; i < argc; ++i) {
            printf("  %d: %s\n", i, argv[i]);
        }
    }

    return 0;
}
