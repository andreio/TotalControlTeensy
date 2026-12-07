// Runs the scenarios: each in a process of its own, a line per scenario, and
// a non-zero exit when one fails. Arguments: parts of scenario names, to run
// only those; -l lists them.

#include "check.h"
#include "display.h"
#include "pedal.h"
#include <csignal>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

struct Entry {
  const char *name;
  void (*run)();
};

std::vector<Entry> &scenarios() {
  static std::vector<Entry> list;
  return list;
}

int failures = 0;

const int TIMEOUT_SECONDS = 120;

// Runs one scenario in a child. Returns whether it passed; `output` gets
// what it printed, failed checks and sanitizer reports alike.
bool runScenario(const Entry &entry, bool partsStartHidden, bool pressedReadsHigh,
                 std::string *output) {
  int pipeFds[2];
  if (pipe(pipeFds) != 0) {
    perror("pipe");
    return false;
  }
  fflush(stdout);
  pid_t child = fork();
  if (child == 0) {
    close(pipeFds[0]);
    dup2(pipeFds[1], STDOUT_FILENO);
    dup2(pipeFds[1], STDERR_FILENO);
    close(pipeFds[1]);
    alarm(TIMEOUT_SECONDS);
    simPartsStartHidden = partsStartHidden;
    simPressedReadsHigh = pressedReadsHigh;
    entry.run();
    fflush(stdout);
    _exit(failures ? 1 : 0);
  }
  close(pipeFds[1]);
  char buffer[4096];
  ssize_t count;
  while ((count = read(pipeFds[0], buffer, sizeof(buffer))) > 0) {
    output->append(buffer, count);
  }
  close(pipeFds[0]);
  int status = 0;
  waitpid(child, &status, 0);
  if (WIFSIGNALED(status)) {
    *output += std::string("    ended by signal ") +
               std::to_string(WTERMSIG(status)) +
               (WTERMSIG(status) == SIGALRM ? " (it ran too long)" : "") + "\n";
    return false;
  }
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

} // namespace

SimScenario::SimScenario(const char *name, void (*run)()) {
  scenarios().push_back({name, run});
}

void simFail(const char *file, int line, const std::string &message) {
  const char *slash = strrchr(file, '/');
  printf("    %s:%d: %s\n", slash ? slash + 1 : file, line, message.c_str());
  failures++;
}

int main(int argc, char **argv) {
  std::vector<std::string> filters;
  bool list = false;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "-l")) {
      list = true;
    } else {
      filters.push_back(argv[i]);
    }
  }
  int run = 0;
  int failed = 0;
  for (const Entry &entry : scenarios()) {
    bool wanted = filters.empty();
    for (const std::string &filter : filters) {
      wanted = wanted || strstr(entry.name, filter.c_str());
    }
    if (!wanted) {
      continue;
    }
    if (list) {
      printf("%s\n", entry.name);
      continue;
    }
    // The scenarios that walk the display's pages run twice: with the parts
    // the firmware hides shown when a page loads, and with them hidden.
    bool pages = false;
    for (const char *group : {"pages:", "views:", "quick save:", "edges:"}) {
      pages = pages || !strncmp(entry.name, group, strlen(group));
    }
    // And every scenario runs with the footswitches wired either way.
    for (int variant = 0; variant <= (pages ? 2 : 1); variant++) {
      std::string output;
      bool passed = runScenario(entry, variant == 2, variant == 1, &output);
      printf("%s  %s%s\n", passed ? "PASS" : "FAIL", entry.name,
             variant == 2   ? " [hideable parts start hidden]"
             : variant == 1 ? " [switches read high when pressed]"
                            : "");
      fputs(output.c_str(), stdout);
      run++;
      failed += passed ? 0 : 1;
    }
  }
  if (!list) {
    printf("\n%d scenarios, %d passed, %d failed\n", run, run - failed, failed);
  }
  return failed ? 1 : 0;
}
