// Events: order, waves, the queue's limit, and what handlers may do while they are being called.
#include "test.h"
#include "world/wld_internal.h"

#include <spfx/reflect.h>
#include <stdlib.h>

#define HIT  ((spfx_event_type)300)
#define PING ((spfx_event_type)301)

typedef struct hit {
  spfx_entity entity;
  int32_t amount; // The size is not a multiple of eight without the padding after this.
} hit;

static const spfx_field_info hit_fields[] = {
    {.name = "entity", .kind = SPFX_KIND_ENTITY, .size = sizeof(spfx_entity)},
    {.name = "amount", .kind = SPFX_KIND_I32, .offset = offsetof(hit, amount), .size = 4},
};
static const spfx_event_info test_events[] = {
    {.id = HIT, .name = "hit", .size = sizeof(hit), .field_count = 2, .fields = hit_fields},
    {.id = PING, .name = "ping", .size = sizeof(hit), .field_count = 2, .fields = hit_fields},
};
static const spfx_schema test_schema = {.events = test_events, .event_count = 2};

typedef struct seen {
  int count;
  char code[64], message[256];
} seen;

static void record(void *user, const spfx_diag *d) {
  seen *s = user;
  s->count++;
  snprintf(s->code, sizeof(s->code), "%s", d->code ? d->code : "");
  snprintf(s->message, sizeof(s->message), "%s", d->message ? d->message : "");
}

static spfx_world *make_with(seen *s, spfx_allocator allocator) {
  spfx_world_desc desc = {.allocator = allocator, .diag = {record, s}};
  spfx_world *w = spfx_world_create(&desc);
  CHECK(spfx_registry_add(spfx_world_registry(w), &test_schema));
  return w;
}

static spfx_world *make(seen *s) {
  return make_with(s, (spfx_allocator){0});
}

static void tick(spfx_world *w) {
  spfx_world_tick_begin(w);
  spfx_world_tick_end(w);
}

static spfx_entity spawn(spfx_world *w) {
  return spfx_spawn(w, NULL);
}

static void send(spfx_world *w, spfx_event_type type, spfx_entity entity, int amount) {
  hit event = {entity, amount};
  spfx_send(w, type, &event);
}

// What each call saw: the listener's number times 100 plus the amount.
typedef struct heard {
  int count;
  int entry[64];
} heard;

typedef struct listener {
  heard *log;
  int number;
} listener;

static void note(spfx_world *w, const void *payload, void *user) {
  (void)w;
  listener *l = user;
  if (l->log->count < 64) l->log->entry[l->log->count++] = l->number * 100 + ((const hit *)payload)->amount;
}

static void count_calls(spfx_world *w, const void *payload, void *user) {
  (void)w;
  (void)payload;
  (*(int *)user)++;
}

TEST(events_arrive_at_the_end_of_the_tick_in_send_and_subscription_order) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity a = spawn(w), b = spawn(w);
  heard log = {0};
  listener l1 = {&log, 1}, l2 = {&log, 2}, l3 = {&log, 3}, l4 = {&log, 4};
  spfx_on(w, HIT, a, note, &l1);
  spfx_on(w, HIT, (spfx_entity){0}, note, &l2);
  spfx_on(w, HIT, b, note, &l3);
  spfx_on(w, HIT, a, note, &l4);

  spfx_world_tick_begin(w);
  send(w, HIT, a, 1);
  send(w, HIT, b, 2);
  send(w, HIT, (spfx_entity){0}, 3); // About nothing in particular.
  CHECK_INT(log.count, 0);
  spfx_world_tick_end(w);

  const int want[] = {101, 201, 401, 202, 302, 203};
  CHECK_INT(log.count, 6);
  for (int i = 0; i < 6; i++) CHECK_INT(log.entry[i], want[i]);
  tick(w);
  CHECK_INT(log.count, 6); // Once only.
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(events_sent_outside_a_tick_wait_and_unheard_ones_are_dropped) {
  seen s = {0};
  spfx_world *w = make(&s);
  int calls = 0;
  send(w, HIT, (spfx_entity){0}, 1); // Nobody is listening yet.
  spfx_on(w, HIT, (spfx_entity){0}, count_calls, &calls);
  tick(w);
  CHECK_INT(calls, 0);

  send(w, HIT, (spfx_entity){0}, 1);
  spfx_world_frame_begin(w, 0);
  send(w, HIT, (spfx_entity){0}, 2);
  spfx_world_frame_sync(w);
  spfx_world_frame_end(w);
  CHECK_INT(calls, 0);
  tick(w);
  CHECK_INT(calls, 2);
  spfx_world_destroy(w);
}

