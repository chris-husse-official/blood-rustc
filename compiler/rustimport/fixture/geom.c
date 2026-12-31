/* Stands in for the static library `cargo blood build` makes from the Rust crate `geom`: the same
 * symbols, the same wrapper contract, no Rust toolchain needed.
 *
 *   Reply __blood_<crate>__<Owner>__<name>(uint64_t *out, <slots>, <arguments>);
 *   Reply __blood_<crate>__<Owner>__drop(<Owner> *object);
 *
 * Status 0 is Ok, 1 is Err, 2 is a Rust panic. The first word of a result is in the reply. The others go to
 * `out[1]` and on, and a function none of whose results has a second word has no `out`. An owned object is
 * written into the caller's slot, and only when the result holds one: the caller owns that storage, this file
 * never allocates or frees it. Text and slices are a pointer and a 64-bit length, plain values their words, one
 * parameter each (up to four; more are a pointer to them). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint64_t status, word; } Reply;
#define WRAPPER(name) Reply __blood_geom__##name
static Reply ok(uint64_t word) { return (Reply){0, word}; }
static Reply err(uint64_t word) { return (Reply){1, word}; }
static const Reply DONE = {0, 0}, PANICKED = {2, 0};

typedef struct { double x, y; } Point;
typedef struct { uint64_t refs, drops; } SharedCount;
typedef struct { SharedCount *shared; } DropCounter;
typedef struct {
    char *name;
    uint64_t name_len;
    Point *points;
    uint64_t len, capacity;
    uint64_t touches; /* changed through a shared borrow, as a Rust `Cell` is */
    SharedCount *drops;
    uint64_t unused; /* up to the size the view gives */
} Polygon;
_Static_assert(sizeof(DropCounter) == 8 && sizeof(Polygon) == 64, "sizes must match view.bview.json");

/* Rust's standard library has a constructor too, so every image that links it does. */
static volatile int started;
__attribute__((constructor)) static void start(void) { started = 1; }

static uint64_t word(double v) { uint64_t w; memcpy(&w, &v, sizeof w); return w; }
static double number(uint64_t w) { double v; memcpy(&v, &w, sizeof v); return v; }

static void unshare(SharedCount *shared) {
    if (shared && __atomic_sub_fetch(&shared->refs, 1, __ATOMIC_ACQ_REL) == 0) free(shared);
}

static void append(Polygon *self, const Point *points, uint64_t len) {
    if (len == 0) return;
    if (self->capacity - self->len < len) {
        uint64_t capacity = 2 * self->capacity + len;
        Point *grown = realloc(self->points, capacity * sizeof(Point));
        if (!grown) abort();
        self->points = grown;
        self->capacity = capacity;
    }
    memcpy(self->points + self->len, points, len * sizeof(Point));
    self->len += len;
}

static double signed_area(const Polygon *self) {
    double sum = 0;
    for (uint64_t i = 0; i < self->len; i++) {
        Point a = self->points[i], b = self->points[(i + 1) % self->len];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum / 2;
}

WRAPPER(midpoint)(uint64_t *out, uint64_t ax, uint64_t ay, uint64_t bx, uint64_t by) {
    out[1] = word((number(ay) + number(by)) / 2);
    return ok(word((number(ax) + number(bx)) / 2));
}

WRAPPER(DropCounter__new)(DropCounter *slot) {
    SharedCount *shared = malloc(sizeof *shared);
    if (!shared) abort();
    *shared = (SharedCount){.refs = 1, .drops = 0};
    *slot = (DropCounter){shared};
    return DONE;
}

WRAPPER(DropCounter__drops)(const DropCounter *self) {
    return ok(__atomic_load_n(&self->shared->drops, __ATOMIC_RELAXED));
}

WRAPPER(DropCounter__drop)(DropCounter *self) {
    unshare(self->shared);
    return DONE;
}

/* Fails with GeomError::EmptyName, variant 1. */
WRAPPER(Polygon__new)(uint64_t *out, Polygon *slot, const char *name, uint64_t name_len) {
    (void)out; /* only the variant TooFewPoints has a second word */
    if (name_len == 0) return err(1);
    char *copy = malloc(name_len);
    if (!copy) abort();
    memcpy(copy, name, name_len);
    *slot = (Polygon){.name = copy, .name_len = name_len};
    return DONE;
}

WRAPPER(Polygon__count_drop)(Polygon *self, const DropCounter *counter) {
    __atomic_add_fetch(&counter->shared->refs, 1, __ATOMIC_RELAXED);
    unshare(self->drops);
    self->drops = counter->shared;
    return DONE;
}

WRAPPER(Polygon__push)(Polygon *self, uint64_t x, uint64_t y) {
    Point value = {number(x), number(y)};
    append(self, &value, 1);
    return DONE;
}

WRAPPER(Polygon__extend)(Polygon *self, const Point *ps, uint64_t ps_len) {
    append(self, ps, ps_len);
    return DONE;
}

WRAPPER(Polygon__len)(const Polygon *self) {
    return ok(self->len);
}

/* Fails with GeomError::TooFewPoints { have }, variant 0. */
WRAPPER(Polygon__area)(uint64_t *out, const Polygon *self) {
    if (self->len < 3) {
        out[1] = self->len;
        return err(0);
    }
    double area = signed_area(self);
    return ok(word(area < 0 ? -area : area));
}

/* Clockwise 0, CounterClockwise 1, Degenerate 2. */
WRAPPER(Polygon__winding)(const Polygon *self) {
    double area = signed_area(self);
    return ok(area > 0 ? 1 : area < 0 ? 0 : 2);
}

WRAPPER(Polygon__name)(uint64_t *out, const Polygon *self) {
    out[1] = self->name_len;
    return ok((uint64_t)(uintptr_t)self->name);
}

/* None is variant 0, Some is variant 1 followed by the point. */
WRAPPER(Polygon__point)(uint64_t *out, const Polygon *self, uint64_t i) {
    if (i >= self->len) return ok(0);
    out[1] = word(self->points[i].x);
    out[2] = word(self->points[i].y);
    return ok(1);
}

WRAPPER(Polygon__point_or_panic)(uint64_t *out, const Polygon *self, uint64_t i) {
    if (i >= self->len) return PANICKED;
    out[1] = word(self->points[i].y);
    return ok(word(self->points[i].x));
}

WRAPPER(Polygon__touch)(const Polygon *self) {
    ((Polygon *)self)->touches++;
    return DONE;
}

WRAPPER(Polygon__touches)(const Polygon *self) {
    return ok(self->touches);
}

WRAPPER(Polygon__drop)(Polygon *self) {
    if (self->drops) __atomic_add_fetch(&self->drops->drops, 1, __ATOMIC_RELAXED);
    unshare(self->drops);
    free(self->points);
    free(self->name);
    return DONE;
}
