# Documents, commands, project format and asset pipeline

> The whole design. The headers declare only what is built so far.

The core of `libspfx_tools`. Interfaces: `include/spfx/tools/{document,command,project}.h`, and
`include/spfx/blob.h` on the runtime side. Example project: `tests/data/projects/coin-cave`.
Nothing here has been compiled or measured. `UNVERIFIED` marks what was not confirmed.

## 1. Model

1. **A project file is a list of blocks, one per object, one line per field.** A document is that list read
   into a tree. It keeps the bytes of every line, so saving rewrites only what was edited.
2. **A field value is TOML text.** The store converts it only when someone asks, so unknown and newer data
   survives, and the journal, merge, clipboard and command line all speak one form.
3. **Every change is one of four edits, and each carries what was there before.** An edit applies only while
   its "before" still holds. This one rule is undo, redo, taking in outside changes, the git merge, crash
   recovery and keeping changes from Play.
4. **Everything is addressed as (document ID, object ID).** Engine files never refer by path or index.
5. **The runtime sees only cooked blobs**, from an asset source: the project while developing, a pack after
   export. Both give the same bytes.

Layers, each using only those before it:

| Layer | Holds | Touches files or threads |
|---|---|---|
| document | IDs, file text, trees, edits, history, diff, merge, clipboard | no |
| project | scan, asset IDs, saving, journal, watching, uses, upgrade | yes |
| cook | importers, cache, blobs, pack, live link | yes, imports on workers |
| command, cli | the command table and the `spfx` program | through the above |

The tools never run on the web, so their file calls block. Only imports run in the background. A store and a
project belong to the thread that created them.

## 2. IDs and references

**Text form:** 12 characters of `0123456789abcdefghjkmnpqrstvwxyz` (no `i l o u`), the first a digit.
58 random bits from the operating system; `spfx_id` (a `uint64_t`) in memory and in blobs; zero is none.

* The leading digit means an ID can never be mistaken for a name, a component or a TOML group.
* Chance of any collision among a million IDs is about 1.4 in a million; repeats are detected anyway.
* Asset IDs are unique in a project, object IDs in a document, so copying a scene file is safe.
* `derive(a, b)` is SHA-256 of both, folded into the same range. An entity's runtime ID is derived from the
  scene ID, then each prefab instance on the way, then the object. It is the same after every cook and
  differs between two copies of a scene.

A **reference** is one string: IDs that resolve, then a hint for people that never does.

| Form | Meaning |
|---|---|
| `"@7e6szaeavsnt art/hero.png"` | an asset |
| `"@1h15g5e4g7x0:mesh/Body models/knight.glb"` | a part of an imported file |
| `"#25b9ee0zbgj0 Player"` | an object in this document |
| `"@2f5kznwj47ta#25b9ee0zbgj0 Player"` | an object in another document |
| `"#096q14dr9gpq/2penecfseczp Glow"` | an object inside a prefab instance |

Grammar: `@asset[#id[/id]][:part][ hint]` or `#id[/id][ hint]`; everything after the first space is the
hint. Part names use `A-Z a-z 0-9 _ . / -`; importers replace other characters. A string is a reference only
if the whole of it parses as one.

A hint is refreshed only when its file is saved for another reason. Renaming a texture therefore changes
two files in git (the image and its sidecar), not every scene that shows it.

## 3. The file format

Every project file is `spfx = "<type> <format>"`, `id`, root fields, then one block per object.

```toml
spfx = "scene 1"
id = "2f5kznwj47ta"
environment.ambient = "#303648"

[entity.25b9ee0zbgj0] # Player
name = "Player"
transform.position = [-6.0, 1.0, 0.0]
sprite.texture = "@7e6szaeavsnt art/hero.png"
rigid_body_2d = {}
# Slightly floaty on purpose, see the playtest notes.
script.player.source = "@5th82f7ag3bc scripts/player.luau"
script.player.jump_height = 2.25
```

**Rules**

1. An object header is `[type.ID]`, so no two headers are alike. The types a document may hold (`entity`,
   `row`, `do`, `action`, `animation`...) come from the schema.
2. `parent = "<id>"` places an object in the tree; no line means top level. Sibling order is block order.
   The writer emits depth first, so a subtree stays together and reparenting changes one line and moves
   that subtree's blocks.
3. Anything with identity (a sheet row, an animation, an input action) is an object. An array holds only
   plain values and is set as a whole. There are no `[[arrays of tables]]`.
4. Reserved keys: `name`, `parent`, `prefab`, `inside`, `removed`, and `spfx`, `id` in the head.
   A scene's entity may also say `active = false`: it and everything below it is switched off, so it is not
   drawn and its scripts do not run. The key is a bool, true when left out, and written only when false. Below
   a switched-off entity a child keeps its own value. Anything that is not a bool is reported and counts as
   true.
5. The comment after a header is the object's name (for a sheet row, its `on` or `op`) and belongs to the
   engine: it makes a diff or a conflict readable. People's comments go on their own lines.
6. Data too big for one value (tile maps) is split into child objects, because one array holds at most
   16,384 items (tomlc17).

A Luau or Slang file is a document too, with the single field `text`, so editing it, rewriting it after a
rename and undoing that are ordinary edits.

