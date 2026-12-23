// Starting other programs, and the time of day, on Windows.
#include "internal.h"

#include <windows.h>

#define MOST_LETTERS 32768

int ses_minute_now(void) {
  SYSTEMTIME local;
  GetLocalTime(&local);
  return local.wHour * 60 + local.wMinute;
}

// The C library's getenv gives text in the code page of the system, which can't hold every path, and doesn't
// see what was set after the program started.
const char *ses_wanted_editor(ses_session *ses) {
  DWORD length = GetEnvironmentVariableW(L"SPFX_EDITOR", NULL, 0);
  if (!length || length >= MOST_LETTERS) return NULL;
  wchar_t *wide = ses_arena_alloc(ses->frame, length * sizeof(wchar_t));
  DWORD got = GetEnvironmentVariableW(L"SPFX_EDITOR", wide, length);
  if (!got || got >= length) return NULL;
  int size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
  if (size <= 0) return NULL;
  char *text = ses_arena_alloc(ses->frame, (size_t)size);
  return WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, size, NULL, NULL) == size ? text : NULL;
}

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

// The file that a name without a folder stands for on PATH. CreateProcessW tries only ".exe" by itself, and
// many editors put a batch file there, as VS Code does with code.cmd. It would also look in the editor's
// folder and the current one, where anyone may have put a program, so it is never given a bare name.
static bool find_program(const wchar_t *name, wchar_t *path, wchar_t *found) {
  static const wchar_t *const endings[] = {L".com", L".exe", L".bat", L".cmd"};
  DWORD length = GetEnvironmentVariableW(L"PATH", path, MOST_LETTERS);
  if (!length || length >= MOST_LETTERS) return false;
  for (int i = 0; i < 4; i++) { // An ending the name has already is kept.
    length = SearchPathW(path, name, endings[i], MOST_LETTERS, found, NULL);
    if (length && length < MOST_LETTERS) return true;
  }
  return false;
}

static bool is_batch(const wchar_t *program) {
  const wchar_t *ending = wcsrchr(program, L'.');
  return ending && (!lstrcmpiW(ending, L".cmd") || !lstrcmpiW(ending, L".bat"));
}

bool ses_start_program(const char *const *argv) {
  // The line, one word of it, PATH, the program, and cmd.exe.
  wchar_t *line = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 5 * MOST_LETTERS * sizeof(wchar_t));
  if (!line) return false;
  wchar_t *word = line + MOST_LETTERS, *path = word + MOST_LETTERS, *found = path + MOST_LETTERS,
          *shell = found + MOST_LETTERS;
  bool good =
      argv[0] && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, argv[0], -1, word, MOST_LETTERS) > 0;
  const wchar_t *program = NULL;
  if (good && wcspbrk(word, L"\\/:")) {
    // Taken as written. CreateProcessW would give a batch file to cmd.exe by itself, its words unchecked.
    if (is_batch(word)) program = wcscpy(found, word);
  } else if (good) {
    good = find_program(word, path, found);
    program = good ? found : NULL;
  }
  bool batch = program && is_batch(program);
  size_t at = 0;
  if (batch) {
    // cmd.exe reads the line once more, so only words that mean nothing to it are passed on.
    UINT length = GetSystemDirectoryW(shell, MOST_LETTERS);
    good = good && length && length < MOST_LETTERS - 16 && !wcspbrk(program, L"%!\"");
    for (const char *const *next = argv + 1; good && *next; next++) good = ses_batch_can_take(*next);
    if (good) {
      wcscpy(shell + length, L"\\cmd.exe");
      wcscpy(line, L"cmd.exe /d /v:off /s /c \"");
      at = wcslen(line);
    }
  }
  for (size_t i = 0; good && argv[i]; i++) {
    good = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, argv[i], -1, word, MOST_LETTERS) > 0;
    if (good) at = add_word(line, at, i == 0 && batch ? program : word);
    good = good && at < MOST_LETTERS - 2;
  }
  if (good && batch) wcscpy(line + at, L"\""); // /s takes this quote and the first off again.
  STARTUPINFOW start = {.cb = sizeof(start)};
  PROCESS_INFORMATION process;
  good = good && CreateProcessW(batch ? shell : program, line, NULL, NULL, FALSE,
                                batch ? CREATE_NO_WINDOW : 0, NULL, NULL, &start, &process);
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
