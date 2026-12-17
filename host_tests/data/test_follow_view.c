/* Host unit test: follow-view projection math (flight_map.c). */
#include "flight_map.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static int near(float a, float b) { return fabsf(a - b) < 0.01f; }

/* FC-26 (2026-12-17): follow-mode layer anchors. Rasters and samples fetched
 * around a follow anchor must line up with the home projection exactly, the
 * previous composite must hand over to the recentred one without moving any
 * geo point on screen, and recentring must leave no uncovered strip once the
 * fetch for the current view lands. */
static void anchor_tests(void)
{
    flight_map home, moved;
    float ae, an;
    assert(flight_map_init(&home, 32222600, -110974700, 250)); /* Tucson, 25 NM */

    /* (0, 0) is home itself. */
    assert(flight_map_offset(&home, 0, 0, &moved, &ae, &an));
    assert(ae == 0 && an == 0 && moved.latitude_e6 == home.latitude_e6 &&
           moved.longitude_e6 == home.longitude_e6 && moved.center_x == home.center_x);

    const float offsets[][2] = {{0.2f, 0}, {-1.7f, 0.9f}, {2.75f, 0.52f}, {-3.4f, -2.2f}, {6.0f, 4.0f}};
    for (unsigned k = 0; k < sizeof offsets / sizeof *offsets; ++k) {
        assert(flight_map_offset(&home, offsets[k][0], offsets[k][1], &moved, &ae, &an));
        /* Micro-degree rounding moves the anchor by far less than a pixel. */
        assert(fabsf(ae - offsets[k][0]) * 300 < 0.05f && fabsf(an - offsets[k][1]) * 300 < 0.05f);
        assert(moved.half_height == home.half_height && moved.radius_tenths_nm == 250);
        float be, bn;
        assert(flight_map_anchor_of(&home, &moved, &be, &bn) && be == ae && bn == an);
        /* Any geo point: projected against the anchored viewport, plus the
         * anchor, is exactly its home-relative position (sub-pixel). */
        for (int i = -4; i <= 4; ++i) {
            for (int j = -4; j <= 4; ++j) {
                double lat = 32.2226 + offsets[k][1] * 0.41 + i * 0.07;
                double lon = -110.9747 + offsets[k][0] * 0.49 + j * 0.09;
                float he, hn, me, mn;
                assert(flight_map_project(&home, lat, lon, &he, &hn));
                assert(flight_map_project(&moved, lat, lon, &me, &mn));
                assert(fabsf((me + ae) - he) * 300 < 0.05f && fabsf((mn + an) - hn) * 300 < 0.05f);
            }
        }
    }
    /* Different range or home: not placeable. */
    flight_map other;
    assert(flight_map_init(&other, 32222600, -110974700, 500));
    assert(!flight_map_anchor_of(&home, &other, &ae, &an));
    assert(flight_map_init(&other, 40641300, -73778100, 250));
    assert(!flight_map_anchor_of(&home, &other, &ae, &an));
    assert(!flight_map_offset(&home, NAN, 0, &moved, &ae, &an));
    assert(!flight_map_offset(&home, 17, 0, &moved, &ae, &an));
    assert(!flight_map_offset(NULL, 1, 0, &moved, &ae, &an));

    /* Anchor policy. */
    float a_e = 0, a_n = 0;
    assert(!flight_layer_anchor_update(true, 0.1f, 0.1f, 0.2f, false, &a_e, &a_n) && a_e == 0 && a_n == 0);
    assert(flight_layer_anchor_update(true, 0.5013f, -0.21f, 0.2f, false, &a_e, &a_n));
    assert(fabsf(a_e * 300 - roundf(a_e * 300)) < 1e-3f && fabsf(a_e - 0.5013f) * 300 <= 0.5f);
    float keep_e = a_e, keep_n = a_n;
    assert(!flight_layer_anchor_update(true, 0.65f, -0.3f, 0.2f, false, &a_e, &a_n) &&
           a_e == keep_e && a_n == keep_n); /* inside the threshold: no refetch */
    assert(flight_layer_anchor_update(true, 0.75f, -0.3f, 0.2f, false, &a_e, &a_n) && a_e != keep_e);
    /* exact: any whole-pixel drift recentres (rate limited by the caller). */
    keep_e = a_e;
    assert(flight_layer_anchor_update(true, a_e + 2 / 300.0f, a_n, 0.2f, true, &a_e, &a_n) && a_e != keep_e);
    assert(!flight_layer_anchor_update(true, a_e + 0.4f / 300.0f, a_n, 0.2f, true, &a_e, &a_n));
    assert(flight_layer_anchor_update(false, 0.75f, -0.3f, 0.2f, false, &a_e, &a_n) && a_e == 0 && a_n == 0);
    a_e = 1;
    assert(flight_layer_anchor_update(true, 0.05f, 0, 0.2f, false, &a_e, &a_n) && a_e == 0); /* back near home */
    /* Settled near home (inside the threshold): the exact recentre must not snap
     * back to (0, 0), or the uncovered strip would never clear. */
    a_e = a_n = 0;
    assert(!flight_layer_anchor_update(true, 0.1f, 0, 0.2f, false, &a_e, &a_n) && a_e == 0);
    assert(flight_layer_anchor_update(true, 0.1f, 0, 0.2f, true, &a_e, &a_n) && fabsf(a_e - 0.1f) < 1e-6f);
    assert(flight_view_anchor_gap(0.1f, 0, a_e, a_n) == 0);
    a_e = NAN;
    flight_layer_anchor_update(true, INFINITY, 0, 0.2f, false, &a_e, &a_n);
    assert(a_e == 0 && a_n == 0);

    /* Anchored shift: whole-pixel offset from the basemap shift, zero gap at its own anchor. */
    int dx, dy, bx, by;
    flight_view_layer_shift(1.37f, 0.42f, &bx, &by);
    flight_view_anchored_shift(1.37f, 0.42f, 0, 0, &dx, &dy);
    assert(dx == bx && dy == by);
    flight_view_anchored_shift(1.37f, 0.42f, 1.37f, 0.42f, &dx, &dy);
    assert(dx == 0 && dy == 0 && flight_view_anchor_gap(1.37f, 0.42f, 1.37f, 0.42f) == 0);
    assert(flight_view_anchor_gap(0.1f, 0, 0, 0) == 30 * 600);
    assert(flight_view_anchor_gap(0, 0.1f, 0, 0) == 30 * 1024);
    assert(flight_view_anchor_gap(5, 0, 0, 0) == 1024 * 600);

    /* Old -> new composite hand-over: a geo point keeps its screen pixel. Old
     * composite at anchor A, new at B, both for the same view V. */
    const float A[2] = {0.6f, 0.1f}, B[2] = {1.2f, 0.2f}, V[2] = {1.17f, 0.19f};
    int odx, ody, ndx, ndy;
    flight_view_anchored_shift(V[0], V[1], A[0], A[1], &odx, &ody);
    flight_view_anchored_shift(V[0], V[1], B[0], B[1], &ndx, &ndy);
    /* Composite pixel (px, py) shows home-relative point anchor + (px-512, 300-py)/300. */
    for (int px = 0; px < 1024; px += 97) {
        float ge = B[0] + (px - 512) / 300.0f, gn = B[1];
        float opx = (ge - A[0]) * 300 + 512; /* same point in the old composite */
        /* Screen x via the old composite == via the new composite (to rounding). */
        assert(fabsf((opx + odx) - (px + ndx)) <= 1.0f);
        (void)gn;
    }

    /* Coverage through a follow: the view eases toward a plane that moves every
     * second; a recentred composite lands LATENCY frames after it is requested.
     * The strip left uncovered is bounded by the threshold plus the motion during
     * the fetch, and is zero once the plane stops and the last fetch lands. */
    enum { FPS = 30, LATENCY = 45 };
    float view_e = 0, view_n = 0, anchor_e = 0, anchor_n = 0, shown_e = 0, shown_n = 0;
    float pending_e = 0, pending_n = 0;
    int pending_at = -1, changed_at = 0;
    unsigned worst = 0;
    for (int f = 0; f < 60 * FPS; ++f) {
        const int step = f / FPS;
        const float t = step < 20 ? step / 20.0f : 1.0f; /* plane stops after 20 s */
        const float plane_e = 3.0f * t, plane_n = 0.6f * t;
        view_e += (plane_e - view_e) * 0.16f;
        view_n += (plane_n - view_n) * 0.16f;
        const bool exact = f - changed_at >= FLIGHT_LAYER_EXACT_S * FPS;
        if (flight_layer_anchor_update(true, view_e, view_n, FLIGHT_LAYER_RECENTER_RADII, exact,
                                       &anchor_e, &anchor_n))
            changed_at = f;
        if (pending_at < 0 && (anchor_e != shown_e || anchor_n != shown_n)) {
            pending_e = anchor_e;
            pending_n = anchor_n;
            pending_at = f + LATENCY;
        }
        if (pending_at >= 0 && f >= pending_at) {
            shown_e = pending_e;
            shown_n = pending_n;
            pending_at = -1;
        }
        unsigned gap = flight_view_anchor_gap(view_e, view_n, shown_e, shown_n);
        if (gap > worst) worst = gap;
    }
    /* Settled: recentred exactly on the stopped plane's view, nothing uncovered. */
    assert(pending_at < 0 && flight_view_anchor_gap(view_e, view_n, shown_e, shown_n) == 0);
    assert(worst < 1024 * 600 / 4); /* never more than a quarter screen while moving */
    printf("anchor coverage: worst moving gap %u px, settled gap 0\n", worst);
    puts("follow layer anchor tests passed");
}

