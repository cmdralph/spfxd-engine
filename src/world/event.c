// Events: queued copies delivered at the end of the tick, and the subscriptions that hear them.
#include "world/wld_internal.h"
#include <spfx/reflect.h>

#define EV_WAVES       8
#define EV_QUEUE_LIMIT 65536u

// Every subscription is in the ring of those to its type and entity and, if it names an entity, in that
// entity's ring across types. Rings are in subscription order. Links are node index + 1.
enum { EV_SAME, EV_ENTITY, EV_RINGS };

typedef struct ev_link {
  uint32_t prev, next;
} ev_link;

typedef struct ev_sub {
  spfx_event_fn fn;
  void *user;
  spfx_entity entity; // Zero: any.
  uint64_t order;     // Never reused.
  uint32_t id;        // 0 while the node is free.
  spfx_event_type type;
  ev_link ring[EV_RINGS];
  uint32_t same_hash; // The next node whose key hashes alike; the next free node while free.
} ev_sub;

typedef struct ev_type {
  uint32_t any;      // The first of the ring for any entity.
  bas_map by_entity; // Entity id to the first of its ring.
} ev_type;

// Records in a row: a header, then the payload rounded up to whole words.
typedef struct ev_header {
  uint64_t heard_by; // Subscriptions made up to here were there when it was sent.
  uint32_t words;
  spfx_event_type type;
  uint16_t unused;
} ev_header;

#define EV_HEADER_WORDS ((int)(sizeof(ev_header) / sizeof(uint64_t)))

typedef struct ev_queue {
  BAS_ARRAY(uint64_t) words;
  uint32_t count; // Events.
} ev_queue;

typedef struct ev_call {
  uint32_t node, id;
} ev_call;

struct wld_events {
  BAS_ARRAY(ev_sub) subs;
  uint32_t free_sub;
  BAS_ARRAY(ev_type) types; // Indexed by event type.
  bas_map ids;              // Subscription id to node + 1.
  bas_map keys;             // Hash of type, entity, function and user to the first such node + 1.
  bas_map entities;         // Entity id to the first of its ring across types.
  ev_queue queued, delivering;
  BAS_ARRAY(ev_call) calls; // Who hears the event being delivered.
  uint32_t last_id;
  uint64_t last_order;
  uint32_t accepted; // Events taken for the coming delivery, or the one under way.
};

static ev_sub *sub_at(const wld_events *ev, uint32_t node) {
  return &ev->subs.items[node - 1];
}

// ---- Rings ----

// Appends node to the ring that starts at head (0: empty) and returns where it starts now.
static uint32_t ring_add(wld_events *ev, int ring, uint32_t head, uint32_t node) {
  ev_link *link = &sub_at(ev, node)->ring[ring];
  if (!head) {
    *link = (ev_link){node, node};
    return node;
  }
  ev_link *first = &sub_at(ev, head)->ring[ring];
  *link = (ev_link){first->prev, head};
  sub_at(ev, first->prev)->ring[ring].next = node;
  first->prev = node;
  return head;
}

// Takes node out and returns where the ring starts now, 0 if it is empty.
static uint32_t ring_remove(wld_events *ev, int ring, uint32_t head, uint32_t node) {
  ev_link link = sub_at(ev, node)->ring[ring];
  if (link.next == node) return 0;
  sub_at(ev, link.prev)->ring[ring].next = link.next;
  sub_at(ev, link.next)->ring[ring].prev = link.prev;
  return head == node ? link.next : head;
}

static void ring_add_keyed(wld_events *ev, int ring, bas_map *map, uint64_t key, uint32_t node) {
  uint64_t head = 0;
  bas_map_get(map, key, &head);
  bas_map_set(map, key, ring_add(ev, ring, (uint32_t)head, node));
}

