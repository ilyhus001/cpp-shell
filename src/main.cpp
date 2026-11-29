#include <iostream>
#include <string>
#include <cstdlib>
#include <sstream>
#include <filesystem>
#include <unistd.h>
#include <system_error>
#include <optional>
#include <cstdio>
#include <sys/wait.h>

using namespace std;

optional<filesystem::path> findExecutable(const string& command);

int main() {
    string input;

    while (true) {
        cout << "$ " << flush;

        if(!getline(cin, input)) {
            break;
        }

        if (input.empty()) {
            continue;
        }

        if (input == "exit") {
            break;
        }

        if (input.starts_with("echo ") || input == "echo") {
            if (input.length() > 4) {
                cout << input.substr(5) << endl;
            } else {
                cout << '\n';
            }        
        } else if (input.starts_with("type ") || input == "type") {
            if(input.length() > 4) {
                string command = input.substr(5);

                if (command.empty()) {
                    cout << '\n';
                } else if (command == "echo" || command == "exit" || command == "type") {
                    cout << command << " is a shell builtin\n";
                } else {
                    auto result = findExecutable(command);

                    if (result) {
                        cout << command << " is " << result->string() << '\n';
                    } else {
                        cout << command << ": not found\n";
                    }
                }
            } else {
                cout << '\n';
            }
        } else {
            auto result = findExecutable(input);

            if (result) {
                pid_t pid = fork();

                if (pid == 0) {
                    char* program = input.data();
                    char* args[] = {
                        program,
                        nullptr
                    };

                    execv(result->c_str(), args);
                    perror("execv");
                    _exit(127);

                } else if (pid > 0) {
                    int status;

                    if (waitpid(pid, &status, 0) == -1) {
                        perror("waitpid");
                        return 1;
                    }
                } else {
                    perror("fork");
                }
            } else {
                cout << input << ": command not found\n";
            }
        }
    }
}

optional<filesystem::path> findExecutable(const string& command) {
    const char* path = getenv("PATH");

    if (path) {
        stringstream pathStream(path);
        string directory;

        while (getline(pathStream, directory, ':')) {
            filesystem::path executable = filesystem::path(directory) / command;

            error_code ec;
            bool regularFile = filesystem::is_regular_file(executable, ec);

            if (!ec && regularFile && access(executable.c_str(), X_OK) == 0) {
                return executable;
            } 
        }
    }
    
    return nullopt;
}
