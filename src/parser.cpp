#include "parser.h"

using namespace std;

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