static void ring_remove_keyed(wld_events *ev, int ring, bas_map *map, uint64_t key, uint32_t node) {
  uint64_t head = 0;
  bas_map_get(map, key, &head);
  uint32_t left = ring_remove(ev, ring, (uint32_t)head, node);
  if (left)
    bas_map_set(map, key, left);
  else
    bas_map_remove(map, key);
}

// ---- Subscriptions ----

static uint64_t sub_key(spfx_event_type type, spfx_entity entity, spfx_event_fn fn, void *user) {
  uint64_t parts[4] = {entity.id, 0, (uint64_t)(uintptr_t)user, type};
  memcpy(&parts[1], &fn, sizeof(fn));
  uint64_t hash = bas_hash(parts, sizeof(parts), 0);
  return hash ? hash : 1;
}

static void sub_remove(wld_events *ev, uint32_t node) {
  ev_sub *s = sub_at(ev, node);
  ev_type *t = &ev->types.items[s->type];
  if (s->entity.id) {
    ring_remove_keyed(ev, EV_SAME, &t->by_entity, s->entity.id, node);
    ring_remove_keyed(ev, EV_ENTITY, &ev->entities, s->entity.id, node);
  } else {
    t->any = ring_remove(ev, EV_SAME, t->any, node);
  }

  uint64_t key = sub_key(s->type, s->entity, s->fn, s->user), first = 0;
  bas_map_get(&ev->keys, key, &first);
  if (first == node) {
    if (s->same_hash)
      bas_map_set(&ev->keys, key, s->same_hash);
    else
      bas_map_remove(&ev->keys, key);
  } else {
    ev_sub *before = sub_at(ev, (uint32_t)first);
    while (before->same_hash != node) before = sub_at(ev, before->same_hash);
    before->same_hash = s->same_hash;
  }

  bas_map_remove(&ev->ids, s->id);
  *s = (ev_sub){.same_hash = ev->free_sub};
  ev->free_sub = node;
}

static ev_type *type_of(spfx_world *w, spfx_event_type type) {
  wld_events *ev = w->events;
  while (ev->types.count <= type) {
    ev_type fresh = {0};
    bas_map_init(&fresh.by_entity, w->allocator);
    BAS_PUSH(w->allocator, &ev->types, fresh);
  }
  return &ev->types.items[type];
}

spfx_subscription spfx_on(spfx_world *w, spfx_event_type type, spfx_entity entity, spfx_event_fn fn,
                          void *user) {
  const spfx_subscription none = {0};
  wld_events *ev = w->events;
  if (!fn) return none;
  if (!spfx_registry_event(w->registry, type)) {
    wld_report(w, "world.unknown-subscription", entity, NULL, 0, "Register its schema before subscribing.",
               "Something subscribed to an event type that isn't registered (%u).", (unsigned)type);
    return none;
  }
  uint32_t slot;
  if (entity.id && !wld_find_write(w, entity, &slot, NULL, 0, "subscribed to an event of")) return none;

  uint64_t key = sub_key(type, entity, fn, user), first = 0;
  bas_map_get(&ev->keys, key, &first);
  for (uint32_t n = (uint32_t)first; n; n = sub_at(ev, n)->same_hash) {
    const ev_sub *s = sub_at(ev, n);
    if (s->type == type && s->entity.id == entity.id && s->fn == fn && s->user == user)
      return (spfx_subscription){s->id};
  }

  uint32_t node = ev->free_sub;
  if (node)
    ev->free_sub = sub_at(ev, node)->same_hash;
  else {
    BAS_PUSH(w->allocator, &ev->subs, (ev_sub){0});
    node = (uint32_t)ev->subs.count;
  }
  uint32_t id = ev->last_id;
  do id++;
  while (!id || bas_map_get(&ev->ids, id, NULL));
  ev->last_id = id;
  *sub_at(ev, node) = (ev_sub){.fn = fn,
                               .user = user,
                               .entity = entity,
                               .order = ++ev->last_order,
                               .id = id,
                               .type = type,
                               .same_hash = (uint32_t)first};
  bas_map_set(&ev->keys, key, node);
  bas_map_set(&ev->ids, id, node);

  ev_type *t = type_of(w, type);
  if (entity.id) {
    ring_add_keyed(ev, EV_SAME, &t->by_entity, entity.id, node);
    ring_add_keyed(ev, EV_ENTITY, &ev->entities, entity.id, node);
  } else {
    t->any = ring_add(ev, EV_SAME, t->any, node);
  }
  return (spfx_subscription){id};
}