TEST(subscribing_again_gives_the_same_subscription) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w);
  int calls = 0, other = 0;
  spfx_subscription first = spfx_on(w, HIT, e, count_calls, &calls);
  CHECK(first.id != 0);
  CHECK_INT(spfx_on(w, HIT, e, count_calls, &calls).id, first.id);
  CHECK(spfx_on(w, HIT, e, count_calls, &other).id != first.id);
  CHECK(spfx_on(w, PING, e, count_calls, &calls).id != first.id);
  CHECK(spfx_on(w, HIT, (spfx_entity){0}, count_calls, &calls).id != first.id);
  send(w, HIT, e, 1);
  tick(w);
  CHECK_INT(calls, 2); // Once for the entity, once for any.
  CHECK_INT(other, 1);

  spfx_off(w, first);
  spfx_off(w, first); // Ended ones are ignored, as is zero.
  spfx_off(w, (spfx_subscription){0});
  send(w, HIT, e, 1);
  tick(w);
  CHECK_INT(calls, 3);
  CHECK(spfx_on(w, HIT, e, count_calls, &calls).id != first.id);
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(bad_subscriptions_and_events_give_zero_and_are_reported) {
  seen s = {0};
  spfx_world *w = make(&s);
  int calls = 0;
  CHECK_INT(spfx_on(w, HIT, (spfx_entity){0}, NULL, NULL).id, 0);
  CHECK_INT(spfx_on(w, 999, (spfx_entity){0}, count_calls, &calls).id, 0);
  CHECK_STR(s.code, "world.unknown-subscription");
  spfx_entity gone = spawn(w);
  spfx_despawn(w, gone);
  int reports = s.count;
  CHECK_INT(spfx_on(w, HIT, gone, count_calls, &calls).id, 0);
  CHECK(s.count > reports);
  s = (seen){0};
  hit event = {0};
  spfx_send(w, 998, &event);
  CHECK_INT(s.count, 1);
  CHECK_STR(s.code, "world.unknown-event");
  spfx_world_destroy(w);
}

typedef struct meddler {
  heard log;
  listener late, victim, self;
  spfx_subscription victim_subscription, self_subscription;
} meddler;

static void meddle(spfx_world *w, const void *payload, void *user) {
  meddler *m = user;
  if (((const hit *)payload)->amount != 1) return;
  spfx_off(w, m->victim_subscription);
  spfx_on(w, HIT, (spfx_entity){0}, note, &m->late);
  send(w, HIT, (spfx_entity){0}, 2);
}

static void once(spfx_world *w, const void *payload, void *user) {
  meddler *m = user;
  note(w, payload, &m->self);
  spfx_off(w, m->self_subscription);
}

TEST(handlers_may_subscribe_and_unsubscribe_while_events_are_delivered) {
  seen s = {0};
  spfx_world *w = make(&s);
  meddler m = {0};
  m.late = (listener){&m.log, 1};
  m.victim = (listener){&m.log, 2};
  m.self = (listener){&m.log, 3};
  spfx_on(w, HIT, (spfx_entity){0}, meddle, &m);
  m.self_subscription = spfx_on(w, HIT, (spfx_entity){0}, once, &m);
  m.victim_subscription = spfx_on(w, HIT, (spfx_entity){0}, note, &m.victim);
  send(w, HIT, (spfx_entity){0}, 1);
  tick(w);
  // The victim was removed before its turn; the late one hears only what was sent after it subscribed.
  const int want[] = {301, 102};
  CHECK_INT(m.log.count, 2);
  for (int i = 0; i < 2; i++) CHECK_INT(m.log.entry[i], want[i]);
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

static void drop_everything(spfx_world *w, const void *payload, void *user) {
  (void)payload;
  (void)user;
  spfx_off_all(w);
}

TEST(off_all_ends_every_subscription_even_inside_a_handler) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w);
  int calls = 0;
  spfx_on(w, HIT, (spfx_entity){0}, drop_everything, NULL);
  spfx_on(w, HIT, e, count_calls, &calls);
  spfx_on(w, PING, e, count_calls, &calls);
  send(w, HIT, e, 1);
  send(w, PING, e, 1);
  tick(w);
  CHECK_INT(calls, 0);
  spfx_on(w, HIT, e, count_calls, &calls);
  send(w, HIT, e, 1);
  tick(w);
  CHECK_INT(calls, 1);
  spfx_off_all(w);
  send(w, HIT, e, 1);
  tick(w);
  CHECK_INT(calls, 1);
  spfx_world_destroy(w);
}

