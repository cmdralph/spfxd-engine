// Starting other programs, and the time of day, on macOS and Linux.
#ifndef _WIN32
#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int ses_minute_now(void) {
  time_t now = time(NULL);
  struct tm local;
  return localtime_r(&now, &local) ? local.tm_hour * 60 + local.tm_min : -1;
}

const char *ses_wanted_editor(ses_session *ses) {
  (void)ses;
  return getenv("SPFX_EDITOR");
}

bool ses_start_program(const char *const *argv) {
  int channel[2];
  if (!argv[0] || pipe(channel) != 0) return false;
  fcntl(channel[0], F_SETFD, FD_CLOEXEC);
  fcntl(channel[1], F_SETFD, FD_CLOEXEC);
  pid_t child = fork();
  if (child == 0) {
    // A child of the child belongs to nobody, so nothing has to wait for the program to end.
    pid_t own = fork();
    if (own > 0) _exit(0);
    if (own == 0) {
      setsid();
      execvp(argv[0], (char *const *)argv);
    }
    char failed = 1; // The channel closes by itself when the program starts.
    ssize_t written = write(channel[1], &failed, 1);
    _exit(written == 1 ? 1 : 2);
  }
  close(channel[1]);
  char failed = 0;
  ssize_t got = -1;
  if (child > 0) {
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {
    }
    while ((got = read(channel[0], &failed, 1)) < 0 && errno == EINTR) {
    }
  }
  close(channel[0]);
  return child > 0 && got == 0;
}

bool ses_open_with_system(const char *path) {
#ifdef __APPLE__
  // -t: the text editor, never a program that the file's name might ask for.
  return ses_start_program((const char *const[]){"open", "-t", path, NULL});
#else
  return ses_start_program((const char *const[]){"xdg-open", path, NULL});
#endif
}

#endif