void spfx_off(spfx_world *w, spfx_subscription subscription) {
  uint64_t node;
  if (bas_map_get(&w->events->ids, subscription.id, &node)) sub_remove(w->events, (uint32_t)node);
}

void spfx_off_all(spfx_world *w) {
  wld_events *ev = w->events;
  for (uint32_t n = 1; n <= (uint32_t)ev->subs.count; n++)
    if (sub_at(ev, n)->id) sub_remove(ev, n);
}

void wld_events_forget(spfx_world *w, spfx_entity e) {
  uint64_t head;
  while (bas_map_get(&w->events->entities, e.id, &head)) sub_remove(w->events, (uint32_t)head);
}

// ---- Sending ----

static bool has_listener(const wld_events *ev, spfx_event_type type, spfx_entity entity) {
  if (type >= ev->types.count) return false;
  const ev_type *t = &ev->types.items[type];
  return t->any || bas_map_get(&t->by_entity, entity.id, NULL);
}

static const char *event_name(const spfx_world *w, spfx_event_type type) {
  const spfx_event_info *info = spfx_registry_event(w->registry, type);
  return info ? info->name : "unknown";
}

// `payload` starts with the entity it is about and holds `size` bytes, at least those of the entity.
static void enqueue(spfx_world *w, spfx_event_type type, const void *payload, uint32_t size) {
  wld_events *ev = w->events;
  spfx_entity entity;
  memcpy(&entity, payload, sizeof(entity));
  if (!has_listener(ev, type, entity)) return;
  if (ev->accepted >= EV_QUEUE_LIMIT) {
    wld_report(w, "world.event-queue-full", entity, NULL, 0, "Send fewer events, or send them less often.",
               "More than %u events were sent in one tick, so \"%s\" and any after it were dropped.",
               EV_QUEUE_LIMIT, event_name(w, type));
    return;
  }
  ev->accepted++;

  ev_queue *q = &ev->queued;
  int words = (int)((size + 7u) / 8u), end = q->words.count + EV_HEADER_WORDS + words;
  BAS_RESERVE(w->allocator, &q->words, end);
  uint64_t *record = q->words.items + q->words.count;
  ev_header header = {.heard_by = ev->last_order, .words = (uint32_t)words, .type = type};
  memcpy(record, &header, sizeof(header));
  record[EV_HEADER_WORDS + words - 1] = 0; // The bytes past the payload.
  memcpy(record + EV_HEADER_WORDS, payload, size);
  q->words.count = end;
  q->count++;
}

void spfx_send(spfx_world *w, spfx_event_type type, const void *payload) {
  const spfx_event_info *info = spfx_registry_event(w->registry, type);
  if (!info || !payload || info->size < sizeof(spfx_entity)) {
    wld_report(w, "world.unknown-event", (spfx_entity){0}, NULL, 0,
               "Register its schema before sending, and pass the event.",
               "Something sent an event of an unregistered type (%u), or no event at all.", (unsigned)type);
    return;
  }
  enqueue(w, type, payload, info->size);
}

void wld_events_despawned(spfx_world *w, spfx_entity e) {
  spfx_despawned event = {.entity = e};
  enqueue(w, SPFX_EVENT_DESPAWNED, &event, sizeof(event));
}

// ---- Delivery ----

