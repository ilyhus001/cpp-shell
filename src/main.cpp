#include <iostream>
#include <string>
#include <cstdlib>
#include <sstream>
#include <filesystem>
#include <unistd.h>
#include <system_error>
#include <optional>

using namespace std;

optional<filesystem::path> findExecutable(const string& command);

int main() {
    string input;

    while (true) {
        cout << "$ " << flush;

        if(!getline(cin, input)) {
            break;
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
            cout << "You entered: " << input << endl;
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
