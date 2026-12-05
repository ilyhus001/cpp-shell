#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <iostream>
#include <optional>
#include <signal.h>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>
#include <vector>

using namespace std;

enum class ParseStatus {
    Complete,
    UnclosedSingleQuote,
    UnclosedDoubleQuote,
    TrailingBackslash
};

enum class TokenType {
    Word,
    RedirectOutput,
    RedirectAppend,
    RedirectInput,
    RedirectError,
    RedirectErrorAppend,
    Pipe
};

struct Token {
    string value;
    TokenType type;
};

struct ParseResult {
    vector<Token> arguments;
    ParseStatus status;
};

struct Command {
    vector<string> arguments;
    optional<string> outputFile;
    optional<string> inputFile;
    optional<string> errorFile;
    bool append = false;
    bool errorAppend = false;
};

bool isBuiltin(const string &command);
optional<filesystem::path> findExecutable(const string &command);
ParseResult tokenize(const string &commandLine);
optional<Command> parseCommand(const vector<Token> &tokens);
optional<vector<Command>> parsePipeline(const vector<Token> &tokens);
bool redirectFile(const string &filename, int targetFd, bool append);

int executeEcho(const vector<string> &arguments);
int executePwd();
int executeType(const vector<string> &arguments);
int executeCd(const vector<string> &arguments);
void executeExternal(const Command &command);
void executeBuiltinInChild(const Command &command);
int executePipeline(const vector<Command> &commands);