static void ping_back(spfx_world *w, const void *payload, void *user) {
  (*(int *)user)++;
  send(w, PING, ((const hit *)payload)->entity, 1);
}

TEST(a_ping_that_never_ends_is_cut_after_eight_waves_and_goes_on_next_tick) {
  seen s = {0};
  spfx_world *w = make(&s);
  int calls = 0;
  spfx_on(w, PING, (spfx_entity){0}, ping_back, &calls);
  send(w, PING, (spfx_entity){0}, 1);
  tick(w);
  CHECK_INT(calls, 8);
  CHECK_INT(s.count, 1);
  CHECK_STR(s.code, "world.event-waves");
  CHECK(strstr(s.message, "\"ping\"") != NULL);
  tick(w);
  CHECK_INT(calls, 16);
  spfx_world_destroy(w);
}

TEST(a_full_queue_drops_the_rest_and_reports) {
  seen s = {0};
  spfx_world *w = make(&s);
  int calls = 0;
  spfx_on(w, HIT, (spfx_entity){0}, count_calls, &calls);
  spfx_world_tick_begin(w);
  for (int i = 0; i < 65536; i++) send(w, HIT, (spfx_entity){0}, i);
  CHECK_INT(s.count, 0);
  send(w, HIT, (spfx_entity){0}, 0);
  CHECK_INT(s.count, 1);
  CHECK_STR(s.code, "world.event-queue-full");
  spfx_world_tick_end(w);
  CHECK_INT(calls, 65536);
  send(w, HIT, (spfx_entity){0}, 0); // There is room again.
  tick(w);
  CHECK_INT(calls, 65537);
  spfx_world_destroy(w);
}

static void add_amount(spfx_world *w, const void *payload, void *user) {
  (void)w;
  *(long long *)user += ((const hit *)payload)->amount;
}

TEST(ten_thousand_entity_subscriptions_each_hear_their_own) {
  enum { MANY = 10000 };
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity *entities = malloc(sizeof(*entities) * MANY);
  long long *sums = calloc(MANY, sizeof(*sums));
  int any = 0;
  for (int i = 0; i < MANY; i++) {
    entities[i] = spawn(w);
    spfx_on(w, HIT, entities[i], add_amount, &sums[i]);
    spfx_on(w, PING, (spfx_entity){0}, add_amount, &sums[i]); // And as many to any entity.
  }
  spfx_on(w, HIT, (spfx_entity){0}, count_calls, &any);
  for (int i = 0; i < MANY; i++) send(w, HIT, entities[i], i);
  send(w, PING, entities[0], 5);
  tick(w);
  int wrong = 0;
  for (int i = 0; i < MANY; i++) wrong += sums[i] != i + 5;
  CHECK_INT(wrong, 0);
  CHECK_INT(any, MANY);
  for (int i = 0; i < MANY; i++) spfx_despawn(w, entities[i]);
  tick(w);
  for (int i = 0; i < MANY; i++) send(w, HIT, entities[i], 1);
  tick(w);
  for (int i = 0; i < MANY; i++) wrong += sums[i] != i + 5;
  CHECK_INT(wrong, 0);
  CHECK_INT(any, 2 * MANY);
  CHECK_INT(s.count, 0);
  free(sums);
  free(entities);
  spfx_world_destroy(w);
}

typedef struct reader {
  int calls, alive, positions_right;
  seen *diags;
} reader;

