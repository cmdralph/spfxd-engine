// The names every entity has hide components and functions of the same name. The checker keeps its own list
// of them; if the two differed, code the editor accepts would mean something else in the game. It lies here
// because only this program links the checker anyway.
#include "script_run/rig.h"

#include "script/shim.h"

TEST(members_are_those_the_checker_knows) {
  rig r;
  rig_open(&r);
  int listed = 0, bound = 0;
  for (const char *const *name = sct_entity_members(); *name; name++, listed++)
    if (!scr_is_member(scr_atom(r.scripts, *name, strlen(*name))))
      test_fail(__FILE__, __LINE__, "the checker has `entity.%s`, the runtime has not", *name);
  for (int atom = 0; atom < r.scripts->atoms.count; atom++) bound += scr_is_member(atom);
  CHECK_INT(bound, listed);
  rig_close(&r);
}
