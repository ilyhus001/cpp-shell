#include "builtins.h"
#include "executor.h"
#include "parser.h"
#include "signals.h"

#include <cerrno>
#include <cstdio>
#include <iostream>
#include <signal.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

using namespace std;

int main() {
    string input;
    int lastStatus = 0;

    struct sigaction action{};
    action.sa_handler = handleSigint;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;

    if (sigaction(SIGINT, &action, nullptr) == -1) {
        perror("sigaction");
        return 1;
    }

    while (true) {
        cout << "$ " << flush;

        sigintReceived = 0;

        if (!getline(cin, input)) {
            if (sigintReceived) {
                cin.clear();
                input.clear();
                lastStatus = 128 + SIGINT;
                continue;
            }

            break;
        }

        if (sigintReceived) {
            input.clear();
            lastStatus = 128 + SIGINT;
            continue;
        }

        auto result = tokenize(input);

        bool multilineInterrupted = false;

        while (result.status != ParseStatus::Complete) {
            string line;
            cout << "> " << flush;

            if (!getline(cin, line)) {
                if (sigintReceived) {
                    cin.clear();
                    multilineInterrupted = true;
                    break;
                }

                return 0;
            }

            if (sigintReceived) {
                multilineInterrupted = true;
                break;
            }

            if (result.status == ParseStatus::TrailingBackslash) {
                input.pop_back();
                input += line;
            } else {
                input += "\n" + line;
            }

            result = tokenize(input);
        }

        if (multilineInterrupted) {
            input.clear();
            lastStatus = 128 + SIGINT;
            continue;
        }

        if (result.arguments.empty()) {
            continue;
        }

        auto pipeline = parsePipeline(result.arguments);

        if (!pipeline) {
            cerr << "syntax error: invalid pipeline\n";
            continue;
        }

        if (pipeline->size() > 1) {
            bool containsUnsupportedBuiltin = false;

            for (size_t i = 0; i < pipeline->size(); i++) {
                const Command &stage = (*pipeline)[i];
                const string &name = stage.arguments[0];

                if (!isBuiltin(name)) {
                    continue;
                }

                bool supportedBuiltin = (name == "echo" || name == "pwd" || name == "type") && !stage.inputFile &&
                                        !stage.outputFile && !stage.errorFile;

                if (!supportedBuiltin) {
                    containsUnsupportedBuiltin = true;
                    break;
                }
            }

            if (containsUnsupportedBuiltin) {
                cerr << "This built-in pipeline is not supported yet\n";
                continue;
            }

            lastStatus = executePipeline(*pipeline);
            continue;
        }

        Command *parsed = &pipeline->front();
        vector<string> arguments = parsed->arguments;

        if (arguments.empty()) {
            continue;
        }

        string command = arguments[0];

        if (parsed->outputFile && (command == "cd" || command == "exit")) {
            cerr << "Redirection not implemented yet\n";
            continue;
        }

        bool redirectBuiltin =
            (parsed->outputFile || parsed->errorFile) && isBuiltin(command) && command != "cd" && command != "exit";

        int savedStdout = -1;
        int savedStderr = -1;

        if (redirectBuiltin) {
            cout << flush;

            if (parsed->outputFile) {
                savedStdout = dup(STDOUT_FILENO);

                if (savedStdout == -1) {
                    perror("dup");
                    continue;
                }

                if (!redirectFile(*parsed->outputFile, STDOUT_FILENO, parsed->append)) {
                    close(savedStdout);
                    continue;
                }
            }

            if (parsed->errorFile) {
                savedStderr = dup(STDERR_FILENO);

                if (savedStderr == -1) {
                    perror("dup");

                    if (savedStdout != -1) {
                        if (dup2(savedStdout, STDOUT_FILENO) == -1) {
                            perror("dup2 restore");
                            close(savedStdout);
                            return 1;
                        }

                        close(savedStdout);
                    }

                    continue;
                }

                if (!redirectFile(*parsed->errorFile, STDERR_FILENO, parsed->errorAppend)) {
                    close(savedStderr);

                    if (savedStdout != -1) {
                        if (dup2(savedStdout, STDOUT_FILENO) == -1) {
                            perror("dup2 restore");
                            close(savedStdout);
                            return 1;
                        }

                        close(savedStdout);
                    }

                    continue;
                }
            }
        }

        if (command == "exit") {
            break;
        }

        if (command == "echo") {
            lastStatus = executeEcho(arguments);
        } else if (command == "type") {
            lastStatus = executeType(arguments);
        } else if (command == "pwd") {
            lastStatus = executePwd();
        } else if (command == "cd") {
            lastStatus = executeCd(arguments);
        } else {
            pid_t pid = fork();

            if (pid == 0) {
                action.sa_handler = SIG_DFL;

                if (sigaction(SIGINT, &action, nullptr) == -1) {
                    perror("sigaction");
                    _exit(1);
                }

                executeExternal(*parsed);
            } else if (pid > 0) {
                int status;
                pid_t result;

                do {
                    result = waitpid(pid, &status, 0);
                } while (result == -1 && errno == EINTR);

                if (result == -1) {
                    perror("waitpid");
                    return 1;
                }

                if (WIFEXITED(status)) {
                    lastStatus = WEXITSTATUS(status);
                } else if (WIFSIGNALED(status)) {
                    lastStatus = 128 + WTERMSIG(status);
                }
            } else {
                perror("fork");
            }
        }

        if (redirectBuiltin) {
            cout << flush;

            if (savedStdout != -1) {
                if (dup2(savedStdout, STDOUT_FILENO) == -1) {
                    perror("dup2 restore");
                    close(savedStdout);
                    return 1;
                }

                close(savedStdout);
            }

            if (savedStderr != -1) {
                if (dup2(savedStderr, STDERR_FILENO) == -1) {
                    perror("dup2 restore");
                    close(savedStderr);
                    return 1;
                }

                close(savedStderr);
            }
        }
    }

    return lastStatus;
}
