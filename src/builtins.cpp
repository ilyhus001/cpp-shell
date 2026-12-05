#include "builtins.h"
#include "executor.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <unistd.h>

using namespace std;

bool isBuiltin(const string &command) {
    return command == "echo" || command == "type" || command == "pwd" || command == "cd" || command == "exit";
}

int executeEcho(const vector<string> &arguments) {
    for (size_t i = 1; i < arguments.size(); i++) {
        if (i > 1) {
            cout << ' ';
        }

        cout << arguments[i];
    }

    cout << '\n';
    return 0;
}

int executePwd() {
    char buffer[4096];

    if (!getcwd(buffer, sizeof(buffer))) {
        perror("pwd");
        return 1;
    }

    cout << buffer << '\n';
    return 0;
}

int executeType(const vector<string> &arguments) {
    if (arguments.size() > 1) {
        if (isBuiltin(arguments[1])) {
            cout << arguments[1] << " is a shell builtin\n";
        } else {
            auto result = findExecutable(arguments[1]);

            if (result) {
                cout << arguments[1] << " is " << result->string() << '\n';
            } else {
                cout << arguments[1] << ": not found\n";
                return 1;
            }
        }
    } else {
        cout << '\n';
    }

    return 0;
}

int executeCd(const vector<string> &arguments) {
    if (arguments.size() > 1) {
        if (chdir(arguments[1].c_str()) == -1) {
            perror("cd");
            return 1;
        }
    } else {
        const char *home = getenv("HOME");

        if (home == nullptr) {
            cerr << "cd: HOME not set\n";
            return 1;
        } else if (chdir(home) == -1) {
            perror("cd");
            return 1;
        }
    }

    return 0;
}

void executeBuiltinInChild(const Command &command) {
    const string &name = command.arguments[0];
    int exitStatus;

    if (name == "echo") {
        exitStatus = executeEcho(command.arguments);
    } else if (name == "pwd") {
        exitStatus = executePwd();
    } else if (name == "type") {
        exitStatus = executeType(command.arguments);
    } else {
        return;
    }

    cout << flush;
    _exit(exitStatus);
}
