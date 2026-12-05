
#pragma once

#include "parser.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

std::optional<std::filesystem::path> findExecutable(const std::string &command);

bool redirectFile(const std::string &filename, int targetFd, bool append);

void executeExternal(const Command &command);

int executePipeline(const std::vector<Command> &commands);