// The next node of a ring after `node`, 0 at its end.
static uint32_t ring_next(const wld_events *ev, uint32_t head, uint32_t node) {
  uint32_t next = sub_at(ev, node)->ring[EV_SAME].next;
  return next == head ? 0 : next;
}

static void deliver_one(spfx_world *w, const ev_header *header, const void *payload) {
  wld_events *ev = w->events;
  if (header->type >= ev->types.count) return;
  const ev_type *t = &ev->types.items[header->type];
  spfx_entity entity;
  memcpy(&entity, payload, sizeof(entity));
  uint64_t first = 0;
  bas_map_get(&t->by_entity, entity.id, &first);
  uint32_t any = t->any, own = (uint32_t)first;

  // Who hears it is settled before the first call, because handlers change the rings.
  ev->calls.count = 0;
  for (uint32_t a = any, b = own; a || b;) {
    bool from_any = a && (!b || sub_at(ev, a)->order < sub_at(ev, b)->order);
    uint32_t node = from_any ? a : b;
    const ev_sub *s = sub_at(ev, node);
    bool there = s->order <= header->heard_by;
    if (there) BAS_PUSH(w->allocator, &ev->calls, (ev_call){node, s->id});
    // Rings are in subscription order: after one that is too new, all are.
    if (from_any)
      a = there ? ring_next(ev, any, node) : 0;
    else
      b = there ? ring_next(ev, own, node) : 0;
  }

  for (int i = 0; i < ev->calls.count; i++) {
    ev_call call = ev->calls.items[i];
    ev_sub s = *sub_at(ev, call.node); // A copy: the handler may move the array.
    if (s.id == call.id) s.fn(w, payload, s.user);
  }
}

void wld_events_deliver(spfx_world *w) {
  wld_events *ev = w->events;
  wld_phase phase = w->phase;
  w->phase = WLD_DELIVER;
  for (int wave = 0; wave < EV_WAVES && ev->queued.count; wave++) {
    // Handlers send into the other buffer, so this one stays put.
    ev_queue now = ev->queued;
    ev->queued = ev->delivering;
    ev->delivering = now;
    ev->queued.words.count = 0;
    ev->queued.count = 0;
    for (int at = 0; at < ev->delivering.words.count;) {
      const uint64_t *record = ev->delivering.words.items + at;
      ev_header header;
      memcpy(&header, record, sizeof(header));
      deliver_one(w, &header, record + EV_HEADER_WORDS);
      at += EV_HEADER_WORDS + (int)header.words;
    }
  }
  ev->delivering.words.count = 0;
  ev->delivering.count = 0;
  ev->accepted = ev->queued.count;
  if (ev->queued.count) {
    ev_header header;
    memcpy(&header, ev->queued.words.items, sizeof(header));
    wld_report(w, "world.event-waves", (spfx_entity){0}, NULL, 0,
               "Look for two handlers that answer each other.",
               "Handlers were still sending after %d rounds, so \"%s\" and the rest wait for the next tick.",
               EV_WAVES, event_name(w, header.type));
  }
  w->phase = phase;
}

void wld_events_hold(spfx_world *w) {
  const ev_queue *q = &w->events->queued;
  for (int at = 0; at < q->words.count;) {
    ev_header header;
    memcpy(&header, q->words.items + at, sizeof(header));
    spfx_entity e;
    memcpy(&e, q->words.items + at + EV_HEADER_WORDS, sizeof(e));
    uint32_t slot;
    if ((uint8_t)(e.id >> WLD_SERIAL_SHIFT) == w->serial &&
        bas_slots_find(&w->slots, e.id & ~WLD_SERIAL_BITS, &slot) &&
        (wld_record_at(w, slot)->flags & WLD_DYING))
      wld_record_at(w, slot)->flags |= WLD_AWAIT;
    at += EV_HEADER_WORDS + (int)header.words;
  }
}

