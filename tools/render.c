/* ANetCHECKERS -- the pieces and the boards, rendered: a little ray marcher.
 * Every shape is ours.
 *
 *   render piece TYPE COLOR SIZE OUT       one piece, seen from the front (PAM with alpha)
 *   render board W H OUT                   the playing board from straight above (368 x 368 units)
 *   render title W H OUT                   the set on its table
 *   render scene W H OUT                   the end of a game, for the sign-off
 *
 * TYPE: 0 man, 1 king; COLOR: r or b
 * cc -O3 -march=native -fopenmp -o render render.c -lm */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { float x, y, z; } V;
static V v(float x, float y, float z) { V r = { x, y, z }; return r; }
static V add(V a, V b) { return v(a.x + b.x, a.y + b.y, a.z + b.z); }
static V sub(V a, V b) { return v(a.x - b.x, a.y - b.y, a.z - b.z); }
static V mul(V a, float k) { return v(a.x * k, a.y * k, a.z * k); }
static V had(V a, V b) { return v(a.x * b.x, a.y * b.y, a.z * b.z); }
static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V norm(V a) { return mul(a, 1 / sqrtf(dot(a, a) + 1e-20f)); }
static V cross(V a, V b) { return v(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static V mix(V a, V b, float t) { return add(mul(a, 1 - t), mul(b, t)); }
static float cl(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float sm(float a, float b, float x) { x = cl((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }

/* ---- shapes: a board square is 1 wide ---- */
enum { MAN, KING, KINDS };
typedef struct { float r, y; } P2;
static const float TALL[KINDS] = { .20f, .40f };
/* half of a disc, cut through the middle: a rounded edge, a ring, a groove and a shallow dish */
static const P2 DISC[] = { { 0, 0 }, { .385f, 0 }, { .412f, .012f }, { .425f, .035f }, { .425f, .125f }, { .412f, .152f }, { .388f, .165f }, { .345f, .165f }, { .330f, .148f }, { .305f, .148f }, { .290f, .165f }, { .262f, .165f }, { .240f, .140f }, { 0, .140f } };
static const P2 CROWN[] = { { -.150f, -.105f }, { .150f, -.105f }, { .185f, .085f }, { .085f, .000f }, { 0, .135f }, { -.085f, .000f }, { -.185f, .085f } };
#define GR 400
#define GY 200
static float lathe[GY][GR];
static float seg(float px, float py, float ax, float ay, float bx, float by)
{
    float dx = bx - ax, dy = by - ay, t = cl(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy + 1e-12f), 0, 1);
    return hypotf(px - ax - t * dx, py - ay - t * dy);
}
static float poly(const P2 *p, int n, float x, float y)
{
    float d = 9; int i, in = 0;
    for (i = 0; i < n; i++) { P2 a = p[i], b = p[(i + 1) % n]; d = fminf(d, seg(x, y, a.r, a.y, b.r, b.y)); if ((a.y > y) != (b.y > y) && x < (b.r - a.r) * (y - a.y) / (b.y - a.y) + a.r) in = !in; }
    return in ? -d : d;
}
static float ball(V p, V c, float r) { V d = sub(p, c); return sqrtf(dot(d, d)) - r; }
static float smin(float a, float b, float k) { float h = fmaxf(k - fabsf(a - b), 0) / k; return fminf(a, b) - h * h * k * .25f; }
static void shapes(void)
{
    int i, j;
    #pragma omp parallel for private(i)
    for (j = 0; j < GY; j++) for (i = 0; i < GR; i++) lathe[j][i] = poly(DISC, sizeof DISC / sizeof *DISC, i * .6f / (GR - 1), -.1f + j * .5f / (GY - 1));
}
static float disc(V p)
{
    float r = hypotf(p.x, p.z), a, b, fa, fb, over = 0, d, t; int i, j;
    a = r / .6f * (GR - 1); b = (p.y + .1f) / .5f * (GY - 1);
    if (r > .59f) { over = r - .59f; a = .59f / .6f * (GR - 1); }
    if (b < 0) { over += -b * .5f / (GY - 1); b = 0; } if (b > GY - 1.01f) { over += (b - GY + 1.01f) * .5f / (GY - 1); b = GY - 1.01f; }
    i = (int)a; j = (int)b; fa = a - i; fb = b - j;
    d = over + (lathe[j][i] * (1 - fa) + lathe[j][i + 1] * fa) * (1 - fb) + (lathe[j + 1][i] * (1 - fa) + lathe[j + 1][i + 1] * fa) * fb;
    t = atan2f(p.z, p.x) * 36 / 6.2831853f; t = (t - roundf(t)) * 6.2831853f * .425f / 36;       /* the ribs around the edge */
    return fmaxf(d - .004f, -(hypotf(r - .432f, t) - .017f)) * .9f;
}
static float crown(V p)                         /* lying on top, its points away from us */
{
    float d = poly(CROWN, sizeof CROWN / sizeof *CROWN, p.x, -p.z - .01f), h = fabsf(p.y - .150f) - .018f, q = d - .012f; int i;
    q = sqrtf(powf(fmaxf(q + .012f, 0), 2) + powf(fmaxf(h + .012f, 0), 2)) + fminf(fmaxf(q, h), 0) - .012f;
    for (i = 0; i < 3; i++) q = fminf(q, ball(p, v(CROWN[2 + i * 2].r, .165f, -CROWN[2 + i * 2].y - .01f), .034f));
    return q;
}
static float shape(int k, V p)              /* one piece lying at the origin */
{
    if (k == MAN) return disc(p);
    return fminf(disc(p), fminf(disc(v(p.x, p.y - .172f, p.z)), crown(v(p.x, p.y - .172f, p.z))));
}

/* ---- wood and stone ---- */
static float h3(int x, int y, int z) { unsigned n = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)z * 2147483647u; n = (n ^ n >> 13) * 1274126177u; return ((n ^ n >> 16) & 0xffffff) / 16777215.f; }
static float noise(V p) { int x = (int)floorf(p.x), y = (int)floorf(p.y), z = (int)floorf(p.z), i; float fx = p.x - x, fy = p.y - y, fz = p.z - z, r = 0; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz); for (i = 0; i < 8; i++) r += h3(x + (i & 1), y + (i >> 1 & 1), z + (i >> 2)) * (i & 1 ? fx : 1 - fx) * (i & 2 ? fy : 1 - fy) * (i & 4 ? fz : 1 - fz); return r; }
static float fbm(V p) { return noise(p) * .5f + noise(mul(p, 2.1f)) * .3f + noise(mul(p, 4.3f)) * .2f; }
static V wood(V p, V dark, V light, float along, int seed)          /* grain runs along x */
{
    V q = v(p.x * along + seed * 7.3f, p.y * 3 + seed * 3.1f, p.z);
    float w = fbm(v(q.x * .55f, q.y, q.z * 2.2f)), ring = (p.z * 5 + w * 6 + seed * 1.7f), s = .5f + .5f * sinf(ring * 6.2831853f * .55f), fine = noise(v(q.x * 2.5f, q.y * 9, q.z * 60));
    return mul(mix(dark, light, cl(.30f + .5f * s * (.55f + .45f * w) + .2f * w, 0, 1)), .90f + .16f * fine);
}
static V square(int f, int r, V p)
{
    int light = !((f + r) & 1), seed = f * 13 + r * 29 + 3;
    return light ? wood(p, v(.40f, .225f, .095f), v(.62f, .40f, .20f), .8f, seed) : wood(p, v(.020f, .058f, .030f), v(.050f, .125f, .062f), .8f, seed);
}

/* ---- the scene ---- */
typedef struct { int k, red; float x, z, turn, y, lean; } Man;
static Man men[40]; static int nmen;
static int g_board;                         /* is there one, or only the piece? */
static int ortho;
static V at(const Man *m, V p)
{
    float c = cosf(m->turn), n = sinf(m->turn), a = cosf(m->lean), b = sinf(m->lean); V q;
    p.x -= m->x; p.z -= m->z; p.y -= m->y;
    q = v(p.x * c + p.z * n, p.y, p.z * c - p.x * n);
    return m->lean ? v(q.x * a + q.y * b, q.y * a - q.x * b, q.z) : q;
}
static float world(V p, int *who, V ro, V rd)
{
    float d = 1e9f; int i;
    (void)ro; (void)rd;
    for (i = 0; i < nmen; i++) {
        float bx = p.x - men[i].x, bz = p.z - men[i].z, b, e;
        b = men[i].lean ? hypotf(hypotf(bx, bz), p.y - men[i].y) - .7f : fmaxf(hypotf(bx, bz) - .46f, fmaxf(p.y - men[i].y - TALL[men[i].k], men[i].y - .02f - p.y));
        if (b > .06f) { if (b < d) d = b; continue; }
        e = shape(men[i].k, at(&men[i], p));
        if (e < d) { d = e; if (who) *who = i; }
    }
    return d;
}
static float mindist(V p) { return world(p, NULL, p, p); }
static float march(V o, V d, float far, int *who)
{
    float t = .001f; int i;
    for (i = 0; i < 220 && t < far; i++) { int w = -1; float h = world(add(o, mul(d, t)), &w, o, d); if (h < .0009f && w >= 0) { *who = w; return t; } t += fmaxf(h * .92f, .0008f); }
    return far + 1;
}
static float shadow(V o, V d, float far, float k)
{
    float t = .02f, s = 1; int i;
    for (i = 0; i < 260 && t < far; i++) { float h = mindist(add(o, mul(d, t))); if (h < .001f) return 0; s = fminf(s, k * h / t); t += cl(h * .55f, .008f, .3f); if (o.y + d.y * t > 2.2f) break; }
    return cl(s, 0, 1);
}
static float occl(V p, V n)
{
    float o = 0, w = 1; int i;
    for (i = 1; i <= 5; i++) { float h = .055f * i, d = mindist(add(p, mul(n, h))); if (g_board && p.y + n.y * h < d) d = p.y + n.y * h; o += (h - fminf(d, h)) * w; w *= .72f; }
    return cl(1 - 2.3f * o, 0, 1);
}
static V KEYL, FILL;
static V sky(V d)                           /* what polished wood mirrors: a dim room with a window */
{
    float up = d.y * .5f + .5f, win = sm(.82f, .95f, dot(d, KEYL)); 
    float bar = win * (.55f + .45f * sm(.02f, .035f, fabsf(d.x - KEYL.x))) ;
    return add(mix(v(.05f, .035f, .03f), v(.20f, .19f, .22f), up), mul(v(1.9f, 1.65f, 1.3f), bar));
}
static V trace(V o, V d, int deep, float *alpha);
static V lit(V p, V n, V d, V base, float gloss, float shine, int deep, V seen)
{
    float k = fmaxf(dot(n, KEYL), 0), f = fmaxf(dot(n, FILL), 0), s = k > 0 ? shadow(add(p, mul(n, .006f)), KEYL, 7, 9) : 0, a = occl(p, n), fr = powf(1 - fmaxf(-dot(n, d), 0), 4);
    V h = norm(sub(KEYL, d)), c = had(base, add(mul(v(1.55f, 1.40f, 1.16f), k * s), add(mul(v(.26f, .30f, .42f), f * a), mul(v(.30f, .27f, .27f), a * (.6f + .4f * n.y)))));
    c = add(c, mul(v(1, .93f, .8f), powf(fmaxf(dot(n, h), 0), shine) * gloss * s * 1.6f));
    if (deep >= 0) c = add(c, mul(seen, (.05f + .5f * fr) * gloss * 1.4f));
    return c;
}
static V trace(V o, V d, int deep, float *alpha)
{
    int who = -1; float far = 26, t = march(o, d, far, &who), g = 1e9f; V refl = v(0, 0, 0);
    if (g_board && d.y < -1e-4f) g = -o.y / d.y;
    if (alpha) *alpha = 1;
    if (t < g && t <= far) {
        V p = add(o, mul(d, t)), n, b, q; float e = .0012f; const Man *m = &men[who];
        n = norm(v(mindist(v(p.x + e, p.y, p.z)) - mindist(v(p.x - e, p.y, p.z)), mindist(v(p.x, p.y + e, p.z)) - mindist(v(p.x, p.y - e, p.z)), mindist(v(p.x, p.y, p.z + e)) - mindist(v(p.x, p.y, p.z - e))));
        q = at(m, p);
        b = m->red ? wood(v(q.x * .8f, q.y, q.z * .8f), v(.42f, .020f, .012f), v(.70f, .060f, .030f), 1.1f, who * 5 + 2) : wood(v(q.x * .8f, q.y, q.z * .8f), v(.016f, .015f, .018f), v(.050f, .046f, .052f), 1.1f, who * 5 + 1);
        { float y = q.y - (m->k == KING && q.y > .172f ? .172f : 0), rr = hypotf(q.x, q.z); if (y > .142f && y < .156f && rr > .30f && rr < .335f) b = mul(b, .55f); }
        if (m->k == KING && crown(v(q.x, q.y - .172f, q.z)) < .003f) { b = v(.95f, .58f, .13f); refl = mul(sky(sub(d, mul(n, 2 * dot(d, n)))), 2.2f); return lit(p, n, d, b, 1.1f, 40, deep, refl); }
        refl = sky(sub(d, mul(n, 2 * dot(d, n))));
        return lit(p, n, d, b, m->red ? .55f : .85f, m->red ? 50 : 60, deep, refl);
    }
    if (g < far) {
        V p = add(o, mul(d, g)), n = v(0, 1, 0), b; float X = p.x + 4, Z = p.z + 4, gloss = .5f; int f = (int)floorf(X), r = (int)floorf(Z);
        if (X >= 0 && X < 8 && Z >= 0 && Z < 8) b = square(f, r, v(X - f + f * 3.7f, 0, Z - r + r * 1.9f));
        else {
            float e = fmaxf(fabsf(p.x), fabsf(p.z)) - 4;
            if (e < .045f) b = v(.42f, .28f, .10f);                                        /* a line of brass-colored maple */
            else if (e < .55f) { int side = fabsf(p.x) > fabsf(p.z); b = wood(side ? v(p.z, 0, p.x) : v(p.x, 0, p.z), v(.035f, .012f, .007f), v(.095f, .034f, .016f), .6f, side ? 71 : 72); if (e > .48f) n = norm(side ? v(p.x > 0 ? 1.2f : -1.2f, 1, 0) : v(0, 1, p.z > 0 ? 1.2f : -1.2f)); }
            else { b = mul(wood(v(p.x * .5f, 0, p.z * .5f), v(.030f, .016f, .011f), v(.07f, .036f, .022f), .5f, 90), .8f); gloss = .3f; b = mul(b, .35f + .65f * sm(.5f, .95f, e)); }
        }
        if (deep > 0) { V rd = v(d.x, -d.y, d.z); refl = trace(add(p, v(0, .003f, 0)), rd, 0, NULL); }
        { V c = lit(p, n, d, b, gloss, 90, deep, refl); float fog = sm(8, 24, g); return mix(c, v(.012f, .009f, .011f), fog); }
    }
    if (alpha) *alpha = 0;
    return deep > 0 ? mul(sky(d), .10f) : sky(d);
}
static float tone(float x) { x = x < 0 ? 0 : x; x = x * (2.51f * x + .03f) / (x * (2.43f * x + .59f) + .14f); x = cl(x, 0, 1); return x <= .0031308f ? 12.92f * x : 1.055f * powf(x, 1 / 2.4f) - .055f; }
static void put(int k, int red, float x, float z, float y, float turn, float lean) { Man *m = &men[nmen++]; m->k = k; m->red = red; m->x = x; m->z = z; m->y = y; m->turn = turn; m->lean = lean; }
static void place(const char *rows[8])
{
    int r, f;
    for (r = 0; r < 8; r++) for (f = 0; f < 8; f++) { char c = rows[r][f]; if (c != '.') put(c == 'R' || c == 'B', c == 'r' || c == 'R', f - 3.5f + .05f * (h3(f, r, 1) - .5f), r - 3.5f + .05f * (h3(f, r, 2) - .5f), 0, c == 'R' || c == 'B' ? 0 : h3(f, r, 3) * 6, 0); }
}
int main(int c, char **a)
{
    int W, H, x, y, ss = 4; V eye, look, F, R, U; float zoom, *px; FILE *f; const char *out = a[c - 1], *what = c > 1 ? a[1] : "";
    if (c < 5) return 2;
    KEYL = norm(v(-.55f, .95f, .50f)); FILL = norm(v(.8f, .35f, .55f));
    shapes();
    if (!strcmp(what, "piece")) {
        int k = atoi(a[2]);
        W = H = atoi(a[4]); ortho = 1; ss = 5; put(k, a[3][0] == 'r', 0, 0, 0, 0, 0);
        KEYL = norm(v(-.6f, 1.0f, .35f)); FILL = norm(v(.9f, .35f, .5f));
        look = v(0, k == KING ? .175f : .09f, 0); eye = add(look, v(0, 4.4f, 2.55f)); zoom = 1.0f;
    } else if (!strcmp(what, "board")) {
        W = atoi(a[2]); H = atoi(a[3]); ortho = 2; g_board = 1; KEYL = norm(v(-.5f, 1.2f, -.4f)); look = v(0, 0, 0); eye = v(0, 9, .0001f); zoom = 368 / 42.f;
    } else if (!strcmp(what, "title")) {
        static const char *B[8] = { ".b.b...b", "b.b...b.", "...b.b..", "..b...r.", ".r...b..", "r...r...", ".r.r...r", "r.r...r." };
        W = atoi(a[2]); H = atoi(a[3]); ss = 3; g_board = 1; place(B); put(KING, 1, -1.5f, .5f, 0, .15f, 0); put(KING, 0, 1.5f, .5f, 0, -.1f, 0);
        eye = v(-.25f, 2.05f, 5.0f); look = v(0, .74f, 0); zoom = .40f; KEYL = norm(v(-.75f, .62f, .10f));
    } else {
        static const char *B[8] = { "........", "........", ".....R..", "........", "...R....", "........", "........", "........" };
        W = atoi(a[2]); H = atoi(a[3]); ss = 3; g_board = 1; place(B);
        { int n; for (n = 0; n < 7; n++) put(MAN, 0, 2.55f + .03f * (float)(n % 3), 1.45f - .03f * (float)(n % 2), n * .171f, (float)n, 0); for (n = 0; n < 4; n++) put(MAN, 0, 3.45f - .02f * (float)(n % 3), .75f, n * .171f, (float)n * 2, 0); }
        put(MAN, 0, 1.72f, 1.75f, .115f, .5f, -.42f); put(MAN, 0, 1.35f, 1.95f, .0f, .2f, 0);
        eye = v(-.4f, 1.9f, 4.6f); look = v(.75f, .62f, 0); zoom = .40f; KEYL = norm(v(-.75f, .62f, .32f));
    }
    F = norm(sub(look, eye)); R = norm(cross(F, ortho == 2 ? v(0, 0, -1) : v(0, 1, 0))); U = cross(R, F);
    px = malloc(sizeof(float) * 4 * (size_t)W * H);
    #pragma omp parallel for schedule(dynamic, 2) private(x)
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
        float s[4] = { 0 }; int i, j;
        for (j = 0; j < ss; j++) for (i = 0; i < ss; i++) {
            float ux = ((x + (i + .5f) / ss) / W - .5f) * (ortho ? 1 : (float)W / (H * 1.0f)), uy = .5f - (y + (j + .5f) / ss) / H, al; V col, o, d;
            if (ortho) { o = add(eye, add(mul(R, ux * zoom), mul(U, uy * zoom))); d = F; } else { o = eye; d = norm(add(F, add(mul(R, ux * zoom * 1.5f), mul(U, uy * zoom * 1.5f)))); }
            col = trace(o, d, ortho ? 0 : 1, &al);
            s[0] += tone(col.x) * al; s[1] += tone(col.y) * al; s[2] += tone(col.z) * al; s[3] += al;
        }
        for (i = 0; i < 3; i++) px[(y * W + x) * 4 + i] = s[3] > 0 ? s[i] / s[3] : 0;
        px[(y * W + x) * 4 + 3] = s[3] / (ss * ss);
    }
    f = fopen(out, "wb"); fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", W, H);
    for (x = 0; x < W * H * 4; x++) fputc((int)(cl(px[x], 0, 1) * 255 + .5f), f);
    fclose(f); return 0;
}
