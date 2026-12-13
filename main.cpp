#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstddef>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace std;

// ---- one segment of a command line, split by "|" ----
struct Stage {
  vector<string> cmd;  // the command and its arguments
  string in_file;      // file after "<" (empty if none)
  string out_file;     // file after ">" (empty if none)
};

// run one stage inside a child process.
// never returns: it either execs or _exit()s.
// note: not const — execvp is a C-era API and wants char*, so we need
// the non-const .data() that gives a char* for each word.
void run_command(Stage& s, int pipe_in, int pipe_out,
                 const vector<int>& tube_fds) {
  // 1. plug the tube into my sockets first (if I have neighbours)
  if (pipe_in >= 0) {
    dup2(pipe_in, STDIN_FILENO);  // read end -> socket no.0
  }
  if (pipe_out >= 0) {
    dup2(pipe_out, STDOUT_FILENO);  // write end -> socket no.1
  }

  // 2. close every raw tube plate (the socket copies survive)
  for (int fd : tube_fds) {
    close(fd);
  }

  // 3. my own redirects (these override the tube if both are given)
  if (!s.out_file.empty()) {
    int fd = open(s.out_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
      perror("open");
      _exit(1);
    }
    dup2(fd, STDOUT_FILENO);
    close(fd);
  }
  if (!s.in_file.empty()) {
    int fd = open(s.in_file.c_str(), O_RDONLY);  // no O_CREAT here
    if (fd < 0) {
      perror("open");
      _exit(1);
    }
    dup2(fd, STDIN_FILENO);
    close(fd);
  }

  // 4. transform into the command
  vector<char*> args;
  for (auto& w : s.cmd) {
    args.push_back(w.data());
  }
  args.push_back(nullptr);

  execvp(args[0], args.data());
  cerr << "mini-shell: command not found: " << s.cmd[0] << "\n";
  _exit(127);
}

int main() {
  int last_status = 0;
  vector<pid_t> background_pids;  // jobs sent to the background, not yet reaped

  while (true) {
    // collect finished background jobs (non-blocking)
    for (size_t k = 0; k < background_pids.size();) {
      int status = 0;
      pid_t r = waitpid(background_pids[k], &status, WNOHANG);
      if (r == background_pids[k]) {  // it finished
        cout << "mini-shell: background job " << background_pids[k]
             << " done\n";
        if (WIFEXITED(status)) {
          cout << "mini-shell:   exit code " << WEXITSTATUS(status) << "\n";
        }
        background_pids.erase(background_pids.begin() + k);  // remove from list
      } else {
        k++;  // still running, check the next one
      }
    }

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

    // background marker: "&" must be the last word
    bool background = false;
    if (words.back() == "&") {
      background = true;
      words.pop_back();
    }

    if (words.empty()) {  // the line was just "&"
      continue;
    }

    // exit command: hand the last grade to whoever ran the shell
    if (words[0] == "exit") {
      return last_status;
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

    // split the words into stages by "|"
    vector<vector<string>> stage_words;
    vector<string> current;
    bool syntax_error = false;
    for (auto& w : words) {
      if (w == "|") {
        if (current.empty()) {  // "|" at the start, or two "|" in a row
          cerr << "syntax error: expected command around |\n";
          syntax_error = true;
          break;
        }
        stage_words.push_back(current);
        current.clear();
      } else {
        current.push_back(w);
      }
    }
    if (!syntax_error) {
      if (current.empty()) {  // line ended with "|"
        cerr << "syntax error: expected command after |\n";
        syntax_error = true;
      } else {
        stage_words.push_back(current);
      }
    }

    // parse each stage: pull out "<" / ">" files, the rest is the command
    vector<Stage> stages;
    for (auto& ws : stage_words) {
      Stage s;
      for (size_t i = 0; i < ws.size(); i++) {
        if (ws[i] == ">" || ws[i] == "<") {
          if (i + 1 >= ws.size()) {  // symbol must be followed by a filename
            cerr << "syntax error: expected filename after " << ws[i] << "\n";
            syntax_error = true;
            break;
          }
          if (ws[i] == ">") {
            s.out_file = ws[i + 1];
          } else {
            s.in_file = ws[i + 1];
          }
          i++;  // skip the filename as well
        } else {
          s.cmd.push_back(ws[i]);
        }
      }
      stages.push_back(s);
    }

    // a stage like "> f" alone has no command at all
    for (auto& s : stages) {
      if (s.cmd.empty()) {
        cerr << "syntax error: missing command\n";
        syntax_error = true;
      }
    }

    if (syntax_error) {
      last_status = 2;
      continue;  // back to the prompt
    }

    // create one tube between every pair of neighbouring stages
    vector<pair<int, int>> tubes;  // {read end, write end}
    vector<int> tube_fds;          // flat list, so children can close them all
    bool pipe_error = false;
    for (size_t k = 0; k + 1 < stages.size(); k++) {
      int fds[2];
      if (pipe(fds) != 0) {
        perror("pipe");
        pipe_error = true;
        break;
      }
      tubes.push_back({fds[0], fds[1]});
      tube_fds.push_back(fds[0]);
      tube_fds.push_back(fds[1]);
    }
    if (pipe_error) {
      for (int fd : tube_fds) {
        close(fd);  // clean up the tubes we already made
      }
      continue;
    }

    // fork one child per stage
    vector<pid_t> pids;
    for (size_t k = 0; k < stages.size(); k++) {
      // my left neighbour's read end / right neighbour's write end
      int pipe_in = (k > 0) ? tubes[k - 1].first : -1;
      int pipe_out = (k + 1 < stages.size()) ? tubes[k].second : -1;

      pid_t pid = fork();
      if (pid == 0) {                                         // child process
        run_command(stages[k], pipe_in, pipe_out, tube_fds);  // never returns
      }
      if (pid < 0) {  // error
        perror("fork");
        break;  // still wait for the children that did start
      }
      pids.push_back(pid);
    }

    // parent: close all tube ends
    for (int fd : tube_fds) {
      close(fd);
    }

    if (background) {
      // do NOT wait: hand the children over to the background list
      cout << "[bg]";
      for (pid_t pid : pids) {
        cout << " " << pid;
        background_pids.push_back(pid);
      }
      cout << "\n";
    } else {
      // foreground: wait for every child, as before
      for (size_t k = 0; k < pids.size(); k++) {
        int status = 0;
        waitpid(pids[k], &status, 0);
        if (k == pids.size() - 1 && WIFEXITED(status)) {
          last_status = WEXITSTATUS(status);  // the last command's grade
        }
      }
    }
  }

  return last_status;
}