static void read_the_gone(spfx_world *w, const void *payload, void *user) {
  reader *r = user;
  spfx_entity e = ((const spfx_despawned *)payload)->entity;
  r->calls++;
  r->alive += spfx_alive(w, e);
  const spfx_transform *t = spfx_transform_get(w, e);
  spfx_vec3 at = t ? spfx_world_position(w, e) : SPFX_VEC3(0, 0, 0);
  r->positions_right += t && at.x == 11.0f && at.y == 2.0f;
  int reports = r->diags->count;
  spfx_move(w, e, SPFX_VEC3(1, 0, 0));
  CHECK(r->diags->count >= reports); // Refused: the position read next time is unchanged.
  CHECK_NEAR(spfx_world_position(w, e).x, at.x, 0);
}

static spfx_entity family(spfx_world *w, spfx_entity *child) {
  spfx_spawn_desc parent = {.position = {10, 0, 0}};
  spfx_entity p = spfx_spawn(w, &parent);
  spfx_spawn_desc desc = {.parent = p, .position = {1, 2, 0}};
  *child = spfx_spawn(w, &desc);
  return p;
}

TEST(a_despawned_entity_can_be_read_but_not_written_while_handled) {
  seen s = {0};
  spfx_world *w = make(&s);
  reader r = {.diags = &s};
  spfx_entity child, parent;

  // Despawned in a tick.
  parent = family(w, &child);
  spfx_on(w, SPFX_EVENT_DESPAWNED, child, read_the_gone, &r);
  spfx_world_tick_begin(w);
  spfx_despawn(w, child);
  spfx_world_tick_end(w);
  CHECK_INT(r.calls, 1);
  CHECK_INT(r.alive, 0);
  CHECK_INT(r.positions_right, 1);
  CHECK(s.count > 0);

  // In a frame, with its parent going too: the flush before the event must not reclaim either.
  parent = family(w, &child);
  spfx_on(w, SPFX_EVENT_DESPAWNED, child, read_the_gone, &r);
  tick(w);
  spfx_world_frame_begin(w, 0);
  spfx_despawn(w, parent);
  spfx_world_frame_sync(w);
  spfx_world_frame_end(w);
  CHECK_INT(r.calls, 1);
  spawn(w); // Must not take the waiting slot.
  spfx_world_frame_begin(w, 0);
  spfx_world_frame_end(w);
  tick(w);
  CHECK_INT(r.calls, 2);
  CHECK_INT(r.alive, 0);
  CHECK_INT(r.positions_right, 2);
  spfx_world_destroy(w);
}

typedef struct order {
  int count;
  spfx_entity entity[4];
} order;

static void note_despawned(spfx_world *w, const void *payload, void *user) {
  (void)w;
  order *o = user;
  if (o->count < 4) o->entity[o->count] = ((const spfx_despawned *)payload)->entity;
  o->count++;
}

static void despawn_it(spfx_world *w, const void *payload, void *user) {
  (void)user;
  spfx_despawn(w, ((const hit *)payload)->entity);
}

TEST(despawning_in_a_handler_sends_despawned_in_the_same_tick_parent_first) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity child, parent = family(w, &child);
  order o = {0};
  spfx_on(w, SPFX_EVENT_DESPAWNED, (spfx_entity){0}, note_despawned, &o);
  spfx_on(w, HIT, parent, despawn_it, NULL);
  send(w, HIT, parent, 1);
  send(w, HIT, parent, 2); // The second despawn is silent.
  tick(w);
  CHECK_INT(o.count, 2);
  CHECK(o.entity[0].id == parent.id);
  CHECK(o.entity[1].id == child.id);
  CHECK(!spfx_alive(w, child));
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}

TEST(subscriptions_end_when_their_entity_is_gone) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w);
  int own = 0, any = 0;
  spfx_subscription sub = spfx_on(w, HIT, e, count_calls, &own);
  spfx_on(w, PING, e, count_calls, &own);
  spfx_on(w, HIT, (spfx_entity){0}, count_calls, &any);
  send(w, HIT, e, 1);
  spfx_despawn(w, e); // What was sent about it is still delivered.
  tick(w);
  CHECK_INT(own, 1);
  CHECK_INT(any, 1);

  spfx_entity next = spawn(w); // In the same slot.
  spfx_subscription fresh = spfx_on(w, HIT, next, count_calls, &own);
  CHECK(fresh.id != sub.id);
  spfx_off(w, sub); // Ended already, so the new one stays.
  send(w, HIT, e, 1);
  send(w, PING, next, 1);
  send(w, HIT, next, 1);
  tick(w);
  CHECK_INT(own, 2);
  CHECK_INT(any, 3);
  spfx_world_destroy(w);
}

