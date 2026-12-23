# One window at a time keeps the unsaved changes

**Decision.** Of all windows that have a project open, one looks after what is unsaved when it closes. It holds a file
lock that the system drops if the program dies. Another window can be worked in and saved from, says that it is the
second one, and copies what is left unsaved in it to `.spfx/backup` when it closes.

**Why.** At first every window kept a list and merged the others' into its own. Three reviews in a row each found a new
way to lose a change in that, because two lists can't tell which of them is newer in every case. With one writer there
is nothing to merge.

**Cost.** Unsaved work in a second window isn't put back by itself at the next start: it is a copy that a person has to
look for. Saving there avoids that, and the message says so.

The rules are in `modules/documents.md` section 10. Phase 5 replaces the list by a journal under the same lock.
