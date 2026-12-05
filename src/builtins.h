#pragma once

#include "parser.h"

#include <string>
#include <vector>

bool isBuiltin(const std::string &command);

int executeEcho(const std::vector<std::string> &arguments);
int executePwd();
int executeType(const std::vector<std::string> &arguments);
int executeCd(const std::vector<std::string> &arguments);

void executeBuiltinInChild(const Command &command);
