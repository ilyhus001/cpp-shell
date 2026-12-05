#include "signals.h"

#include <unistd.h>

volatile sig_atomic_t sigintReceived = 0;

void handleSigint(int) {
    sigintReceived = 1;

    const char newline = '\n';
    write(STDOUT_FILENO, &newline, 1);
}
