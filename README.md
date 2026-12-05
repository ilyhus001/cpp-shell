
# MyShell

A Unix-like command-line shell built from scratch in C++20.

MyShell implements command parsing, built-in commands, external program execution, pipelines, file redirection, and signal handling using POSIX system calls.

The project was developed on Ubuntu through Windows Subsystem for Linux (WSL2) as a way to learn C++, operating system concepts, and how Unix shells work internally.

## Features

### Built-in Commands

| Command | Description |
|---------|-------------|
| `echo` | Print text to standard output |
| `pwd` | Display the current working directory |
| `cd` | Change the current working directory |
| `type` | Identify built-ins or locate executables |
| `exit` | Exit the shell |

Examples:

```bash
echo "Hello, World!"
pwd
cd ..
type ls
exit
```

### External Command Execution

MyShell can execute external programs by searching the directories listed in the `PATH` environment variable.

It also supports executing programs using relative and absolute paths.

```bash
ls -la
/bin/echo hello
./program
../program
```

External commands execute in child processes using `fork()` and `execv()`.

The parent shell waits for child processes using `waitpid()`.

### Quoting and Escaping

The command parser supports:

- Single quotes
- Double quotes
- Backslash escaping
- Empty quoted arguments
- Multiline commands with unclosed quotes
- Line continuation using trailing backslashes

Examples:

```bash
echo 'Hello World'
echo "Hello World"
echo Hello\ World
echo "It's a beautiful day"
```

Unclosed quotes cause the shell to display a continuation prompt:

```text
$ echo "Hello
> World"
Hello
World
```

### File Redirection

MyShell supports standard input, standard output, and standard error redirection.

| Operator | Description |
|----------|-------------|
| `>` | Redirect stdout, overwriting the file |
| `>>` | Append stdout to a file |
| `<` | Redirect stdin from a file |
| `2>` | Redirect stderr, overwriting the file |
| `2>>` | Append stderr to a file |

Examples:

```bash
echo hello > output.txt
echo world >> output.txt

cat < output.txt

ls nonexistent 2> errors.txt
ls nonexistent 2>> errors.txt
```

Redirection is implemented using file descriptors and the POSIX `open()`, `dup2()`, and `close()` functions.

Some redirection combinations involving built-in commands are not supported.

### Pipelines

MyShell supports pipelines containing multiple commands.

```bash
ls | wc -l
cat output.txt | grep hello
cat output.txt | grep hello | wc -l
```

Pipelines are implemented using `pipe()`, `fork()`, and `dup2()`.

Each pipeline stage executes in a separate child process.

The shell waits for the processes and tracks the exit status of the final command.

Selected built-in commands can also be used in pipelines.

### Signal Handling

MyShell supports Ctrl+C (`SIGINT`) without terminating the shell itself.

Supported behavior includes:

- Interrupting running external commands
- Interrupting command pipelines
- Clearing unfinished input at the main prompt
- Cancelling multiline commands
- Returning to a fresh prompt after an interruption

The shell uses `sigaction()` to install signal handlers and `sig_atomic_t` to communicate signal state.

Child processes restore the default `SIGINT` behavior.

Interrupted `waitpid()` calls are retried when the error is `EINTR`.

Ctrl+D exits the shell when entered at the main prompt.

### Exit Status Tracking

MyShell tracks the exit status of executed commands.

For external commands, it uses `WIFEXITED()`, `WEXITSTATUS()`, `WIFSIGNALED()`, and `WTERMSIG()` to determine how child processes terminated.

Commands terminated by signals use an exit status of `128 + signal number`.

## Requirements

MyShell requires Linux or a compatible POSIX environment.

### Supported Environments

| Environment | Support |
|-------------|---------|
| Linux | Supported |
| WSL2 (Ubuntu) | Supported |
| Linux virtual machine | Supported |
| Linux Docker container | Supported |
| macOS | Expected to work; not tested |
| Native Windows (CMD/PowerShell) | Not supported |

The shell relies on POSIX system calls such as `fork()`, `execv()`, `pipe()`, `dup2()`, `waitpid()`, and `sigaction()`.

These APIs are not available natively through standard Windows C++ toolchains.

Windows users can run MyShell through WSL2.

### Build Dependencies

