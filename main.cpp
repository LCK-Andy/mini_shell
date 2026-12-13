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

    // find ">"
    size_t gt = words.size();
    for (size_t i = 0; i < words.size(); i++) {
      if (words[i] == ">") {
        gt = i;
        break;
      }
    }

    // ">" must be followed by a filename
    if (gt != words.size() && gt + 1 >= words.size()) {
      cerr << "syntax error: expected filename after >\n";
      last_status = 2;
      continue;
    }

    string out_file;
    size_t cmd_end = words.size();
    if (gt != words.size()) {  // how many words belong to the command?
      out_file = words[gt + 1];
      cmd_end = gt;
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