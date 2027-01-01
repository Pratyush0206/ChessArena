#include <stdio.h>
#include <string.h>

int main(void)
{
    char line[8192];

    while (fgets(line, sizeof(line), stdin) != NULL) {
        if (strcmp(line, "uci\n") == 0) {
            printf("uciok\n");
            fflush(stdout);
        } else if (strcmp(line, "isready\n") == 0) {
            printf("readyok\n");
            fflush(stdout);
        } else if (strncmp(line, "go", 2) == 0) {
            printf("bestmove a1a1\n");
            fflush(stdout);
        } else if (strcmp(line, "quit\n") == 0) {
            return 0;
        }
    }
    return 0;
}
