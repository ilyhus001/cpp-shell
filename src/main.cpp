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
#include <fcntl.h>
#include <vector>

using namespace std;

enum class ParseStatus
{
    Complete,
    UnclosedSingleQuote,
    UnclosedDoubleQuote,
    TrailingBackslash
};

enum class TokenType
{
    Word,
    RedirectOutput,
    RedirectAppend,
    RedirectInput,
    RedirectError,
    RedirectErrorAppend
};

struct Token
{
    string value;
    TokenType type;
};

struct ParseResult
{
    vector<Token> arguments;
    ParseStatus status;
};

struct Command
{
    vector<string> arguments;
    optional<string> outputFile;
    optional<string> inputFile;
    optional<string> errorFile;
    bool append = false;
    bool errorAppend = false;
};

optional<filesystem::path> findExecutable(const string &command);
ParseResult tokenize(const string &commandLine);
optional<Command> parseCommand(const vector<Token> &tokens);

int main()
{
    char buffer[4096];
    string input;

    while (true)
    {
        cout << "$ " << flush;

        if (!getline(cin, input))
        {
            break;
        }

        auto result = tokenize(input);

        while (result.status != ParseStatus::Complete)
        {
            string line;
            cout << "> " << flush;

            if (!getline(cin, line))
            {
                return 0;
            }

            if (result.status == ParseStatus::TrailingBackslash)
            {
                input.pop_back();
                input += line;
            }
            else
            {
                input += "\n" + line;
            }

            result = tokenize(input);
        }

        // vector<string> arguments = result.arguments;
        ///////////////////////// TEMP ///////////////////////////////////////
        auto parsed = parseCommand(result.arguments);

        if (!parsed)
        {
            cerr << "syntax error: invalid redirection\n";
            continue;
        }

        vector<string> arguments = parsed->arguments;

        if (arguments.empty())
        {
            continue;
        }

        string command = arguments[0];

        if (parsed->outputFile && (command == "cd" || command == "exit"))
        {
            cerr << "Redirection not implemented yet\n";
            continue;
        }
        ///////////////////////// TEMP ///////////////////////////////////////

        bool redirectBuiltin = (parsed->outputFile || parsed->errorFile) && (command == "echo" || command == "pwd" || command == "type");

        int savedStdout = -1;
        int savedStderr = -1;

        if (redirectBuiltin)
        {
            cout << flush;

            if (parsed->outputFile)
            {
                savedStdout = dup(STDOUT_FILENO);

                if (savedStdout == -1)
                {
                    perror("dup");
                    continue;
                }

                int fd = open(parsed->outputFile->c_str(), O_WRONLY | O_CREAT | (parsed->append ? O_APPEND : O_TRUNC), 0644);

                if (fd == -1)
                {
                    perror("open");
                    close(savedStdout);
                    continue;
                }

                if (dup2(fd, STDOUT_FILENO) == -1)
                {
                    perror("dup2");
                    close(fd);
                    close(savedStdout);
                    continue;
                }

                close(fd);
            }

            if (parsed->errorFile)
            {
                savedStderr = dup(STDERR_FILENO);

                if (savedStderr == -1)
                {
                    perror("dup");
                    if (savedStdout != -1)
                    {
                        dup2(savedStdout, STDOUT_FILENO);
                        close(savedStdout);
                    }
                    continue;
                }

                int fd = open(parsed->errorFile->c_str(), O_WRONLY | O_CREAT | (parsed->errorAppend ? O_APPEND : O_TRUNC), 0644);

                if (fd == -1)
                {
                    perror("open");
                    close(savedStderr);
                    if (savedStdout != -1)
                    {
                        dup2(savedStdout, STDOUT_FILENO);
                        close(savedStdout);
                    }
                    continue;
                }

                if (dup2(fd, STDERR_FILENO) == -1)
                {
                    perror("dup2");
                    close(fd);
                    close(savedStderr);
                    if (savedStdout != -1)
                    {
                        dup2(savedStdout, STDOUT_FILENO);
                        close(savedStdout);
                    }
                    continue;
                }

                close(fd);
            }
        }

        if (command == "exit")
        {
            break;
        }

        if (command == "echo")
        {
            for (size_t i = 1; i < arguments.size(); i++)
            {

                if (i > 1)
                {
                    cout << ' ';
                }
                cout << arguments[i];
            }
            cout << '\n';
        }
        else if (command == "type")
        {
            if (arguments.size() > 1)
            {
                if (arguments[1] == "echo" || arguments[1] == "exit" || arguments[1] == "type" || arguments[1] == "pwd" || arguments[1] == "cd")
                {
                    cout << arguments[1] << " is a shell builtin\n";
                }
                else
                {
                    auto result = findExecutable(arguments[1]);

                    if (result)
                    {
                        cout << arguments[1] << " is " << result->string() << '\n';
                    }
                    else
                    {
                        cout << arguments[1] << ": not found\n";
                    }
                }
            }
            else
            {
                cout << '\n';
            }
        }
        else if (command == "pwd")
        {
            if (!getcwd(buffer, sizeof(buffer)))
            {
                perror("pwd");
            }
            else
            {
                cout << buffer << '\n';
            }
        }
        else if (command == "cd")
        {
            if (arguments.size() > 1)
            {
                if (chdir(arguments[1].c_str()) == -1)
                {
                    perror("cd");
                }
            }
            else
            {
                const char *home = getenv("HOME");

                if (home == nullptr)
                {
                    cerr << "cd: HOME not set\n";
                }
                else if (chdir(home) == -1)
                {
                    perror("cd");
                }
            }
        }
        else
        {

            auto result = findExecutable(arguments[0]);

            if (result)
            {
                pid_t pid = fork();

                if (pid == 0)
                {
                    vector<char *> argv;

                    for (size_t i = 0; i < arguments.size(); i++)
                    {
                        argv.push_back(arguments[i].data());
                    }

                    argv.push_back(nullptr);

                    if (parsed->errorFile)
                    {
                        int fd = open(parsed->errorFile->c_str(), O_WRONLY | O_CREAT | (parsed->errorAppend ? O_APPEND : O_TRUNC), 0644);

                        if (fd == -1)
                        {
                            perror("open");
                            _exit(1);
                        }

                        if (dup2(fd, STDERR_FILENO) == -1)
                        {
                            perror("dup2");
                            close(fd);
                            _exit(1);
                        }

                        close(fd);
                    }

                    if (parsed->inputFile)
                    {
                        int fd = open(parsed->inputFile->c_str(), O_RDONLY);
                        if (fd == -1)
                        {
                            perror("open");
                            _exit(1);
                        }

                        if (dup2(fd, STDIN_FILENO) == -1)
                        {
                            perror("dup2");
                            close(fd);
                            _exit(1);
                        }

                        close(fd);
                    }

                    if (parsed->outputFile)
                    {
                        int fd = open(parsed->outputFile->c_str(), O_WRONLY | O_CREAT | (parsed->append ? O_APPEND : O_TRUNC), 0644);

                        if (fd == -1)
                        {
                            perror("open");
                            _exit(1);
                        }

                        if (dup2(fd, STDOUT_FILENO) == -1)
                        {
                            perror("dup2");
                            close(fd);
                            _exit(1);
                        }

                        close(fd);
                    }

                    execv(result->c_str(), argv.data());
                    perror("execv");
                    _exit(127);
                }
                else if (pid > 0)
                {
                    int status;

                    if (waitpid(pid, &status, 0) == -1)
                    {
                        perror("waitpid");
                        return 1;
                    }
                }
                else
                {
                    perror("fork");
                }
            }
            else
            {
                cerr << arguments[0] << ": command not found\n";
            }
        }

        if (redirectBuiltin)
        {
            cout << flush;

            if (savedStdout != -1)
            {
                if (dup2(savedStdout, STDOUT_FILENO) == -1)
                {
                    perror("dup2 restore");
                    close(savedStdout);
                    return 1;
                }

                close(savedStdout);
            }

            if (savedStderr != -1)
            {
                if (dup2(savedStderr, STDERR_FILENO) == -1)
                {
                    perror("dup2 restore");
                    close(savedStderr);
                    return 1;
                }

                close(savedStderr);
            }
        }
    }
}

