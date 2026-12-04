#include <fcntl.h>
#include <unistd.h>
#include <cstdio>

int main()
{

    int fd = open("output.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);

    if (fd == -1)
    {
        perror("open");
        return 1;
    }

    int savedStdout = dup(STDOUT_FILENO);

    if (savedStdout == -1)
    {
        perror("dup");
        close(fd);
        return 1;
    }

    if (dup2(fd, STDOUT_FILENO) == -1)
    {
        perror("dup2");
        close(fd);
        close(savedStdout);
        return 1;
    }

    close(fd);

    printf("This goes to the file\n");

    fflush(stdout);
    if (dup2(savedStdout, STDOUT_FILENO) == -1)
    {
        perror("dup2 restore");
        close(savedStdout);
        return 1;
    }

    close(savedStdout);
    printf("This goes to the terminal\n");
}