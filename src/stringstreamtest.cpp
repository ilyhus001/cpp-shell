#include <vector>
#include <string>
#include <sstream>
#include <iostream>

using namespace std;

int main() {
    cout << "Enter command: " << flush;

    string result;
    getline(cin, result);

    istringstream stream(result);
    string word;
    
    vector<string> args;
    vector<char*> argv;

    while (stream >> word) {
        args.push_back(word);
    }

    for (size_t i = 0; i < args.size(); i++) {
        argv.push_back(args[i].data());
        cout << "Argument " << i << ": " << argv[i] << '\n';
    }

    argv.push_back(nullptr);
}