// Starting other programs on Windows.
#include "internal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define MOST_LETTERS 32768

// Adds an argument the way CommandLineToArgvW and the C library take it apart again.
static size_t add_word(wchar_t *line, size_t at, const wchar_t *word) {
  if (at + 2 * wcslen(word) + 4 > MOST_LETTERS) return MOST_LETTERS;
  if (at) line[at++] = L' ';
  line[at++] = L'"';
  size_t slashes = 0;
  for (; *word; word++) {
    if (*word == L'"') // Backslashes count double before a quote, and it needs one of its own.
      for (slashes++; slashes > 0; slashes--) line[at++] = L'\\';
    slashes = *word == L'\\' ? slashes + 1 : 0;
    line[at++] = *word;
  }
  for (; slashes > 0; slashes--) line[at++] = L'\\';
  line[at++] = L'"';
  line[at] = 0;
  return at;
}

bool ses_start_program(const char *const *argv) {
  wchar_t *line = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 2 * MOST_LETTERS * sizeof(wchar_t));
  if (!line) return false;
  wchar_t *word = line + MOST_LETTERS;
  size_t at = 0;
  bool good = argv[0] != NULL;
  for (; good && *argv; argv++) {
    good = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, *argv, -1, word, MOST_LETTERS) > 0;
    if (good) at = add_word(line, at, word);
    good = good && at < MOST_LETTERS;
  }
  STARTUPINFOW start = {.cb = sizeof(start)};
  PROCESS_INFORMATION process;
  good = good && CreateProcessW(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &start, &process);
  if (good) {
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  }
  HeapFree(GetProcessHeap(), 0, line);
  return good;
}

bool ses_open_with_system(const char *path) {
  // Always a text editor: what is registered for a file's ending might run it.
  return ses_start_program((const char *const[]){"notepad.exe", path, NULL});
}
