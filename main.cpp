#include <sys/wait.h>
#include <unistd.h>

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
    if (words[0] == "pwd") {
      char buf[1024];
      cout << getcwd(buf, sizeof(buf)) << "\n";
      continue;
    }

    // separate command and arguments
    vector<char*> args;
    for (auto& w : words) {
      args.push_back(w.data());
    }
    args.push_back(nullptr);

    // fork a process and then execute the commands
    pid_t pid = fork();

    if (pid == 0) {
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