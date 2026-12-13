#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstddef>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

int main() {
  int last_status = 0;

  while (true) {
    // print input prompt
    cout << "mini-shell [" << last_status << "]> " << flush;

    // read the whole line
    string line;
    if (!getline(cin, line)) {
      cout << "\n";
      break;
    }

    // split the line with whitespaces
    istringstream iss(line);
    vector<string> words;
    string word;
    while (iss >> word) {
      words.push_back(word);
    }
    if (words.empty()) {
      continue;
    }

    // debug: print all word in words
    // for (auto w : words) {
    //   cout << w << endl;
    // }

    // exit command
    if (words[0] == "exit") {
      break;
    }

    // cd command
    if (words[0] == "cd") {
      if (words.size() < 2) {
        cerr << "cd: missing directory\n";
        last_status = 1;
      } else if (chdir(words[1].c_str()) != 0) {
        // chdir failed: print the reason, e.g. no such directory
        perror("cd");
        last_status = 1;
      } else {
        last_status = 0;
      }
      continue;
    }

    // pwd command
    // if (words[0] == "pwd") {
    //   char buf[1024];
    //   cout << getcwd(buf, sizeof(buf)) << "\n";
    //   continue;
    // }

    // pipelining "|"
    size_t pipe_pos = words.size();
    for (size_t i = 0; i < words.size(); i++) {
      if (words[i] == "|") {
        pipe_pos = i;
        break;
      }
    }

    if (pipe_pos != words.size()) {
      // connecting 2 commands by a pipe

      // left: words[0 ... pipe_pos)
      // right: words[pipe_pos+1 ... end]
      if (pipe_pos == 0 || pipe_pos + 1 >= words.size()) {
        cerr << "syntax error: expected command around |\n";
        last_status = 2;
        continue;
      }

      // build args for both sides
      vector<char*> args_left, args_right;
      for (size_t i = 0; i < pipe_pos; i++) {
        args_left.push_back(words[i].data());
      }
      args_left.push_back(nullptr);

      for (size_t i = pipe_pos + 1; i < words.size(); i++) {
        args_right.push_back(words[i].data());
      }
      args_right.push_back(nullptr);

      // create the pipe before forking
      int tube[2];
      if (pipe(tube) != 0) {
        perror("pipe");
        continue;
      }

      // left: stdout -> write end of tube
      pid_t pid_left = fork();
      if (pid_left == 0) {
        dup2(tube[1], STDOUT_FILENO);
        close(tube[0]);
        close(tube[1]);
        execvp(args_left[0], args_left.data());
        cerr << "mini-shell: command not found: " << words[0] << "\n";
        _exit(127);
      }

      
      // right: stdin -> read end of tube
      pid_t pid_right = fork();
      if (pid_right == 0) {
        dup2(tube[0], STDIN_FILENO);
        close(tube[0]);
        close(tube[1]);
        execvp(args_right[0], args_right.data());
        cerr << "mini-shell: command not found: " << words[pipe_pos + 1]
             << "\n";
        _exit(127);
      }

      // parent: close BOTH ends, then wait for BOTH children
      close(tube[0]);
      close(tube[1]);
      int status = 0;
      waitpid(pid_left, &status, 0);
      if (WIFEXITED(status)) {
        last_status = WEXITSTATUS(status);
      }
      waitpid(pid_right, &status, 0);
      if (WIFEXITED(status)) {
        last_status = WEXITSTATUS(status);
      }

      continue;  // pipe line done, back to the prompt
    }

    // find "<" and ">" if any
    string in_file, out_file;
    size_t cmd_end = words.size();  // where the command part stops
    bool syntax_error = false;

    for (size_t i = 0; i < words.size(); i++) {
      if (words[i] == ">" || words[i] == "<") {
        // symbol must be followed by a filename
        if (i + 1 >= words.size()) {
          cerr << "syntax error: expected filename after " << words[i] << "\n";
          syntax_error = true;
          break;
        }
        // the command part stops at the first symbol
        if (cmd_end == words.size()) {
          cmd_end = i;
        }
        if (words[i] == ">") {
          out_file = words[i + 1];
        } else {
          in_file = words[i + 1];
        }
      }
    }

    if (syntax_error) {
      last_status = 2;
      continue;  // back to the prompt
    }

    // separate command and arguments
    // separate command and arguments (stop before ">" if any)
    vector<char*> args;
    for (size_t i = 0; i < cmd_end; i++) {
      args.push_back(words[i].data());
    }
    args.push_back(nullptr);

    // fork a process and then execute the commands
    pid_t pid = fork();

    if (pid == 0) {
      // redirect stdout if ">" was given
      if (!out_file.empty()) {
        int fd = open(out_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) {
          perror("open");
          _exit(1);
        }
        dup2(fd, STDOUT_FILENO);  // plug the file into socket no.1
        close(fd);                // the fd plate is no longer needed
      }

      // redirect stdin if "<" was given
      if (!in_file.empty()) {
        int fd = open(in_file.c_str(), O_RDONLY);  // read-only, and NO O_CREAT
        if (fd < 0) {
          perror("open");  // e.g. No such file or directory
          _exit(1);
        }
        dup2(fd, STDIN_FILENO);  // plug the file into socket no.0
        close(fd);
      }

      // chile process
      execvp(args[0], args.data());

      std::cerr << "mini-shell: command not found: " << words[0] << "\n";

      _exit(127);  // _exit do C++ clean up
    } else if (pid > 0) {
      // parent process
      int status = 0;
      waitpid(pid, &status, 0);

      if (WIFEXITED(status)) {
        last_status = WEXITSTATUS(status);
      }
    } else {
      // fork error
      perror("fork");
    }
  }

  return 0;
}