Every project file is valid TOML, but not every TOML is a project file. A hand-written head may use group
tables (`[window]`); after the first object block only object headers are allowed.

**Preservation.** For each entry the reader keeps four byte slices: the blank and comment lines above it,
the key and `=`, the value, and the rest of the line. The writer joins them. A changed field replaces only
its value slice; a new field is a new line placed by schema order; a removed one takes its comments with it
(and undo brings them back). Comments are part of an edit, so a merge or an outside change keeps them.
Loading and writing gives identical bytes for any file whose blocks are in tree order; a file out of order
keeps every block's bytes and is only reordered. CRLF files stay CRLF.

**Canonical text** (new lines, changed values, `spfx fmt`): UTF-8 without BOM, `key = value`, a blank line
before each header; `name`, `parent`, `prefab`, then schema order; floats as the shortest text that reads
back to the same 32-bit value, always with `.0` or an exponent; no `nan` or `inf`; `-0.0` as `0.0`; colors
`"#rrggbb"` or `"#rrggbbaa"`; arrays on one line up to 110 columns, else one item per line.

**Reading.** A small scanner of our own finds headers, keys and where each value ends (it tracks strings,
brackets, braces and comments). tomlc17 then parses **each block on its own**. Parsing whole files would
stop a scene at 16,384 objects, tomlc17's limit on keys in one table, and one typo would hide every other
object. tomlc17 does not check UTF-8 unless a global option is set, which we never touch, so we check it.

### Field keys, components, scripts

A field key is the dotted TOML key as written (`transform.position`, `script.player.speed`). It is the unit
of editing, merging, overriding and authorship. `transform.position.x` is command-line sugar that sets the
whole vector.

A component is present while any key starts with its name. When all its fields are at their defaults it is
the line `rigid_body_2d = {}`. The store keeps exactly one of the two forms.

