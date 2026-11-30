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
#include <vector>

using namespace std;

enum class ParseStatus {
    Complete,
    UnclosedSingleQuote,
    UnclosedDoubleQuote,
    TrailingBackslash
};

struct ParseResult {
    vector<string> arguments;
    ParseStatus status;
};


optional<filesystem::path> findExecutable(const string& command);
ParseResult tokenize(const string& commandLine);

int main() {
    char buffer[4096];
    string input;

    while (true) {
        cout << "$ " << flush;

        if(!getline(cin, input)) {
            break;
        }

        auto result = tokenize(input);

        while (result.status != ParseStatus::Complete) {
            string line;
            cout << "> " << flush;
            
            if (!getline(cin, line)) {
                return 0;
            }

            if(result.status == ParseStatus::TrailingBackslash) {
                input.pop_back();
                input += line;
            } else {
                input += "\n" + line;
            }            

            result = tokenize(input);
        }

        vector<string> arguments = result.arguments;

        if (arguments.empty()) {
            continue;
        }

        string command = arguments[0];

        if (command == "exit") {
            break;
        }

        if (command == "echo") {
            for (size_t i = 1; i < arguments.size(); i++) {
                if (i > 1) {
                    cout << ' ';
                }
                cout << arguments[i];
            } 
                cout << '\n';      
        } else if (command == "type") {
            if(arguments.size() > 1) {
                if (arguments[1] == "echo" || arguments[1] == "exit" || arguments[1] == "type" || arguments[1] == "pwd" || arguments[1] == "cd") {
                    cout << arguments[1] << " is a shell builtin\n";
                } else {
                    auto result = findExecutable(arguments[1]);

                    if (result) {
                        cout << arguments[1] << " is " << result->string() << '\n';
                    } else {
                        cout << arguments[1] << ": not found\n";
                    }
                }
            } else {
                cout << '\n';
            }
        } else if (command == "pwd") {
            if (!getcwd(buffer, sizeof(buffer))) {
                perror("pwd");
            } else {
                cout << buffer << '\n';
            }
        } else if (command == "cd") {
            if (arguments.size() > 1) {
                if (chdir(arguments[1].c_str()) == -1) {
                    perror("cd");
                }
            } else {
                const char* home = getenv("HOME");

                if (home == nullptr) {
                    cerr << "cd: HOME not set\n";
                } else if (chdir(home) == -1) {
                    perror("cd");
                }
            }
        } else {
            
            auto result = findExecutable(arguments[0]);

            if (result) {
                pid_t pid = fork();

                if (pid == 0) {
                    vector<char*> argv;
                    
                    for (size_t i = 0; i < arguments.size(); i++) {
                        argv.push_back(arguments[i].data());
                    }

                    argv.push_back(nullptr);

                    execv(result->c_str(), argv.data());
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
                cerr << arguments[0] << ": command not found\n";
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

ParseResult tokenize(const string& commandLine) {
    bool inSingleQuotes = false;
    bool inDoubleQuotes = false;
    bool wordStarted = false;

    vector<string> arguments;
    string word;

    for (size_t i = 0; i < commandLine.length(); i++) {

        if (commandLine[i] == '\\' && !inSingleQuotes && !inDoubleQuotes) {
            if (i + 1 < commandLine.length()) {
                word.push_back(commandLine[i + 1]);
                i++;
                wordStarted = true;
                continue;
            }
            return {arguments, ParseStatus::TrailingBackslash};
        }

        if (commandLine[i] == '\\' && inDoubleQuotes) {
            if (i + 1 == commandLine.length()) {
                return {arguments, ParseStatus::TrailingBackslash};
            }
            if (commandLine[i + 1] == '"' || commandLine[i + 1] == '\\' || commandLine[i + 1] == '$' || commandLine[i + 1] == '`') {
                word.push_back(commandLine[i+1]);
                i++;
                wordStarted = true;
                continue;
            }
        }

        if (commandLine[i] == '\'' && !inDoubleQuotes) {
            inSingleQuotes = !inSingleQuotes;
            wordStarted = true;
            continue;
        }

        if (commandLine[i] == '"' && !inSingleQuotes) {
            inDoubleQuotes = !inDoubleQuotes;
            wordStarted = true;
            continue;
        }

        if (commandLine[i] != ' ' || inSingleQuotes || inDoubleQuotes) {
            word.push_back(commandLine[i]);
            wordStarted = true;
        } else if (wordStarted) {
            arguments.push_back(word);
            wordStarted = false;
            word.clear();
        }
    }

    if (wordStarted) {
        arguments.push_back(word);
    }


    if (inSingleQuotes) {
        return {arguments, ParseStatus::UnclosedSingleQuote};
    }

    if (inDoubleQuotes) {
        return {arguments, ParseStatus::UnclosedDoubleQuote};
    }
    
    return {arguments, ParseStatus::Complete};
}
