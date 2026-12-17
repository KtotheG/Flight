/* Host unit test: follow-view projection math (flight_map.c). */
#include "flight_map.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static int near(float a, float b) { return fabsf(a - b) < 0.01f; }

int main(void)
{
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