- GCC with C++20 support
- GNU Make
- Python 3 for automated tests

On Ubuntu or WSL2, install the dependencies with:

```bash
sudo apt update
sudo apt install build-essential python3
```

## Building and Running

Clone the repository:

```bash
git clone https://github.com/ilyhus001/cpp-shell.git
cd cpp-shell
```

Compile the project:

```bash
make
```

Run the shell:

```bash
./myshell
```

Alternatively, build and run it with:

```bash
make run
```

Example session:

```text
$ pwd
/home/user/cpp-shell
$ echo "Hello from MyShell!"
Hello from MyShell!
$ type ls
ls is /usr/bin/ls
$ echo hello | wc -c
6
$ exit
```

## Testing

MyShell includes automated tests written using Python's built-in `unittest` framework.

To run the test suite:

```bash
make test
```

Alternatively:

```bash
python3 -m unittest discover -s tests -p "test_*.py" -v
```

The test suite covers:

- Built-in command execution
- External commands
- PATH resolution
- Relative and absolute executable paths
- Quoting and escaping
- Multiline input
- File redirection
- Multiple-command pipelines
- Exit statuses
- Ctrl+C signal handling
- End-of-file behavior

The tests check command output, error output, exit statuses, and other expected shell behavior.

## Build Commands

| Command | Description |
|---------|-------------|
| `make` | Compile the shell |
| `make run` | Build and run the shell |
| `make test` | Build and run automated tests |
| `make clean` | Remove the compiled executable |

To perform a clean build:

```bash
make clean
make
```

## Project Structure

```text
cpp-shell/
├── src/
│   ├── main.cpp
│   ├── parser.cpp
│   ├── parser.h
│   ├── executor.cpp
│   ├── executor.h
│   ├── builtins.cpp
│   ├── builtins.h
│   ├── signals.cpp
│   └── signals.h
├── tests/
│   └── test_shell.py
├── Makefile
├── README.md
└── .gitignore
```

### Source Files

**main.cpp**

Contains the read-evaluate-print loop (REPL), input handling, command dispatch, and coordination of command execution.

**parser.h / parser.cpp**

Define the command structures and implement tokenization, quoting, escaping, redirection parsing, and pipeline parsing.

**executor.h / executor.cpp**

Handle executable lookup, process creation, file redirection, pipelines, and child process exit statuses.

**builtins.h / builtins.cpp**

Implement the built-in commands and provide the logic for identifying built-ins.

**signals.h / signals.cpp**

Define the SIGINT handler and shared signal state used by the main input loop.

## How It Works

MyShell follows a read-evaluate-print loop.

### 1. Read Input

The shell displays a prompt and reads a command using `std::getline()`.

### 2. Tokenize

Input is converted into tokens while handling quotes, escaped characters, and shell operators.

For example:

```bash
echo "hello world" > output.txt
```

The parser identifies the command arguments and output redirection operator.

### 3. Parse Commands

Tokens are converted into `Command` structures containing:

- Command arguments
- Input redirection
- Output redirection
- Error redirection
- Append settings

Pipelines are represented as a sequence of commands.

### 4. Execute

Built-in commands execute through their corresponding functions.

External commands use:

```text
fork()
  |
  +-- Child process
  |     |
  |     +-- Configure redirection
  |     +-- execv()
  |
  +-- Parent process
        |
        +-- waitpid()
        +-- Collect exit status
```

Pipelines create multiple child processes connected through pipes.

### 5. Return to Prompt

After execution, the shell collects the relevant exit status and displays another prompt.

## Limitations

MyShell is an educational Unix-like shell and is not intended to replace Bash or another fully featured shell.

The following features are not implemented:

- Command history and arrow-key navigation
- Tab completion
- Environment-variable expansion
- Command substitution
- Background jobs
- Full terminal job control
- Shell scripting constructs such as `if`, `for`, and `while`
- Full POSIX shell compatibility

Some combinations of built-in commands, pipelines, and file redirection are unsupported.

## Future Improvements

Potential future additions include:

- Command history and interactive line editing
- Tab completion
- Environment-variable expansion
- Background process execution
- Full job control
- Additional built-in commands
- More extensive error handling and test coverage

## License

This project is licensed under the MIT License. See the [LICENSE](LICENSE) file for details.
