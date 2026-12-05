#pragma once

#include <optional>
#include <string>
#include <vector>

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
    std::string value;
    TokenType type;
};

struct ParseResult {
    std::vector<Token> arguments;
    ParseStatus status;
};

struct Command {
    std::vector<std::string> arguments;
    std::optional<std::string> outputFile;
    std::optional<std::string> inputFile;
    std::optional<std::string> errorFile;
    bool append = false;
    bool errorAppend = false;
};

ParseResult tokenize(const std::string &commandLine);
std::optional<Command> parseCommand(const std::vector<Token> &tokens);
std::optional<std::vector<Command>> parsePipeline(const std::vector<Token> &tokens);
