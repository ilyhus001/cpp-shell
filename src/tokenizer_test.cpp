#include <iostream>
#include <string>
#include <vector>

using namespace std;

int main() {
    string line;
    getline(cin, line);

    bool inSingleQuotes = false;
    bool inDoubleQuotes = false;
    bool wordStarted = false;

    vector<string> arguments;
    string word;

    for (size_t i = 0; i < line.length(); i++) {

        if(line[i] == '\\' && !inSingleQuotes && !inDoubleQuotes && i + 1 < line.length()) {
            word.push_back(line[i + 1]);
            i++;
            wordStarted = true;
            continue;
        }

        if (line[i] == '\'' && !inDoubleQuotes) {
            inSingleQuotes = !inSingleQuotes;
            wordStarted = true;
            continue;
        }

        if (line[i] == '"' && !inSingleQuotes) {
            inDoubleQuotes = !inDoubleQuotes;
            wordStarted = true;
            continue;
        }

        if (line[i] != ' ' || inSingleQuotes || inDoubleQuotes) {
            word.push_back(line[i]);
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

    for (size_t i = 0; i < arguments.size(); i++) {
        cout << "Argument " << i << ": [" << arguments[i] << "]\n";
    }
}