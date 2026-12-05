"""End-to-end tests for the C++20 myshell project (Linux/WSL).

Run from the project root after building:
    g++ -std=c++20 -Wall -Wextra src/main.cpp -o myshell
    python3 -m unittest discover -s tests -v

To use a different binary:
    MYSHELL_BINARY=/absolute/path/to/myshell python3 -m unittest discover -s tests -v
"""

import errno
import os
import pty
import select
import signal
import subprocess
import tempfile
import time
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SHELL = Path(os.environ.get("MYSHELL_BINARY", ROOT / "myshell")).resolve()


def without_prompts(output):
    """Remove prompts, including several prompts printed on the same line."""
    return output.replace("$ ", "")


class ShellTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not SHELL.is_file() or not os.access(SHELL, os.X_OK):
            raise RuntimeError(
                f"Shell binary not found or not executable: {SHELL}\n"
                "First run: g++ -std=c++20 -Wall -Wextra src/main.cpp -o myshell"
            )

    def setUp(self):
        self.workdir = tempfile.TemporaryDirectory(prefix="myshell_test_")
        self.addCleanup(self.workdir.cleanup)
        self.cwd = Path(self.workdir.name)

    def run_shell(self, *commands, eof=False, timeout=5, env=None):
        """Run shell commands in a fresh temporary directory.

        By default, append 'exit' and check the status returned by that command.
        When eof=True, close standard input to test Ctrl+D/EOF behavior.
        """
        lines = list(commands)
        if not eof:
            lines.append("exit")
        script = "\n".join(lines) + "\n" if lines else ""
        environment = os.environ.copy()
        if env:
            environment.update(env)
        return subprocess.run(
            [str(SHELL)],
            input=script,
            text=True,
            capture_output=True,
            cwd=self.cwd,
            env=environment,
            timeout=timeout,
            check=False,
        )

    def output(self, result):
        return without_prompts(result.stdout)

    def make_executable(self, name, content):
        path = self.cwd / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
        path.chmod(0o755)
        return path

    # ---------- Built-in commands ----------

    def test_echo(self):
        result = self.run_shell("echo hello world")
        self.assertEqual(self.output(result), "hello world\n")
        self.assertEqual(result.returncode, 0)

    def test_echo_without_arguments(self):
        self.assertEqual(self.output(self.run_shell("echo")), "\n")

    def test_pwd(self):
        result = self.run_shell("pwd")
        self.assertEqual(self.output(result), str(self.cwd) + "\n")

    def test_cd_to_child_directory(self):
        (self.cwd / "subdir").mkdir()
        result = self.run_shell("cd subdir", "pwd")
        self.assertEqual(self.output(result), str(self.cwd / "subdir") + "\n")

    def test_cd_parent(self):
        (self.cwd / "subdir").mkdir()
        result = self.run_shell("cd subdir", "cd ..", "pwd")
        self.assertEqual(self.output(result), str(self.cwd) + "\n")

    def test_cd_without_arguments_uses_home(self):
        home = self.cwd / "home"
        home.mkdir()
        result = self.run_shell("cd", "pwd", env={"HOME": str(home)})
        self.assertEqual(self.output(result), str(home) + "\n")

    def test_cd_nonexistent_directory(self):
        result = self.run_shell("cd definitely_does_not_exist")
        self.assertIn("cd:", result.stderr)
        self.assertEqual(result.returncode, 1)

    def test_type_builtin(self):
        for name in ("echo", "pwd", "cd", "type", "exit"):
            with self.subTest(name=name):
                result = self.run_shell(f"type {name}")
                self.assertIn(f"{name} is a shell builtin", self.output(result))

    def test_type_external(self):
        result = self.run_shell("type ls")
        self.assertRegex(self.output(result), r"ls is .+/ls\n")

    def test_type_nonexistent(self):
        result = self.run_shell("type zzz_nonexistent_command_1234")
        self.assertIn("zzz_nonexistent_command_1234: not found", self.output(result))
        self.assertEqual(result.returncode, 1)

    def test_empty_and_whitespace_lines(self):
        result = self.run_shell("", "   ", "echo okay")
        self.assertEqual(self.output(result), "okay\n")

    # ---------- Quoting and tokenization ----------

    def test_single_quotes(self):
        self.assertEqual(self.output(self.run_shell("echo 'hello world'")), "hello world\n")

    def test_double_quotes(self):
        self.assertEqual(self.output(self.run_shell('echo "hello world"')), "hello world\n")

    def test_adjacent_quoted_and_unquoted_text(self):
        self.assertEqual(self.output(self.run_shell("echo pre'hello world'post")), "prehello worldpost\n")

    def test_escaped_space(self):
        self.assertEqual(self.output(self.run_shell(r"echo hello\ world")), "hello world\n")

    def test_escaped_double_quote(self):
        self.assertEqual(self.output(self.run_shell(r'echo "say \"hello\""')), 'say "hello"\n')

    def test_backslash_literal_inside_single_quotes(self):
        self.assertEqual(self.output(self.run_shell(r"echo 'a\b'")), "a\\b\n")

    def test_literal_pipe_inside_quotes(self):
        self.assertEqual(self.output(self.run_shell("echo 'one|two'")), "one|two\n")

    def test_literal_redirection_inside_quotes(self):
        self.assertEqual(self.output(self.run_shell('echo "a>b"')), "a>b\n")

    def test_escaped_pipe_is_literal(self):
        self.assertEqual(self.output(self.run_shell(r"echo a\|b")), "a|b\n")

    def test_empty_quoted_argument(self):
        result = self.run_shell("/bin/printf '<%s>\\n' ''")
        self.assertEqual(self.output(result), "<>\n")

    def test_multiline_single_quote(self):
        result = self.run_shell("echo 'first", "second'")
        self.assertIn("first\nsecond\n", result.stdout)

    def test_multiline_double_quote(self):
        result = self.run_shell('echo "first', 'second"')
        self.assertIn("first\nsecond\n", result.stdout)

    def test_multiline_backslash_continuation(self):
        result = self.run_shell("echo hel\\", "lo")
        self.assertIn("hello\n", result.stdout)

    # ---------- External commands and PATH ----------

    def test_external_command_by_name(self):
        result = self.run_shell("/bin/echo external")
        self.assertEqual(self.output(result), "external\n")

    def test_absolute_path(self):
        result = self.run_shell("/bin/true")
        self.assertEqual(result.returncode, 0)

    def test_relative_executable(self):
        self.make_executable("hello.sh", "#!/bin/sh\necho relative-executable\n")
        result = self.run_shell("./hello.sh")
        self.assertEqual(self.output(result), "relative-executable\n")
        self.assertEqual(result.returncode, 0)

    def test_nested_relative_executable(self):
        self.make_executable("bin/hello.sh", "#!/bin/sh\necho nested-executable\n")
        result = self.run_shell("./bin/hello.sh")
        self.assertEqual(self.output(result), "nested-executable\n")

    def test_path_search_with_custom_directory(self):
        bindir = self.cwd / "bin"
        bindir.mkdir()
        self.make_executable("bin/customcmd", "#!/bin/sh\necho found-via-PATH\n")
        result = self.run_shell("customcmd", env={"PATH": str(bindir)})
        self.assertEqual(self.output(result), "found-via-PATH\n")

    def test_missing_command(self):
        result = self.run_shell("zzz_nonexistent_command_1234")
        self.assertIn("zzz_nonexistent_command_1234: command not found", result.stderr)
        self.assertEqual(result.returncode, 127)

    def test_missing_explicit_path_does_not_search_path(self):
        result = self.run_shell("./ls")
        self.assertIn("./ls: command not found", result.stderr)
        self.assertEqual(result.returncode, 127)

    def test_nonexecutable_file_is_not_run(self):
        path = self.cwd / "not_executable"
        path.write_text("#!/bin/sh\necho should_not_run\n", encoding="utf-8")
        path.chmod(0o644)
        result = self.run_shell("./not_executable")
        self.assertNotIn("should_not_run", self.output(result))
        self.assertNotEqual(result.returncode, 0)

    # ---------- Redirection ----------

    def test_builtin_stdout_redirection(self):
        result = self.run_shell("echo hello > out.txt")
        self.assertEqual((self.cwd / "out.txt").read_text(), "hello\n")
        self.assertEqual(self.output(result), "")

    def test_external_stdout_redirection(self):
        self.run_shell("/bin/echo hello > out.txt")
        self.assertEqual((self.cwd / "out.txt").read_text(), "hello\n")

    def test_stdout_append(self):
        self.run_shell("echo first > out.txt", "echo second >> out.txt")
        self.assertEqual((self.cwd / "out.txt").read_text(), "first\nsecond\n")

    def test_stdout_overwrite(self):
        self.run_shell("echo first > out.txt", "echo second > out.txt")
        self.assertEqual((self.cwd / "out.txt").read_text(), "second\n")

    def test_external_stdin_redirection(self):
        (self.cwd / "in.txt").write_text("from-file\n", encoding="utf-8")
        result = self.run_shell("cat < in.txt")
        self.assertEqual(self.output(result), "from-file\n")

    def test_stderr_redirection_for_missing_command(self):
        result = self.run_shell("zzz_missing_123 2> errors.txt")
        self.assertEqual(result.stderr, "")
        self.assertIn("zzz_missing_123: command not found", (self.cwd / "errors.txt").read_text())
        self.assertEqual(result.returncode, 127)

    def test_stderr_append(self):
        self.run_shell("zzz_missing_123 2> errors.txt", "zzz_missing_123 2>> errors.txt")
        contents = (self.cwd / "errors.txt").read_text()
        self.assertEqual(contents.count("zzz_missing_123: command not found"), 2)

    def test_stderr_redirection_for_external_command(self):
        result = self.run_shell("/bin/ls nonexistent_123 2> errors.txt")
        self.assertEqual(result.stderr, "")
        self.assertIn("nonexistent_123", (self.cwd / "errors.txt").read_text())

    def test_redirection_with_quoted_filename(self):
        self.run_shell("echo hello > 'file with spaces.txt'")
        self.assertEqual((self.cwd / "file with spaces.txt").read_text(), "hello\n")

    def test_input_redirection_missing_file(self):
        result = self.run_shell("cat < missing_input_file_123")
        self.assertIn("open:", result.stderr)
        self.assertEqual(result.returncode, 1)

    def test_builtin_output_restored_after_redirection(self):
        result = self.run_shell("echo hidden > out.txt", "echo visible")
        self.assertEqual(self.output(result), "visible\n")

    def test_builtin_stderr_restored_after_redirection(self):
        result = self.run_shell("echo okay 2> errors.txt", "cd definitely_missing_dir")
        self.assertIn("cd:", result.stderr)
        self.assertEqual((self.cwd / "errors.txt").read_text(), "")

    def test_invalid_redirection_missing_target(self):
        result = self.run_shell("echo hello >")
        self.assertIn("syntax error: invalid pipeline", result.stderr)

    # ---------- Pipelines ----------

    def test_two_stage_pipeline(self):
        result = self.run_shell("echo hello | cat")
        self.assertEqual(self.output(result), "hello\n")

    def test_three_stage_pipeline(self):
        result = self.run_shell("echo hello | cat | tr a-z A-Z")
        self.assertEqual(self.output(result), "HELLO\n")

    def test_pipeline_with_multiple_builtins(self):
        result = self.run_shell("echo hello | type echo")
        self.assertEqual(self.output(result), "echo is a shell builtin\n")

    def test_pipeline_output_redirection(self):
        self.run_shell("echo hello | tr a-z A-Z > result.txt")
        self.assertEqual((self.cwd / "result.txt").read_text(), "HELLO\n")

    def test_pipeline_stdin_redirection(self):
        (self.cwd / "input.txt").write_text("hello\n", encoding="utf-8")
        result = self.run_shell("cat < input.txt | tr a-z A-Z")
        self.assertEqual(self.output(result), "HELLO\n")

    def test_last_pipeline_command_sets_success_status(self):
        result = self.run_shell("/bin/false | /bin/true")
        self.assertEqual(result.returncode, 0)

    def test_last_pipeline_command_sets_failure_status(self):
        result = self.run_shell("/bin/true | /bin/false")
        self.assertEqual(result.returncode, 1)

    def test_unsupported_builtin_in_pipeline(self):
        result = self.run_shell("cd .. | cat")
        self.assertIn("built-in pipeline is not supported", result.stderr)

    def test_leading_pipe_rejected(self):
        result = self.run_shell("| cat")
        self.assertIn("syntax error: invalid pipeline", result.stderr)

    def test_trailing_pipe_rejected(self):
        result = self.run_shell("echo hello |")
        self.assertIn("syntax error: invalid pipeline", result.stderr)

    def test_double_pipe_rejected(self):
        result = self.run_shell("echo hello | | cat")
        self.assertIn("syntax error: invalid pipeline", result.stderr)

    # ---------- Exit status and EOF ----------

    def test_exit_preserves_success_status(self):
        self.assertEqual(self.run_shell("/bin/true").returncode, 0)

    def test_exit_preserves_failure_status(self):
        self.assertEqual(self.run_shell("/bin/false").returncode, 1)

    def test_later_success_overrides_prior_failure(self):
        self.assertEqual(self.run_shell("/bin/false", "echo recovered").returncode, 0)

    def test_eof_exits_shell(self):
        result = self.run_shell("echo eof-works", eof=True, timeout=3)
        self.assertEqual(self.output(result), "eof-works\n")
        self.assertEqual(result.returncode, 0)

    # ---------- Terminal-driven signals (requires Linux/WSL PTY) ----------

    def start_interactive_shell(self):
        """Start shell in a real pseudo-terminal, allowing actual Ctrl+C testing."""
        pid, master = pty.fork()
        if pid == 0:
            os.chdir(self.cwd)
            os.execv(str(SHELL), [str(SHELL)])

        def cleanup():
            try:
                os.killpg(pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            try:
                os.waitpid(pid, 0)
            except ChildProcessError:
                pass
            os.close(master)

        self.addCleanup(cleanup)
        self.read_until(master, b"$ ")
        return master

    def read_until(self, master, marker, timeout=4):
        deadline = time.monotonic() + timeout
        output = bytearray()
        while marker not in output:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                self.fail(f"Timed out waiting for {marker!r}; got {bytes(output)!r}")
            ready, _, _ = select.select([master], [], [], remaining)
            if not ready:
                self.fail(f"Timed out waiting for {marker!r}; got {bytes(output)!r}")
            try:
                piece = os.read(master, 4096)
            except OSError as exc:
                if exc.errno == errno.EIO:
                    self.fail(f"Shell exited before {marker!r}; got {bytes(output)!r}")
                raise
            if not piece:
                self.fail(f"Shell exited before {marker!r}; got {bytes(output)!r}")
            output.extend(piece)
        return bytes(output)

    def test_ctrl_c_at_empty_prompt(self):
        master = self.start_interactive_shell()
        os.write(master, b"\x03")
        self.read_until(master, b"$ ")
        os.write(master, b"echo alive\n")
        self.assertIn(b"\r\nalive\r\n", self.read_until(master, b"\r\nalive\r\n"))

    def test_ctrl_c_discards_partially_typed_command(self):
        master = self.start_interactive_shell()
        os.write(master, b"echo MUST_NOT_EXECUTE")
        os.write(master, b"\x03")
        interrupted_output = self.read_until(master, b"$ ")
        self.assertNotIn(b"\r\nMUST_NOT_EXECUTE\r\n", interrupted_output)
        os.write(master, b"echo alive\n")
        self.assertIn(b"\r\nalive\r\n", self.read_until(master, b"\r\nalive\r\n"))

    def test_ctrl_c_cancels_multiline_input(self):
        master = self.start_interactive_shell()
        os.write(master, b"echo 'MUST_NOT_EXECUTE\n")
        self.read_until(master, b"> ")
        os.write(master, b"more text")
        os.write(master, b"\x03")
        interrupted_output = self.read_until(master, b"$ ")
        self.assertNotIn(b"\r\nMUST_NOT_EXECUTE\r\n", interrupted_output)
        os.write(master, b"echo alive\n")
        self.assertIn(b"\r\nalive\r\n", self.read_until(master, b"\r\nalive\r\n"))

    def test_ctrl_c_interrupts_external_sleep(self):
        master = self.start_interactive_shell()
        os.write(master, b"sleep 30\n")
        self.read_until(master, b"sleep 30\r\n")
        time.sleep(0.15)  # Let sleep start before interrupting it.
        os.write(master, b"\x03")
        self.read_until(master, b"$ ", timeout=4)
        os.write(master, b"echo alive\n")
        self.read_until(master, b"\r\nalive\r\n")

    def test_ctrl_c_interrupts_pipeline(self):
        master = self.start_interactive_shell()
        os.write(master, b"sleep 30 | cat\n")
        self.read_until(master, b"sleep 30 | cat\r\n")
        time.sleep(0.15)
        os.write(master, b"\x03")
        self.read_until(master, b"$ ", timeout=4)
        os.write(master, b"echo alive\n")
        self.read_until(master, b"\r\nalive\r\n")


if __name__ == "__main__":
    unittest.main(verbosity=2)
