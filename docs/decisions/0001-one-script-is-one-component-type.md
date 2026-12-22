# A script is a component type

**Decision.** Each script file becomes its own component type, named after the script's permanent ID. Its
declared fields are that component's fields. A file may be attached to an entity once.

**Why.** The inspector, saved scenes, undo, "What changed this?" and hot reload then work for scripts with no
code of their own. Renaming a file loses nothing.

**Instead of.** One generic `script` component holding a table of values. Every tool would need a second path for
those values, and a renamed field would silently lose data.

**Cost.** The same script twice on one entity is refused with a message. Two entities, or a child entity, do it.