int main() {
    string input;

    int lastStatus = 0;

    struct sigaction action{};

    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;

    sigaction(SIGINT, &action, nullptr);

    while (true) {
        cout << "$ " << flush;

        if (!getline(cin, input)) {
            break;
        }

        auto result = tokenize(input);

        while (result.status != ParseStatus::Complete) {
            string line;
            cout << "> " << flush;

            if (!getline(cin, line)) {
                return 0;
            }

            if (result.status == ParseStatus::TrailingBackslash) {
                input.pop_back();
                input += line;
            } else {
                input += "\n" + line;
            }

            result = tokenize(input);
        }

        // vector<string> arguments = result.arguments;
        ///////////////////////// TEMP ///////////////////////////////////////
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

            if (lastStatus == 128 + SIGINT) {
                cout << '\n';
            }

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
        ///////////////////////// TEMP ///////////////////////////////////////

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

                if (waitpid(pid, &status, 0) == -1) {
                    perror("waitpid");
                    return 1;
                }

                if (WIFEXITED(status)) {
                    lastStatus = WEXITSTATUS(status);
                } else if (WIFSIGNALED(status)) {
                    lastStatus = 128 + WTERMSIG(status);

                    if (WTERMSIG(status) == SIGINT) {
                        cout << '\n';
                    }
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

optional<filesystem::path> findExecutable(const string &command) {
    const char *path = getenv("PATH");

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

ParseResult tokenize(const string &commandLine) {
    bool inSingleQuotes = false;
    bool inDoubleQuotes = false;
    bool wordStarted = false;

    vector<Token> tokens;
    string word;

    for (size_t i = 0; i < commandLine.length(); i++) {

        if (commandLine[i] == '\\' && !inSingleQuotes && !inDoubleQuotes) {
            if (i + 1 < commandLine.length()) {
                word.push_back(commandLine[i + 1]);
                i++;
                wordStarted = true;
                continue;
            }
            return {tokens, ParseStatus::TrailingBackslash};
        }

        if (commandLine[i] == '\\' && inDoubleQuotes) {
            if (i + 1 == commandLine.length()) {
                return {tokens, ParseStatus::TrailingBackslash};
            }
            if (commandLine[i + 1] == '"' || commandLine[i + 1] == '\\' || commandLine[i + 1] == '$' ||
                commandLine[i + 1] == '`') {
                word.push_back(commandLine[i + 1]);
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

        if (commandLine[i] == '|' && !inSingleQuotes && !inDoubleQuotes) {
            if (wordStarted) {
                tokens.push_back({word, TokenType::Word});
                wordStarted = false;
                word.clear();
            }

            tokens.push_back({"|", TokenType::Pipe});
            continue;
        }

        if (commandLine[i] == '>' && !inSingleQuotes && !inDoubleQuotes) {
            if (wordStarted) {
                tokens.push_back({word, TokenType::Word});
                wordStarted = false;
                word.clear();
            }

            if (i + 1 < commandLine.length() && commandLine[i + 1] == '>') {
                tokens.push_back({">>", TokenType::RedirectAppend});
                i++;
            } else {
                tokens.push_back({">", TokenType::RedirectOutput});
            }

            continue;
        }

        if (commandLine[i] == '<' && !inSingleQuotes && !inDoubleQuotes) {
            if (wordStarted) {
                tokens.push_back({word, TokenType::Word});
                wordStarted = false;
                word.clear();
            }

            tokens.push_back({"<", TokenType::RedirectInput});
            continue;
        }

        if (i + 1 < commandLine.length() && commandLine[i] == '2' && commandLine[i + 1] == '>' && !wordStarted &&
            !inSingleQuotes && !inDoubleQuotes) {
            if (i + 2 < commandLine.length() && commandLine[i + 2] == '>') {
                tokens.push_back({"2>>", TokenType::RedirectErrorAppend});
                i += 2;
            } else {
                tokens.push_back({"2>", TokenType::RedirectError});
                i++;
            }

            continue;
        }

        if (commandLine[i] != ' ' || inSingleQuotes || inDoubleQuotes) {
            word.push_back(commandLine[i]);
            wordStarted = true;
        } else if (wordStarted) {
            tokens.push_back({word, TokenType::Word});
            wordStarted = false;
            word.clear();
        }
    }

    if (wordStarted) {
        tokens.push_back({word, TokenType::Word});
    }

    if (inSingleQuotes) {
        return {tokens, ParseStatus::UnclosedSingleQuote};
    }

    if (inDoubleQuotes) {
        return {tokens, ParseStatus::UnclosedDoubleQuote};
    }

    return {tokens, ParseStatus::Complete};
}

optional<Command> parseCommand(const vector<Token> &tokens) {
    Command command;

    for (size_t i = 0; i < tokens.size(); i++) {
        if (tokens[i].type == TokenType::Word) {
            command.arguments.push_back(tokens[i].value);
        } else if (i + 1 < tokens.size() && tokens[i + 1].type == TokenType::Word) {

            if (tokens[i].type == TokenType::RedirectInput) {
                command.inputFile = tokens[i + 1].value;
            } else if (tokens[i].type == TokenType::RedirectError || tokens[i].type == TokenType::RedirectErrorAppend) {
                command.errorFile = tokens[i + 1].value;
                command.errorAppend = tokens[i].type == TokenType::RedirectErrorAppend;
            } else {
                command.outputFile = tokens[i + 1].value;
                command.append = tokens[i].type == TokenType::RedirectAppend;
            }

            i++;
        } else {
            return nullopt;
        }
    }

    return command;
}

optional<vector<Command>> parsePipeline(const vector<Token> &tokens) {
    vector<Command> commands;
    vector<Token> currentCommand;

    for (const Token &token : tokens) {
        if (token.type == TokenType::Pipe) {
            auto command = parseCommand(currentCommand);
            if (!command || command->arguments.empty()) {
                return nullopt;
            }

            currentCommand.clear();

            commands.push_back(*command);
            continue;
        }

        currentCommand.push_back(token);
    }

    auto command = parseCommand(currentCommand);
    if (!command || command->arguments.empty()) {
        return nullopt;
    }

    commands.push_back(*command);

    return commands;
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

    if (!executable) {
        cerr << command.arguments[0] << ": command not found\n" << flush;
        _exit(127);
    }

    if (command.errorFile) {
        if (!redirectFile(*command.errorFile, STDERR_FILENO, command.errorAppend)) {
            _exit(1);
        }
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

bool isBuiltin(const string &command) {
    return command == "echo" || command == "type" || command == "pwd" || command == "cd" || command == "exit";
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

int executePipeline(const vector<Command> &commands) {
    int previousRead = -1;
    vector<pid_t> children;

    cout << flush;

    for (size_t i = 0; i < commands.size(); i++) {
        bool isLast = i == commands.size() - 1;
        int pipefd[2] = {-1, -1};

        if (!isLast) {
            if (pipe(pipefd) == -1) {
                perror("pipe");
                break;
            }
        }

        pid_t pid = fork();

        if (pid == -1) {
            perror("fork");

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

        if (waitpid(pid, &status, 0) == -1) {
            perror("waitpid");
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

    return lastStatus;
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