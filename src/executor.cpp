#include "executor.h"
#include "builtins.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <signal.h>
#include <sstream>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

using namespace std;

optional<filesystem::path> findExecutable(const string &command) {
    error_code ec;

    if (command.find('/') != string::npos) {
        filesystem::path executable = command;
        bool regularFile = filesystem::is_regular_file(executable, ec);

        if (!ec && regularFile && access(executable.c_str(), X_OK) == 0) {
            return executable;
        }

        return nullopt;
    }

    const char *path = getenv("PATH");

    if (path) {
        stringstream pathStream(path);
        string directory;

        while (getline(pathStream, directory, ':')) {
            filesystem::path executable = filesystem::path(directory) / command;

            bool regularFile = filesystem::is_regular_file(executable, ec);

            if (!ec && regularFile && access(executable.c_str(), X_OK) == 0) {
                return executable;
            }
        }
    }

    return nullopt;
}

bool redirectFile(const string &filename, int targetFd, bool append) {
    int fd = -1;

    if (targetFd == STDIN_FILENO) {
        fd = open(filename.c_str(), O_RDONLY);
    } else {
        fd = open(filename.c_str(), O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC), 0644);
    }

    if (fd == -1) {
        perror("open");
        return false;
    }

    if (dup2(fd, targetFd) == -1) {
        perror("dup2");

        if (fd != targetFd) {
            close(fd);
        }

        return false;
    }

    if (fd != targetFd) {
        close(fd);
    }

    return true;
}

void executeExternal(const Command &command) {
    auto executable = findExecutable(command.arguments[0]);

    if (command.errorFile) {
        if (!redirectFile(*command.errorFile, STDERR_FILENO, command.errorAppend)) {
            _exit(1);
        }
    }

    if (!executable) {
        cerr << command.arguments[0] << ": command not found\n" << flush;
        _exit(127);
    }

    if (command.inputFile) {
        if (!redirectFile(*command.inputFile, STDIN_FILENO, false)) {
            _exit(1);
        }
    }

    if (command.outputFile) {
        if (!redirectFile(*command.outputFile, STDOUT_FILENO, command.append)) {
            _exit(1);
        }
    }

    vector<string> arguments = command.arguments;
    vector<char *> argv;

    for (string &arg : arguments) {
        argv.push_back(arg.data());
    }

    argv.push_back(nullptr);

    execv(executable->c_str(), argv.data());

    perror("execv");
    _exit(127);
}

int executePipeline(const vector<Command> &commands) {
    int previousRead = -1;
    vector<pid_t> children;

    bool pipelineFailed = false;
    bool waitFailed = false;

    cout << flush;

    for (size_t i = 0; i < commands.size(); i++) {
        bool isLast = i == commands.size() - 1;
        int pipefd[2] = {-1, -1};

        if (!isLast) {
            if (pipe(pipefd) == -1) {
                perror("pipe");
                pipelineFailed = true;
                break;
            }
        }

        pid_t pid = fork();

        if (pid == -1) {
            perror("fork");
            pipelineFailed = true;

            if (pipefd[0] != -1) {
                close(pipefd[0]);
                close(pipefd[1]);
            }

            break;
        }

        if (pid == 0) {
            if (previousRead != -1) {
                if (dup2(previousRead, STDIN_FILENO) == -1) {
                    perror("dup2 stdin");
                    _exit(1);
                }
            }

            if (!isLast) {
                if (dup2(pipefd[1], STDOUT_FILENO) == -1) {
                    perror("dup2 stdout");
                    _exit(1);
                }
            }

            if (previousRead != -1) {
                close(previousRead);
            }

            if (!isLast) {
                close(pipefd[0]);
                close(pipefd[1]);
            }

            struct sigaction action{};
            action.sa_handler = SIG_DFL;
            sigemptyset(&action.sa_mask);
            action.sa_flags = 0;

            if (sigaction(SIGINT, &action, nullptr) == -1) {
                perror("sigaction");
                _exit(1);
            }

            executeBuiltinInChild(commands[i]);
            executeExternal(commands[i]);

            _exit(127);
        } else {
            children.push_back(pid);

            if (previousRead != -1) {
                close(previousRead);
            }

            if (!isLast) {
                close(pipefd[1]);
                previousRead = pipefd[0];
            } else {
                previousRead = -1;
            }
        }
    }

    if (previousRead != -1) {
        close(previousRead);
    }

    int lastStatus = 1;

    for (pid_t pid : children) {
        int status;
        pid_t result;

        do {
            result = waitpid(pid, &status, 0);
        } while (result == -1 && errno == EINTR);

        if (result == -1) {
            perror("waitpid");
            waitFailed = true;
            continue;
        }

        if (pid == children.back()) {
            if (WIFEXITED(status)) {
                lastStatus = WEXITSTATUS(status);
            } else if (WIFSIGNALED(status)) {
                lastStatus = 128 + WTERMSIG(status);
            }
        }
    }

    return (pipelineFailed || waitFailed) ? 1 : lastStatus;
}