optional<filesystem::path> findExecutable(const string &command)
{
    const char *path = getenv("PATH");

    if (path)
    {
        stringstream pathStream(path);
        string directory;

        while (getline(pathStream, directory, ':'))
        {
            filesystem::path executable = filesystem::path(directory) / command;

            error_code ec;
            bool regularFile = filesystem::is_regular_file(executable, ec);

            if (!ec && regularFile && access(executable.c_str(), X_OK) == 0)
            {
                return executable;
            }
        }
    }

    return nullopt;
}

ParseResult tokenize(const string &commandLine)
{
    bool inSingleQuotes = false;
    bool inDoubleQuotes = false;
    bool wordStarted = false;

    vector<Token> tokens;
    string word;

    for (size_t i = 0; i < commandLine.length(); i++)
    {

        if (commandLine[i] == '\\' && !inSingleQuotes && !inDoubleQuotes)
        {
            if (i + 1 < commandLine.length())
            {
                word.push_back(commandLine[i + 1]);
                i++;
                wordStarted = true;
                continue;
            }
            return {tokens, ParseStatus::TrailingBackslash};
        }

        if (commandLine[i] == '\\' && inDoubleQuotes)
        {
            if (i + 1 == commandLine.length())
            {
                return {tokens, ParseStatus::TrailingBackslash};
            }
            if (commandLine[i + 1] == '"' || commandLine[i + 1] == '\\' || commandLine[i + 1] == '$' || commandLine[i + 1] == '`')
            {
                word.push_back(commandLine[i + 1]);
                i++;
                wordStarted = true;
                continue;
            }
        }

        if (commandLine[i] == '\'' && !inDoubleQuotes)
        {
            inSingleQuotes = !inSingleQuotes;
            wordStarted = true;
            continue;
        }

        if (commandLine[i] == '"' && !inSingleQuotes)
        {
            inDoubleQuotes = !inDoubleQuotes;
            wordStarted = true;
            continue;
        }

        if (commandLine[i] == '>' && !inSingleQuotes && !inDoubleQuotes)
        {
            if (wordStarted)
            {
                tokens.push_back({word, TokenType::Word});
                wordStarted = false;
                word.clear();
            }

            if (i + 1 < commandLine.length() && commandLine[i + 1] == '>')
            {
                tokens.push_back({">>", TokenType::RedirectAppend});
                i++;
            }
            else
            {
                tokens.push_back({">", TokenType::RedirectOutput});
            }

            continue;
        }

        if (commandLine[i] == '<' && !inSingleQuotes && !inDoubleQuotes)
        {
            if (wordStarted)
            {
                tokens.push_back({word, TokenType::Word});
                wordStarted = false;
                word.clear();
            }

            tokens.push_back({"<", TokenType::RedirectInput});
            continue;
        }

        if (i + 1 < commandLine.length() && commandLine[i] == '2' && commandLine[i + 1] == '>' && !wordStarted && !inSingleQuotes && !inDoubleQuotes)
        {
            if (i + 2 < commandLine.length() && commandLine[i + 2] == '>')
            {
                tokens.push_back({"2>>", TokenType::RedirectErrorAppend});
                i += 2;
            }
            else
            {
                tokens.push_back({"2>", TokenType::RedirectError});
                i++;
            }

            continue;
        }

        if (commandLine[i] != ' ' || inSingleQuotes || inDoubleQuotes)
        {
            word.push_back(commandLine[i]);
            wordStarted = true;
        }
        else if (wordStarted)
        {
            tokens.push_back({word, TokenType::Word});
            wordStarted = false;
            word.clear();
        }
    }

    if (wordStarted)
    {
        tokens.push_back({word, TokenType::Word});
    }

    if (inSingleQuotes)
    {
        return {tokens, ParseStatus::UnclosedSingleQuote};
    }

    if (inDoubleQuotes)
    {
        return {tokens, ParseStatus::UnclosedDoubleQuote};
    }

    return {tokens, ParseStatus::Complete};
}

optional<Command> parseCommand(const vector<Token> &tokens)
{

    Command command;

    for (size_t i = 0; i < tokens.size(); i++)
    {
        if (tokens[i].type == TokenType::Word)
        {
            command.arguments.push_back(tokens[i].value);
        }
        else if (i + 1 < tokens.size() && tokens[i + 1].type == TokenType::Word)
        {

            if (tokens[i].type == TokenType::RedirectInput)
            {
                command.inputFile = tokens[i + 1].value;
            }
            else if (tokens[i].type == TokenType::RedirectError || tokens[i].type == TokenType::RedirectErrorAppend)
            {
                command.errorFile = tokens[i + 1].value;
                command.errorAppend = tokens[i].type == TokenType::RedirectErrorAppend;
            }
            else
            {
                command.outputFile = tokens[i + 1].value;
                command.append = tokens[i].type == TokenType::RedirectAppend;
            }

            i++;
        }
        else
        {
            return nullopt;
        }
    }

    return command;
}
