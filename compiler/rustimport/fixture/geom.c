/* Stands in for the static library `cargo blood build` makes from the Rust crate `geom`: the same
 * symbols, the same wrapper contract, no Rust toolchain needed.
 *
 *   uint8_t __blood_<crate>__<Owner>__<name>(uint64_t *out, <slots>, <arguments>);
 *   uint8_t __blood_<crate>__<Owner>__drop(<Owner> *object);
 *
 * Status 0 is Ok, 1 is Err, 2 is a Rust panic. Results are words in `out`. An owned object is written
 * into the caller's slot, and only when the result holds one: the caller owns that storage, this file
 * never allocates or frees it. Text and slices are a pointer and a 64-bit length, plain values a
 * pointer to their words. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WRAPPER(name) uint8_t __blood_geom__##name
enum { OK = 0, ERR = 1, PANICKED = 2 };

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
static Point point(const uint64_t *words) { return (Point){number(words[0]), number(words[1])}; }
static void put_point(uint64_t *out, Point p) { out[0] = word(p.x); out[1] = word(p.y); }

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

WRAPPER(midpoint)(uint64_t *out, const uint64_t *a, const uint64_t *b) {
    Point p = point(a), q = point(b);
    put_point(out, (Point){(p.x + q.x) / 2, (p.y + q.y) / 2});
    return OK;
}

WRAPPER(DropCounter__new)(uint64_t *out, DropCounter *slot) {
    (void)out;
    SharedCount *shared = malloc(sizeof *shared);
    if (!shared) abort();
    *shared = (SharedCount){.refs = 1, .drops = 0};
    *slot = (DropCounter){shared};
    return OK;
}

WRAPPER(DropCounter__drops)(uint64_t *out, const DropCounter *self) {
    out[0] = __atomic_load_n(&self->shared->drops, __ATOMIC_RELAXED);
    return OK;
}

WRAPPER(DropCounter__drop)(DropCounter *self) {
    unshare(self->shared);
    return OK;
}

/* Fails with GeomError::EmptyName, variant 1. */
WRAPPER(Polygon__new)(uint64_t *out, Polygon *slot, const char *name, uint64_t name_len) {
    if (name_len == 0) {
        out[0] = 1;
        return ERR;
    }
    char *copy = malloc(name_len);
    if (!copy) abort();
    memcpy(copy, name, name_len);
    *slot = (Polygon){.name = copy, .name_len = name_len};
    return OK;
}

WRAPPER(Polygon__count_drop)(uint64_t *out, Polygon *self, const DropCounter *counter) {
    (void)out;
    __atomic_add_fetch(&counter->shared->refs, 1, __ATOMIC_RELAXED);
    unshare(self->drops);
    self->drops = counter->shared;
    return OK;
}

WRAPPER(Polygon__push)(uint64_t *out, Polygon *self, const uint64_t *p) {
    (void)out;
    Point value = point(p);
    append(self, &value, 1);
    return OK;
}

WRAPPER(Polygon__extend)(uint64_t *out, Polygon *self, const Point *ps, uint64_t ps_len) {
    (void)out;
    append(self, ps, ps_len);
    return OK;
}

WRAPPER(Polygon__len)(uint64_t *out, const Polygon *self) {
    out[0] = self->len;
    return OK;
}

/* Fails with GeomError::TooFewPoints { have }, variant 0. */
WRAPPER(Polygon__area)(uint64_t *out, const Polygon *self) {
    if (self->len < 3) {
        out[0] = 0;
        out[1] = self->len;
        return ERR;
    }
    double area = signed_area(self);
    out[0] = word(area < 0 ? -area : area);
    return OK;
}

/* Clockwise 0, CounterClockwise 1, Degenerate 2. */
WRAPPER(Polygon__winding)(uint64_t *out, const Polygon *self) {
    double area = signed_area(self);
    out[0] = area > 0 ? 1 : area < 0 ? 0 : 2;
    return OK;
}

WRAPPER(Polygon__name)(uint64_t *out, const Polygon *self) {
    out[0] = (uint64_t)(uintptr_t)self->name;
    out[1] = self->name_len;
    return OK;
}

/* None is variant 0, Some is variant 1 followed by the point. */
WRAPPER(Polygon__point)(uint64_t *out, const Polygon *self, uint64_t i) {
    out[0] = i < self->len;
    if (i < self->len) put_point(out + 1, self->points[i]);
    return OK;
}

WRAPPER(Polygon__point_or_panic)(uint64_t *out, const Polygon *self, uint64_t i) {
    if (i >= self->len) return PANICKED;
    put_point(out, self->points[i]);
    return OK;
}

WRAPPER(Polygon__touch)(uint64_t *out, const Polygon *self) {
    (void)out;
    ((Polygon *)self)->touches++;
    return OK;
}

WRAPPER(Polygon__touches)(uint64_t *out, const Polygon *self) {
    out[0] = self->touches;
    return OK;
}

WRAPPER(Polygon__drop)(Polygon *self) {
    if (self->drops) __atomic_add_fetch(&self->drops->drops, 1, __ATOMIC_RELAXED);
    unshare(self->drops);
    free(self->points);
    free(self->name);
    return OK;
}