Scripts and sheets are components with a slot: `script.<slot>.source` plus the declared fields. The slot is
chosen when attached (the file's name), survives renaming the file, and lets one entity carry several.
`source` is reserved among script fields. Script fields equal to their default are not written, so changing
a default in code changes every entity that didn't override it.

## 4. Prefabs

A prefab is a document with one root object. An instance is any object with `prefab =`.

* The instance's own fields override the prefab's root.
* Deeper objects are overridden by fields **on the instance**: `inside.<id>.point_light.range = 4.0`, through
  nested prefabs `inside.<id>.<id>.<key>`. The writer adds `# Glow` so a person can tell which.
* A removed child is `inside.<id>.removed = true`; a removed component is `<component>.removed = true`.
* An added child is an ordinary block with `parent = "<instance>/<child>"`.

So overrides need no machinery of their own: undo, merge and diff see ordinary fields, two people
overriding one child merge field by field, "revert" unsets, and "apply to prefab" moves fields in one step
across two documents. A prefab whose root is an instance is a variant. Nesting is limited to 6 and a cycle
is refused with its chain. An override whose target is gone is kept, reported and applies again if the
target returns.

## 5. Edits, steps and history

| Edit | Applies while |
|---|---|
| set (field) | the object exists, the value equals `before`, and the key's component still exists if it did |
| insert (object) | the ID is unused and the parent exists |
| remove (object) | the object equals `block` apart from spacing and comments, and has no children |
| move (object) | it is still under `from.parent` and the move makes no cycle |

An edit whose result already holds counts as applied. The previous-sibling anchor is advisory: if it is
gone the object goes last. Removing a subtree is a list of removes, leaves first.

**What is reported done reads back.** A field's line always stands where it reads as that field: below the
deepest `[group]` that holds its key, or before any. A new group line goes where it takes no line into it, a
group line only goes once nothing stands below it, and a `light = {}` line that makes way for a field hands
it its comments. An object whose `parent` line names an object that has just come moves below it, and undo
moves it back. At the end of a step every object written to is read again from its own lines; if that does
not give the same fields, the step is rolled back and reported. Reload checks the whole document this way and
otherwise keeps what it had, with the unsaved work.

A **step** is a named list of edits: the unit of undo, journal and history. An edit made outside
`spfx_begin` is its own step; nested begins join the outer one. Within a step the first "before" of a field
is kept, so a drag of a thousand moves is one undo; `spfx_cancel` (Escape) restores it. Steps with the same
merge key under 500 ms apart join (nudging, scrolling a number). Listeners see every edit as it happens;
history and journal see the step at commit.

**Undo across documents.** There is one history, and each step records the documents it touched. Undo takes
the newest step touching the focused document and reverts it in every document it touched, all or nothing,
so two files never half-agree. If a later change altered the same thing, undo says so ("Player's position
was changed on disk after this"), drops that step, and the next press continues with the one before; a
stale step never blocks the history. Redo mirrors it, and a new step discards redo steps that share a
document with it. Changes read from disk are never on the undo stack: Ctrl+Z must not revert a `git pull`.
History is capped at 64 MiB, and long values are stored as their changed middle only.

**Making a document is part of the open step.** Cancel and undo take the new document away, redo brings it
back with the same ID. Undo never deletes a file: once the document was saved, or if it no longer reads as it
was made, the step is stale. So is a redo whose path another document has taken meanwhile.

## 6. Diffs, merges, conflicts

Moving the player and raising the jump:

```diff
 [entity.25b9ee0zbgj0] # Player
 name = "Player"
-transform.position = [-6.0, 1.0, 0.0]
+transform.position = [-4.0, 1.0, 0.0]
 sprite.texture = "@7e6szaeavsnt art/hero.png"
@@ -41,3 +41,3 @@ [entity.25b9ee0zbgj0] # Player
-script.player.jump_height = 2.25
+script.player.jump_height = 3.0
```

`spfx git.setup` (asks first: it edits git's configuration) registers `spfx merge` as the merge driver and
sets the hunk-header pattern that names the object. `spfx new` writes `.gitattributes`.

The merge is `diff(base, theirs)` applied to ours with the rule of section 5, so it has no logic of its own:

| Case | Result |
|---|---|
| different objects, or different fields of one object | both |
| both add objects at the same place | both, ours first |
| the same field, the same value | that value |
| the same field, different values | conflict on that line |
| one removes what the other changed or added to | conflict around the block |
| moves that would make a cycle | conflict on the `parent` line |
| comments | merged with their lines; ours wins if both rewrote one |
| unknown fields and types | merged like any other |

```
[entity.25b9ee0zbgj0] # Player
name = "Player"
<<<<<<< ours
transform.position = [-4.0, 1.0, 0.0]
=======
transform.position = [-5.0, 1.0, 0.0]
>>>>>>> theirs
```

A file with markers opens read-only. `spfx resolve` (and the editor) splits it into its two whole sides,
diffs them and asks per difference, so it needs neither git nor the base, and works on markers from a plain
text merge too. Without the driver (a web merge, a fresh clone) git merges the text; because headers are
unique, separate objects usually merge cleanly. Git may still pull lines common to two new blocks out of a
conflict, so resolving with the tool is safer than "accept both" (general git behaviour, `UNVERIFIED`).

## 7. Invalid, newer and hostile files

Nothing is ever lost by opening a file: what cannot be understood is kept or left untouched.

| Input | Behaviour | Written? |
|---|---|---|
| syntax error | that block is reported with file and line; the others load; read-only until fixed | never |
| error appearing while open | the last good version stays in the editor and the game | save waits |
| merge markers | read-only, offers resolve | never |
| a `.toml` without our `spfx =` line | another program's: nobody looks into it, and it is reported only if something refers to it | never |
| newer format number | read-only | never |
| unknown type, component or field | kept, shown greyed, editable around | byte for byte |
| wrong value type or range | the default is used, the line kept, a diagnostic | as written |
| repeated or missing object ID | that block gets an ID derived from the document's, so a reload shows no change; with a notice | on next save |
| missing parent or a cycle | shown at top level, lines kept, a diagnostic | as written |
| reference to nothing | kept, resolves to none, listed by check with a fix | as written |
| over a limit (section 15) | refused with the limit named | never |

A damaged file is reported once for each content it has, with its first mistake, by whoever reads it first: the
scan when the head is damaged, else whatever uses the file. It keeps its ID where that can still be read or was
known, so asking for it fails with a reason that has been given and never says "missing". Mending it is enough
for everything that waited to carry on.

A schema rename is declared with `was = [...]`: the old key is read as the new one and rewritten only when
that line changes. A format number rises only when an older engine could not keep the meaning. A changed
engine default is handled by the upgrade step, which writes the old value where it was relied on.

## 8. Project folder and assets

```
project.toml   scenes/  prefabs/  sheets/  materials/  art/  models/  scripts/
.gitattributes  .gitignore  .spfx/backup/
```

Folders are a suggestion; the `spfx =` line, not the path, decides what a file is.

| Source | Where its ID lives |
|---|---|
| project documents | the `id =` line |
| Luau, Slang | `-- spfx:id <id>` (`//` in Slang) in the first comment block |
| images, models, sound, fonts | a sidecar `name.ext.meta.toml`: ID, size, content hash, import settings |

The sidecar's `size` is the file's size in bytes and `hash` the first 32 hex digits of its SHA-256; both are
written with every save of the sidecar and are never settings. In `project.toml`, `start_scene` names the
scene a game starts with, and `export.always = ["@id path", ...]` the assets an export carries although
nothing refers to them.

A file without a written ID has one derived from the project ID and its path. That ID is the one written
(sidecar or comment line) when the file is imported or first referenced, never because someone looked at it,
so two people importing the same file agree. While the project is open the file keeps it through renames, so an
unsaved reference to it holds. After that nothing refers to it, and it follows from the new path. If that ID is
in use, because the file it was derived for was renamed and this one took its place, another is derived.

| Outside the editor | Result |
|---|---|
| document or script renamed, or moved with its folder | the ID is inside: nothing to do |
| binary moved with its sidecar | the same |
| binary moved without its sidecar, unchanged | paired by size and hash; the sidecar follows |
| moved and changed without its sidecar | "missing art/hero.png", likely files listed, one-click relink |
| file copied (two files, one ID) | kept by the path the index knew, else the one hints name, else the shorter name; the other gets a new one |
| renamed only in letter case | the same file; its sidecar may keep the old spelling where the system finds it under both |
| sidecar or ID line lost or never committed | references that hint at this path and agree on one ID restore it |

The last row covers the common "forgot to commit the meta file" mistake. Repairs are made in memory and
written by the next save: a copy's new ID is only written then, and if the original disappears first (a move
done as copy and delete) the copy takes the old ID instead, unless something unsaved refers to the new one.
A sidecar that follows its file is written beside it and the old one is removed. Each repair is announced
when it is found. Until a copy is saved the check counts it as an error, since other people's checkouts would
still see two files with one ID. In a project opened for reading only, a copy is no asset and says so.

**File operations are edits too.** The store has one built-in document, `SPFX_DOC_FILES`, with an object per
asset and its `path`. Move, delete and import are set, remove and insert on it, so they are undoable and
journaled. The commit hook carries them out at once: a move renames the file and sidecar; a delete moves
them to the trash in the user folder. The hook does all of a step's file operations or none, and the step is
journaled first, so an interrupted folder move is finished by recovery. A deleted document stays in memory
(undo brings back its unsaved edits) and is never written. A move also rewrites script and sheet
strings that lead to the old path (relative `require` included) in the same step. C sources are listed, never
edited; C code that must survive renames loads `"@id"`.

The **index** (path, ID, size and hash of every file with a written ID) lives in the user folder under
`index/`. It is only a cache for the guesses above: one that is missing or damaged is replaced without a word,
and a project opened for reading only doesn't write it. Binaries are hashed only when cooked, saved with their
sidecar or being paired.
The scan skips `.spfx`, `.git` and `export`; symlinks are reported and skipped; names that differ only in
letter case are refused.

## 9. Saving and outside changes

Save writes **every unsaved document**, as one unit:

A new document is only made (`scene.new`) where the save will take it: the two ask the same question
(nothing there, letter case aside, also no folder another unsaved document needs; no hidden or export folder;
names short enough). A left-behind settings file is only removed if no file has taken its name meanwhile.

1. A file whose hash differs from what was read is taken in first (below). If it no longer parses, stop and
   say where. If that produced conflicts, copy the disk version to `.spfx/backup/`.
2. Write each text to `<name>.spfx-tmp` beside its target and sync it. A read-only target stops the save
   with a message that names it. The new file takes the old one's permissions (on Windows its access list).
3. Check the hashes again. For two or more files, write and sync a manifest in the user folder (temp,
   target, old hash, new hash). **This is the commit.**
4. Rename each temp over its target (`rename`; `MoveFileExW` with replace), sync folders on POSIX.
5. Remove the manifest and empty the journal.

On open, a leftover manifest is finished: a target with the new hash is done; one with the old hash gets
its temp renamed; one that is neither was changed since, so it is left alone, the temp is kept in backup and
this is reported. A running save holds a lock on its manifest, so another process leaves it alone; stray
temps are deleted after a day. The editor saves on losing focus, before Play and
export, and on quit (a setting turns this off); the library never saves by itself.

**Outside changes.** The new text becomes the document, and the unsaved edits, `diff(last saved, current)`,
are applied to it again. A refused one is a conflict: the unsaved value stays (a removed object you had
edited is put back), shown with the disk value and a "use disk" button. It waits while a step is open. A
text whose own ID can no longer be read is refused like a damaged one. A removed file drops a clean document; one with unsaved edits is kept as missing and is not recreated without
asking. Listeners get the difference as ordinary edits marked as from disk, so editing a scene in vim updates
the running game, per field. `revert` throws unsaved edits away as
an ordinary, undoable step.

## 10. Journal and recovery

**Built so far:** closing. With `keep_unsaved`, `spfx_project_close` writes each unsaved document, with the text its
edits were made to, into one list in the user folder (`tools/project/draft*.c`). The next open puts them back, still
unsaved and merged with what changed on disk meanwhile as in section 9, but without undo history. A program that is
killed still loses what wasn't saved. The journal below closes that gap in Phase 5 and then replaces the list.

**No list is passed over or removed unless** a list of this folder names it as dealt with, it belongs to another
folder that is there, or it is dealt with now: its edits put back, or copied to `.spfx/backup` with a message, and what
it has to say said.

**One window has the claim.** It holds a file lock in the user folder, named after the project ID and the numbers of
the project's folder and of its disk. So it stays the same when the folder is renamed, and copies at the tops of two
disks, which usually have one folder number, don't block each other. The system drops it if the program dies. Only this
window reads and writes the folder's lists. Two windows can each have a claim if the ID or the disk's number changes
while the project is open, and on two computers that share the user folder, because each gives a network disk its own
number. By the rule above nothing is lost then: of two lists with one turn the newer one counts, and the other is copied
with a message.

* The claim is tried at the open, about once a second while the project is open, and at the close. It counts only if
  every list that may be this folder's could be read, and the folder it was written for looked at.
* With it the window takes over what is kept. If a document was edited here meanwhile, saved or not, the kept item is
  the older version and is copied to `.spfx/backup`, unless it was made from just the text that was saved here and the
  file had not said the same before. Otherwise it is put back.
* A window without the claim says so once and doesn't show the other's unsaved edits. It is a warning, so that every
  arrangement of the editor shows it, and the editor takes it back when the window gets the claim
  (`spfx_project_keeps_unsaved`). What is unsaved there goes to `.spfx/backup` if it can't have the claim at its close
  either, or, if it can't be copied, into a list *apart*, which the next claim reads after the main one.
* A window whose folder has left its place can copy nothing into it, so all it has goes into a list apart, and nothing
  is said, because nothing is lost. It gets no claim before the folder is back, because nothing could be put back, except
  at its close, when all goes into a list anyway. If another disk is at that place it gets none then either, because it
  can't tell whose the lists are that were written there since.

**Each list says everything.** It is a new file with a turn one higher in its name than any list with this folder
number, whoever's that is, and with a number of its own. It names every list that was dealt with, and only then this
folder's older ones are removed. So one that can't be removed does no harm. When nothing is unsaved, all of the
folder's go; if any list must still be named, one without edits does it, and if that can't be written, a message names
the file. Names of lists that are gone are dropped at the next claim. Before a save the present state is written, so
that a crash can't bring back older edits. If the save is refused for some files, it is written again before the new
versions that wait beside them go, also if there was no list, since a crash right then would lose them. What a crash
leaves of a file being written goes after a day.

Nothing in the list goes missing without a word:

| What is in the way | What happens |
|---|---|
| the file is gone | the document is there with its edits, which are merged if the file comes back |
| a picture whose settings were edited is gone, another document has the file's place, or the file can't be read right now | the edits wait in the list, which is said once, and come back as soon as the file does. If the document was edited here first, they are the older version |
| the file is damaged, or a new document's place is taken | a copy goes to `.spfx/backup`, with a message; if that can't be written, the edits stay in the list and every open tries again |
| an older version can't be copied | it stays in the list, marked so that it is never put into a document |
| a kept edit and a saved file changed the same thing | the edit is shown, which every open says until it is saved, and the save copies the file's version |
| a list is damaged | it is copied to `.spfx/backup`, or else stays |
| the project's folder was renamed or its disk is gone while the project is open | the list is written all the same, but nothing into the folder or another one in its place |
| the user folder can't be written | copies go to `.spfx/backup` |

What is said while closing comes too late to be read, so the list holds it as well and the next claim says it. If it
comes from another folder's list, it names that folder, because copies it speaks of are there. If the user folder can't
be written, or the claim can't be had for another reason than a second window, an empty file in the
project, `.spfx/unkept-<folder number>`, makes the next open say in fixed words that something could not be kept. It holds no text, because whoever made the project could have written it,
and the number keeps one from a download quiet.

**Whose list it is.** It is named `<project ID>-<folder number>-<turn>-<own number>.draft`. One apart has the turn 0
and ends in `.apart`. All with this project's ID or this folder's number are looked at in one round. The top folders of
two disks usually have the same folder number, so the path that stands in the list decides (`draft_find.c`):

| Folder number and ID | What is at that path | The list |
|---|---|---|
| both this folder's | this folder; or nothing, on this disk | is this folder's, which may have been renamed |
| both this folder's | a folder with another number on this disk, whose `project.toml` has this project's ID | is borrowed: that folder may be the project, replaced by a copy, and this one another copy that got the free number. It stays this folder's if the path is the one where this window opened the project: then the folder was replaced under it |
| both this folder's | any other folder with another number on this disk | is this folder's, which was renamed before that one took its place |
| both this folder's | nothing, and the disk above isn't this one; or a folder with another number on another disk | is borrowed: the disk may have another name now, or be away |
| both this folder's | on another disk, a folder with the same number | goes by the `project.toml` there, see below |
| only the number is this folder's | this folder | is this folder's, whose ID has changed |
| only the ID is this project's | this folder | is borrowed: this folder took the place of that one |
| only one of both | nothing | is borrowed |
| only one of both | another folder | goes by the `project.toml` there |
| any | something that can't be looked at right now | can't be told |

| The `project.toml` in that other folder | The list |
|---|---|
| has the ID in the list's name | is that folder's, and left to it without a word |
| isn't there, or has another ID | is borrowed: the project was moved out of it, or another disk is there now |
| is damaged or can't be read | is that folder's if the folder has the number in the list's name. Otherwise it can't be told |

If only the number fits, one of the list's documents must be here too. Otherwise the list is another project's: it
never counts and is never removed, but its turn and what it names still do. If it was written for the folder that is
open, a message says that edits of another project lie there. If a list can't be told and both fit, there is no claim
yet. If only one fits, a message names the file, and it stays.

Of this folder's own lists that nothing names, the one with the highest turn is put back, of two with one turn the newer
one, and what lies apart after it. Borrowed edits are put back, with a message that names their folder, if this folder
has none of its own that come first. Of several folders it is the one that has the newest list with edits. All others are
the older versions, which are copied with a message. A borrowed list is never changed or removed, because its folder may
come back; this folder then keeps a list that names it, even one without edits.

| This folder's own lists that nothing names | Borrowed edits |
|---|---|
| a main one with edits | are only copied |
| a main one without edits or a damaged one | are put back |
| only one apart, newer than they are | are only copied |
| only one apart, older than they are | are put back, and after them what lies apart |

What is said of a borrowed list, or of the folder that had dealt with one, is said once an item of the list was put back
or copied. If the file says the same already, there is nothing to say.

**What a name means** depends on whose list it stands in:

| The name stands in | This folder's own list | Any other list |
|---|---|---|
| one written for this folder | is dealt with | is dealt with |
| one of another folder that was at this path before | is only copied, with a message | is dealt with |
| one of the same folder as the named list | (the first row) | is dealt with |
| one of any other folder that is away | is put back, with a message that names that folder | is only copied, with a message |
| one of a folder that is there | is put back as if nothing named it | as if nothing named it |

In the fourth row there is one more case: if that folder's edits are put back here, this folder's own list that they
were made on top of is only copied, with a message.

The second row is for a folder that replaced another one and got back the number of the first, as is usual on Linux. The
fourth is for a project that was on a stick for a while, or on a disk that had another name. The stick may as well have
held a copy, so nothing is passed over without a word: edits of other folders with which it had dealt are copied. This
folder's own come back even if they were saved over or taken back there, and the message says that they had been dealt
with.

When a list of this folder goes, the next one takes over all the names in it, also of lists that aren't looked at under
the project's present ID. So they still count if the project gets its earlier ID again.

Limits:

* On a file system that numbers its folders anew at each mount, one small list stays for each mount. If the disk gets
  another number each time, so does an empty lock file for each crash under another number.
* A renamed folder whose old place a copy of the project took borrows its own edits, so a message names the old folder,
  and that list stays.
* Borrowed edits that wait for their file come back without the message that names their folder.
* If the project's folder is replaced for good under two open windows and the first one closes, the second still says that
  another window looks after its unsaved changes. They are kept all the same, and come back at the next open.
* A list with only one of ID and number that can't be read or judged is named in a message at every open and left alone.
* A list with this folder's number, but another ID and none of this project's documents, is taken for another
  project's, because the top folders of all disks have the same number. If it holds edits and was written at this path,
  every open says so until the file is deleted. Otherwise it is passed over without a word.
* Two copies of a project on two disks that are mounted at one path in turn, with the same folder number, can't be told
  apart. Each takes the other's lists for its own.
* If a save is refused in a window without the claim, or the list can't be written then, what is unsaved in it is nowhere
  else until it closes, so a crash right then loses it.
* A folder that gets another number and another ID at once is not known again.
* All projects without an ID have the same one here. So such a project borrows only lists with its folder's number and
  those that were written at this same path, and names the others in a message. Another project without an ID that takes
  its place therefore gets the first one's edits, with a message.
* If a folder at the same path gets back the number of one that was there earlier, edits of that one which were dealt
  with in between are copied and named in a message once more, also if they had been taken back.
* A list names at most 1,024 others. More are dealt with again.
* If neither the user folder nor the project's folder can be written, unsaved edits are lost at the close, which says so.

**The journal (planned)** lies in the user folder, never in the project (a downloaded project must not be able to
plant one), named by project ID and a hash of the root path. A journal whose root folder no longer exists is offered to
a project with the same ID, naming the old path. One process holds it under an OS file lock. A second process runs
without it: `spfx` commands still edit (their saves are outside changes to the first) and a second editor
window stays read-only.

```
header  "SPFXJRN1", u32 format, u64 project ID
record  "JREC", u32 length, u8 kind, payload, 8 bytes of SHA-256 over length..payload
kinds   base  document ID, path, file text     (before a document's first step since the journal was empty)
        step  label, edits                     (undo and redo are steps)
        play  pending hand edits made during Play
```

Each record goes out in one `write`/`WriteFile` with no user-space buffer, and is synced within a second and
before each save. SDL's streams can't do this: they buffer, and `SDL_FlushIO` forces a full disk sync every
time (read in the pinned source).

| What happens | Survives | Lost |
|---|---|---|
| process killed at any instant | every committed step | the drag or typing still open |
| power cut or system crash | saved files whole; journal up to the last sync | under about 1 s of steps |
| killed during a journal write | all earlier records; the torn one is ignored | that step |
| killed during a save | all old files, or all new after the next open | nothing |

**Recovery** loads each base, replays the steps (which restores undo history), then takes in the current
file exactly as in section 9. It works even after a `git checkout` in between. The user is asked; "no", like
quitting without saving, sets the journal aside for 30 days.

## 11. Import, cook, hot reload

**Importers** turn a source into blobs and are registered by whoever owns the format: images (wuffs: PNG,
JPEG), glTF (cgltf), scripts and sheets (script module), shaders and materials (graphics), scenes and
prefabs (here: expand prefabs, fill a scratch world by reflection, let the world module cook it). File
importers are pure functions of the bytes they read through `spfx_import`, and run on workers; document
importers run on the owning thread. With no workers, imports run one per update.

* Smart import only *proposes* (grid, numbered frames to animation, glTF to prefab) and writes the proposal
  as ordinary, undoable settings. Cooking never guesses.
* glTF and image input is hostile: cgltf gets our own file callback so a URI cannot leave the project, its
  result is validated, and sizes are capped.
* **Cache key:** SHA-256 (`tools/sha256.c`) of importer and version, source hash, settings, target and
  layout versions. It names the list of questions the importer asked last time: files read, paths looked up,
  its own path or ID. That key with today's answers names the entry holding the blobs and warnings, so going
  back to an earlier state, or a copy of a file, finds its result again. Every file carries the hash of its
  content, which is checked before use. Failures are not kept. Written by temp and rename, safe to delete,
  oldest dropped past 4 GiB.
* The cache is in the **user folder**: a project must never be able to hand us compiled bytecode.

**Blob** (`blob.h`): 32-byte header (magic, version, type, asset ID, layout hash, payload size, dependency
count), dependency IDs, padding to 16, payload of offsets. **Pack:** header, entries sorted by ID, a sorted
path table for code that loads by name, blobs. The runtime gets both through `spfx_asset_source`: `get`,
`find`, `changed`. A plain C program passes `spfx_project_source()` and has hot reload; an exported game
passes the pack's source and behaves the same.

Only a model's cook tells which parts it has, and `get` is asked by ID alone. Scenes that are cooked or linked
say whose part each reference means. For any other ID the project's source cooks every file that can have
parts and answers PENDING until that is done; only then is the ID unknown. A part of a damaged model fails
with the model, whose one report says why.

**Watching** uses FSEvents, inotify or ReadDirectoryChangesW (SDL has no watcher or file lock). Events are
only hints: after 30 ms of quiet the named files are stat'ed and hashed, our own writes are recognised by
hash, and everything is rescanned on window focus and when the system reports dropped events. A failed
cook or compile keeps the previous blob running and shows the error. A watcher that loses its root or a folder
tries again every two seconds and asks for a rescan once it is back.

## 12. Live link and Play

`spfx_project_link` fills a world and then follows the store's edits: set writes the component field by
reflection, insert spawns, remove despawns, move reparents, an unset writes the default. A prefab edit
reaches every instance that doesn't override that field. Previews, undo and outside changes all arrive the
same way. A separate play process (projects with C modules) receives journal records over a pipe (the text of
each unsaved document, then each step) and applies them with the same code; there is no second protocol.

If the scene's file goes, the world stays as it is; once the file is back the scene is filled in afresh and
followed again. Linking a world to the scene it already shows starts that scene over instead of adding it a
second time. What the game spawned itself stays in both cases.

**Play** runs a second world cooked from the current documents, unsaved edits included. Documents don't
change. A hand edit in the inspector goes to the playing world and is remembered as pending (and journaled).
At Stop a list shows the pending edits, ticked, and what the game changed on the selected objects, unticked,
each with its last writer. "Keep" is one `spfx_apply`: an ordinary undoable step, which writes `inside.`
overrides when the entity came from a prefab.

## 13. Uses, clipboard, check, upgrade

* **Find every use** reads a reverse index of references and `inside.` keys (unknown fields included), kept
  per changed document; unsaved documents override the files. Script and C strings equal to a path are
  listed as inexact. Computed paths cannot be found, and the docs say so.
* **Copy** is `spfx = "clip 1"` text, so it pastes into a chat, a bug report or
  another project. Paste gives new IDs, remaps references among the copies, matches unknown assets by hint
  and reports the rest. A value the engine can't use is copied as it stands (`spfx_doc_copy_value`), so that
  a copy never loses what its original still has.
* **Check** reports damaged files, missing references, repeated IDs, orphaned overrides and cycles, each
  with the file, object, line and a fix, and warns about settings of the project and its input actions that nothing reads. Export
  refuses while it finds errors. A named command doesn't repeat what was said since the one before it, such as while the project was opened. What a
  check read and parsed of a file is kept until the file or its unsaved document changes, so a second check
  costs one walk of the folder.
* **Upgrade** lists what changes, copies those files to `.spfx/backup/<date>/`, converts in memory and
  saves them as one unit. Damaged and newer files are skipped and listed. Until then an older project opens
  read-only. Each format step is a function with a fixture kept forever.

## 14. Commands and the command line

A command is one `spfx_command`: name, title, summary, shortcut, typed parameters with help, flags,
`enabled`, `run`, and an **example**. The palette, menus, shortcuts, `spfx <name>`, `spfx help --markdown`
and tests are all read from that table; project C modules add rows at run time. The test runs each example
on a fixture project, undoes it and requires identical bytes, redoes it and compares again. A command
cannot forget undo, because the only way to change a project is the four edits.

A missing document or object argument is taken from the editor's focus or selection, so the same command
serves a button and a script.

| Group | Commands |
|---|---|
| project | `new` `check` `fmt` `id` `licenses` `revert` `upgrade` `recover` |
| assets | `import` `move` `delete` `relink` `uses` |
| editing | `set` `unset` `entity.add` `entity.remove` `entity.move` `component.add` `component.remove` `copy` `paste` `undo` `redo` |
| prefabs | `prefab.create` `prefab.apply` `prefab.revert` |
| build | `cook` `pack` `export` |
| git | `merge` `resolve` `git.setup` |
| batch | `run FILE`: one command per line, all in one step |

```
spfx set scenes/level1.scene.toml Lights/Torch transform.position "[4.0, 2.0, 0.5]"
```

`spfx id` prints fresh IDs for hand-written levels. Command-line runs have no undo of their own; git does.

`export` refuses on Windows, which cannot mark the app's program as one;
a zip that records the mark comes with the phase that exports for all systems.

## 15. Trust and limits

* Every path from a file is project-relative: no `..`, drive or absolute paths, no control characters, no
  Windows reserved names. No read or write passes through a symlink below the root.
* Opening a project runs nothing from it. C modules need trust stored in user settings, asked again when the
  module list changes. Git is never run by the engine on its own.
* Journal, cache, index and trash are in the user folder.
* Limits: TOML file 64 MiB; block 1 MiB; 1,024 fields per object or inline table (the parser compares every
  pair); 16,384 items per array, bracket nesting 30, 10 parts per key (tomlc17); prefab depth 6; image side
  16,384 px; source asset 1 GiB; decoded pictures and baked meshes of one model 1 GiB together.

## 16. Failure cases

| Case | Handling |
|---|---|
| 50,000 entities in one scene | loads (blocks parsed singly); load time is a target to measure |
| disk full, read-only folder | temps removed, originals intact, documents stay unsaved and say why |
| journal cannot be written | the step is rolled back with a message; the user may continue without one |
| program writes a file between the last hash check and the rename | overwritten: the one known gap |
| file seen half written | does not parse or lacks its head: last good version stays, read again |
| Windows refuses a rename while a file is open | retried, then reported; the document stays unsaved. In a save of several files a program without `keep_unsaved` leaves the new version beside the file, and the next open or save puts it in place. With it no version of an unsaved edit waits, because the edit is kept anyway and may be taken back; a file that only gets its ID written still leaves its version there |
| cloud-synced or network folder | handled as outside changes; atomic rename not guaranteed there |
| beginner copies a block in a text editor | the copy gets an ID, with a notice |
| beginner renames art in Finder | paired by hash; references unchanged |
| hostile project | sections 7 and 15; every parser is fuzzed |
| web | only `blob.h` ships; `get` may answer PENDING; no text is parsed |
| a year later | unknown data survives, renames use `was`, upgrades back up first |

## 17. Performance targets (none measured)

| Operation | Target |
|---|---|
| load a 10,000-entity scene (about 1.5 MB) | 50 ms |
| write it | 15 ms |
| take in one outside change to it | 30 ms |
| one `set` reaching the live world | 0.1 ms |
| open a 5,000-file project with a warm index | 100 ms |
| script file saved to running | 100 ms (30 ms settle, then compile and swap) |
| documents in memory, 10,000 entities | about 15 MB |

Opening parses only the start scene and what it reaches; the rest is indexed afterwards. A shipped game
carries only the blob and pack reader.

## 18. Against Godot and Unity

From general knowledge of both, `UNVERIFIED` here.

| What people feel | Godot | Unity | Here |
|---|---|---|---|
| reading a diff | resource ids, load counts, node paths | numeric file ids, every default | names in headers, only changed lines |
| merging | text only | a merge tool to set up | object and field merge, plain git works too |
| broken references | `.uid`/`.import` left behind | a lost `.meta` breaks everything | ID inside text files; hash and hint repair |
| crash | unsaved work gone | unsaved work gone | every committed step returns |
| changes made in Play | lost | lost | chosen ones kept |
| undo | per scene plus global, gaps | gaps for asset operations | one history; all edits, file moves included |
| editing outside | reload-or-overwrite dialog | reimport pause | merged per field into the running game |

## 19. What other modules provide

| Module | Needed |
|---|---|
| base | exists: `spfx_id`, allocator, diagnostics, background jobs. Wanted: an optional command in `spfx_diag` that applies the fix |
| schema | per type and field: kind, default, order, range, `was`; object types per document type; the `spfx_doc_schema` table; project and script types added at run time |
| world | spawn with a given stable ID, parent and order; set and read a field by reflection with its last writer; add and remove components; cook a world |
| assets | owns `blob.h` and the pack reader; replaces an asset while running |
| script | importers for Luau and sheets; declared fields as a schema type; where scripts spell paths (a shim over Luau's parser) |
| graphics | importers for shaders and materials |
| editor | conflict, recovery, Keep from Play and trust dialogs |

The sheet file layout is fixed here (`row`, `if`, `do`, `variable` blocks, order by block, sub-rows by
`parent`); what the words mean belongs to the script module.

## 20. Tests

* **Format:** golden files; load then write is identical for hand-formatted input; a fuzz target checks the
  scanner and tomlc17 agree on keys and values for every file both accept.
* **Edits:** random edits, then undo all, gives identical bytes; redo too; write, load, compare trees. Over
  random files with groups and dotted keys, everything that edits, diffs, merges, undo and redo report done
  reads back as the same tree (`SPFX_TEST_SEEDS` runs more seeds).
* **Rule:** one test per cell of the tables in sections 5 and 6; `diff(a, b)` applied to `a` equals `b`.
* **Crash:** a file layer that fails or stops after every operation and cuts every write; recovery matches
  section 10. Also `kill -9` of a real process in a loop.
* **Invalid and newer:** one fixture per row of section 7, checking the diagnostic and that bytes are intact.
* **Assets:** each outside-move row on a real temporary folder.
* **Commands:** every example, as in section 14.
* **Live:** a world updated edit by edit equals one cooked from the final documents.
* **Cook:** the same input gives the same bytes; pack and project source give identical blobs.
* **Hostile:** fuzz the loader, references, journal replay, step decoding, clipboard, merge, glTF, images.

## 21. Unverified and open

* Parse, load, sync and watch speeds; whether blob bytes match across platforms.
* inotify and ReadDirectoryChangesW details; non-NFC file names moving between macOS and Linux.
* Git's handling of common lines in conflicts; the Godot and Unity comparison.
* The schema, world, script and graphics interfaces are assumed, not yet written.
* The project format and the merge driver (it changes git's configuration) need the owner's approval.