int main(void)
{
    anchor_tests();
    float x, y, e, n;
    /* Home view: home is the screen centre, 1 radius unit = 300 px. */
    flight_view_project(0, 0, 0, 0, &x, &y);
    assert(near(x, 512) && near(y, 300));
    flight_view_project(1, 1, 0, 0, &x, &y);
    assert(near(x, 812) && near(y, 0));
    flight_view_project(-1, -1, 0, 0, &x, &y);
    assert(near(x, 212) && near(y, 600));

    /* Following a plane at (2.5, 0.5): the plane is centred, home moves off to the left. */
    flight_view_project(2.5f, 0.5f, 2.5f, 0.5f, &x, &y);
    assert(near(x, 512) && near(y, 300));
    flight_view_project(0, 0, 2.5f, 0.5f, &x, &y);
    assert(near(x, 512 - 750) && near(y, 450));

    /* Relative geometry is preserved: two points keep their pixel distance and direction. */
    float ax, ay, bx, by;
    flight_view_project(0.2f, 0.1f, 1.3f, -0.4f, &ax, &ay);
    flight_view_project(0.6f, -0.2f, 1.3f, -0.4f, &bx, &by);
    assert(near(bx - ax, 120) && near(by - ay, 90));

    /* Inverse round trip. */
    flight_view_project(0.37f, -0.81f, 1.9f, 0.3f, &x, &y);
    flight_view_unproject(x, y, 1.9f, 0.3f, &e, &n);
    assert(near(e, 0.37f) && near(n, -0.81f));

    /* Layer images shift opposite to the view centre, in whole pixels. */
    int dx, dy;
    flight_view_layer_shift(0, 0, &dx, &dy);
    assert(dx == 0 && dy == 0);
    flight_view_layer_shift(1.0f, 0.5f, &dx, &dy);
    assert(dx == -300 && dy == 150);
    flight_view_layer_shift(-0.333f, -0.001f, &dx, &dy);
    assert(dx == 100 && dy == 0);
    flight_view_layer_shift(NAN, INFINITY, &dx, &dy);
    assert(dx == 0 && dy == 0);
    /* A home-anchored point drawn with the shift lands where the projection puts it. */
    flight_view_layer_shift(1.0f, 0.5f, &dx, &dy);
    flight_view_project(0, 0, 1.0f, 0.5f, &x, &y);
    assert(near(x, 512 + dx) && near(y, 300 + dy));

    /* Clamp: small offsets unchanged; large ones limited to limit_radii along the same bearing. */
    e = 0.3f; n = 0.2f;
    flight_view_clamp(&e, &n, 1.5f, 250, 60);
    assert(near(e, 0.3f) && near(n, 0.2f));
    e = 3.0f; n = 4.0f;
    flight_view_clamp(&e, &n, 1.0f, 0, 0);
    assert(near(e, 0.6f) && near(n, 0.8f));
    /* Fetch bound: 25 NM radius, traffic fetched to 60 NM; corner is ~1.98 radii. */
    e = 10.0f; n = 0;
    flight_view_clamp(&e, &n, 100.0f, 250, 60);
    assert(e < 10.0f && near(e, 60.0f / 25.0f - sqrtf(1.7066667f * 1.7066667f + 1.0f)));
    /* Fetch smaller than the screen: no pan. */
    e = 1.0f; n = 1.0f;
    flight_view_clamp(&e, &n, 100.0f, 1000, 5);
    assert(near(e, 0) && near(n, 0));
    e = NAN; n = 1;
    flight_view_clamp(&e, &n, 1.0f, 250, 60);
    assert(e == 0 && n == 0);

    puts("follow view projection: PASS");
    return 0;
}