void wld_events_clear(spfx_world *w) {
  wld_events *ev = w->events;
  ev->queued.words.count = 0;
  ev->queued.count = 0;
  ev->accepted = 0;
}

void wld_events_drop(spfx_world *w, spfx_event_type type) {
  wld_events *ev = w->events;
  ev_queue *q = &ev->queued;
  int kept = 0;
  for (int at = 0; at < q->words.count;) {
    ev_header header;
    memcpy(&header, q->words.items + at, sizeof(header));
    int length = EV_HEADER_WORDS + (int)header.words;
    if (header.type == type) {
      q->count--;
      ev->accepted--;
    } else {
      memmove(q->words.items + kept, q->words.items + at, sizeof(uint64_t) * (size_t)length);
      kept += length;
    }
    at += length;
  }
  q->words.count = kept;
}

void wld_events_rekey(spfx_world *w, const spfx_event_type *to) {
  wld_events *ev = w->events;
  uint32_t count = 0;
  for (uint32_t n = 1; n <= (uint32_t)ev->subs.count; n++) {
    ev_sub *s = sub_at(ev, n);
    if (s->id && !to[s->type]) sub_remove(ev, n);
    if (s->id) count = BAS_MAX(count, to[s->type] + 1u);
  }

  // The rings of one type move together, so their order stays.
  BAS_ARRAY(ev_type) old = {ev->types.items, ev->types.count, ev->types.capacity};
  ev->types.items = NULL;
  ev->types.count = ev->types.capacity = 0;
  if (count) type_of(w, (spfx_event_type)(count - 1));
  for (int t = 0; t < old.count; t++) {
    ev_type *from = &old.items[t];
    if (!from->any && !from->by_entity.count) {
      bas_map_free(&from->by_entity);
      continue;
    }
    ev_type *into = &ev->types.items[to[t]];
    bas_map_free(&into->by_entity);
    *into = *from;
  }
  BAS_ARRAY_FREE(w->allocator, &old);

  bas_map_clear(&ev->keys); // The type is part of the key.
  for (uint32_t n = 1; n <= (uint32_t)ev->subs.count; n++) {
    ev_sub *s = sub_at(ev, n);
    if (!s->id) continue;
    s->type = to[s->type];
    uint64_t key = sub_key(s->type, s->entity, s->fn, s->user), first = 0;
    bas_map_get(&ev->keys, key, &first);
    s->same_hash = (uint32_t)first;
    bas_map_set(&ev->keys, key, n);
  }

  for (int at = 0; at < ev->queued.words.count;) {
    ev_header header;
    memcpy(&header, ev->queued.words.items + at, sizeof(header));
    header.type = to[header.type];
    memcpy(ev->queued.words.items + at, &header, sizeof(header));
    at += EV_HEADER_WORDS + (int)header.words;
  }
}

// ---- Lifetime ----

void wld_events_create(spfx_world *w) {
  wld_events *ev = BAS_NEW(w->allocator, wld_events);
  bas_map_init(&ev->ids, w->allocator);
  bas_map_init(&ev->keys, w->allocator);
  bas_map_init(&ev->entities, w->allocator);
  w->events = ev;
}

void wld_events_destroy(spfx_world *w) {
  wld_events *ev = w->events;
  if (!ev) return;
  for (int i = 0; i < ev->types.count; i++) bas_map_free(&ev->types.items[i].by_entity);
  BAS_ARRAY_FREE(w->allocator, &ev->types);
  BAS_ARRAY_FREE(w->allocator, &ev->subs);
  BAS_ARRAY_FREE(w->allocator, &ev->calls);
  BAS_ARRAY_FREE(w->allocator, &ev->queued.words);
  BAS_ARRAY_FREE(w->allocator, &ev->delivering.words);
  bas_map_free(&ev->ids);
  bas_map_free(&ev->keys);
  bas_map_free(&ev->entities);
  BAS_DELETE(w->allocator, ev);
  w->events = NULL;
}
