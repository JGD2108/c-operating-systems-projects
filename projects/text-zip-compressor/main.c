#include <stdio.h>
#include <stdlib.h>

#include "src/serial.h"

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <directory-with-txt-files>\n", argv[0]);
        return EXIT_FAILURE;
    }

    compress_directory(argv[1]);
    return EXIT_SUCCESS;
}