static void try_clear(spfx_world *w, const void *payload, void *user) {
  (void)payload;
  (void)user;
  spfx_world_clear(w);
}

TEST(clear_drops_queued_events_and_is_refused_in_a_handler) {
  seen s = {0};
  spfx_world *w = make(&s);
  spfx_entity e = spawn(w);
  int own = 0, any = 0, gone = 0;
  spfx_on(w, HIT, e, count_calls, &own);
  spfx_on(w, HIT, (spfx_entity){0}, count_calls, &any);
  spfx_on(w, PING, (spfx_entity){0}, try_clear, NULL);
  spfx_on(w, SPFX_EVENT_DESPAWNED, (spfx_entity){0}, count_calls, &gone);
  send(w, PING, e, 1);
  send(w, HIT, e, 1);
  tick(w);
  CHECK(spfx_alive(w, e));
  CHECK_INT(own, 1);
  CHECK(s.count > 0);

  send(w, HIT, e, 1);
  spfx_world_clear(w);
  tick(w);
  CHECK_INT(own, 1);
  CHECK_INT(any, 1);
  CHECK_INT(gone, 0);
  spfx_entity next = spawn(w);
  send(w, HIT, next, 1);
  tick(w);
  CHECK_INT(own, 1);
  CHECK_INT(any, 2); // Subscriptions to any entity stay.
  spfx_world_destroy(w);
}

TEST(queued_events_of_a_changed_type_can_be_dropped) {
  seen s = {0};
  spfx_world *w = make(&s);
  heard log = {0};
  listener l = {&log, 0};
  spfx_on(w, HIT, (spfx_entity){0}, note, &l);
  spfx_on(w, PING, (spfx_entity){0}, note, &l);
  send(w, HIT, (spfx_entity){0}, 1);
  send(w, PING, (spfx_entity){0}, 2);
  send(w, HIT, (spfx_entity){0}, 3);
  send(w, PING, (spfx_entity){0}, 4);
  wld_events_drop(w, HIT);
  tick(w);
  CHECK_INT(log.count, 2);
  CHECK_INT(log.entry[0], 2);
  CHECK_INT(log.entry[1], 4);
  spfx_world_destroy(w);
}

static void *counting(void *user, void *ptr, size_t old_size, size_t new_size) {
  (void)old_size;
  if (!new_size) {
    free(ptr);
    return NULL;
  }
  (*(int *)user)++;
  return realloc(ptr, new_size);
}

typedef struct churn {
  spfx_entity entity;
  int calls;
} churn;

static void churn_handler(spfx_world *w, const void *payload, void *user) {
  churn *c = user;
  c->calls++;
  if (((const hit *)payload)->amount) return;
  spfx_subscription extra = spfx_on(w, PING, c->entity, count_calls, &c->calls);
  send(w, PING, c->entity, 1);
  spfx_off(w, extra);
}

TEST(a_steady_tick_with_events_and_movement_allocates_nothing) {
  seen s = {0};
  int allocations = 0;
  spfx_world *w = make_with(&s, (spfx_allocator){counting, &allocations});
  spfx_entity parent = spawn(w);
  spfx_spawn_desc desc = {.parent = parent};
  churn c = {.entity = spfx_spawn(w, &desc)};
  spfx_on(w, HIT, (spfx_entity){0}, churn_handler, &c);
  int steady = 0;
  for (int round = 0; round < 12; round++) {
    if (round == 6) steady = allocations;
    spfx_world_tick_begin(w);
    spfx_move(w, parent, SPFX_VEC3(1, 0, 0));
    spfx_transform_edit(w, c.entity)->rotation.y += 1;
    for (int i = 0; i < 20; i++) send(w, HIT, c.entity, i % 2);
    spfx_world_tick_end(w);
    for (int f = 0; f < 2; f++) {
      spfx_world_frame_begin(w, 0.5f);
      spfx_move(w, c.entity, SPFX_VEC3(0, 1, 0));
      spfx_transform_edit(w, parent)->scale.x = 1;
      spfx_world_frame_sync(w);
      spfx_world_frame_end(w);
    }
  }
  CHECK_INT(allocations, steady);
  CHECK(c.calls >= 12 * 20);
  CHECK_INT(s.count, 0);
  spfx_world_destroy(w);
}
