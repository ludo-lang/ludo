/* The checker's reject side for band 1's rules (#143). reference.ludo is
   well-formed by construction, so it witnesses no MUST-reject clause; #149
   grows the corpus, and these are the cases the band itself introduced. */
#include "ludo_arena.h"
#include "ludo_frontend.h"
#include "test.h"
#include "test_program.h"

#include <string.h>
#include <time.h>

static const char prelude[] = "type Rock = struct\n"
                              "  radius: f32 = 4.0\n"
                              "end\n"
                              "type Shape = enum\n"
                              "  point\n"
                              "  circle(f32)\n"
                              "end\n"
                              "type Id = distinct u32\n";

static bool any_pending(const ludo_checked_program *checked) {
    const ludo_ast *ast = &checked->file->ast;
    for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
         it = ast->nodes[it].next_sibling) {
        if (checked->facts[it].state == LUDO_CHECK_PENDING) {
            return true;
        }
    }
    return false;
}

/* What a caller wants beside the first diagnostic. */
typedef enum { FIRST, WHOLE, ONLY } wanted;

/* The first check diagnostic's code, or "" for a clean file, or "pending" for
   a clean one that a caller wanted checked WHOLE and was not, or "more-errors"
   for a file that has a second one where the first was to be the ONLY one. */
static const char *verdict(const char *body, wanted want, char *buffer, size_t capacity) {
    ludo_session *session = NULL;
    const ludo_parsed_file *file = NULL;
    const ludo_checked_program *checked = NULL;
    const char *code = "host-failure";
    size_t prelude_length = sizeof prelude - 1;
    size_t length = prelude_length + strlen(body);
    if (length + 1 > capacity) {
        return code;
    }
    memcpy(buffer, prelude, prelude_length);
    memcpy(buffer + prelude_length, body, strlen(body) + 1);
    if (ludo_session_create(&session) == LUDO_FRONTEND_OK &&
        ludo_parse_file(session, "case.ludo", buffer, length, &file) == LUDO_FRONTEND_OK &&
        ludo_check_program(session, file, &checked) == LUDO_FRONTEND_OK) {
        code = file->diagnostic_count != 0                     ? "parse-error"
               : want == ONLY && checked->diagnostic_count > 1 ? "more-errors"
               : checked->diagnostic_count != 0                ? checked->diagnostics[0].code
               : want == WHOLE && any_pending(checked)         ? "pending"
                                                               : "";
    }
    ludo_session_destroy(session);
    return code;
}

static void expect_verdict(const char *body, wanted want, const char *code) {
    char buffer[4096];
    const char *got = verdict(body, want, buffer, sizeof buffer);
    if (strcmp(got, code) != 0) {
        (void)fprintf(stderr, "expected '%s', got '%s' for:\n%s\n", code, got, body);
    }
    LUDO_CHECK(strcmp(got, code) == 0);
}

static void expect(const char *body, const char *code) { expect_verdict(body, FIRST, code); }

static void expect_whole(const char *body, const char *code) { expect_verdict(body, WHOLE, code); }

static void expect_only(const char *body, const char *code) { expect_verdict(body, ONLY, code); }

/* Band 2 (#144): interfaces, bounded generics and the failure line. */

#define RANKED                                                                                     \
    "type Ranked[T] = interface\n  fn rank(v: T) -> f32\nend\n"                                    \
    "fn rank(v: Rock) -> f32\n  v.radius\nend\n"
#define BEST                                                                                       \
    "fn best[T: Ranked[T]](xs: []T) -> f32\n  r: f32 = 0.0\n  for x in xs do\n"                    \
    "    r = rank(x)\n  end\n  r\nend\n"
#define BEST_OF(constraint)                                                                        \
    RANKED "fn best[T: " constraint "](xs: []T) -> f32\n  for x in xs do\n    r := rank(x)\n"      \
           "    return r\n  end\n  return 0.0\nend\n"                                              \
           "fn f(xs: []Rock) -> f32\n  best(xs)\nend\n"
#define FOUR(p, n) p n "0, " p n "1, " p n "2, " p n "3"
#define SIXTEEN(p) FOUR(p, "0") ", " FOUR(p, "1") ", " FOUR(p, "2") ", " FOUR(p, "3")
#define FOUR_OF(t) t ", " t ", " t ", " t
#define SIXTEEN_OF(t) FOUR_OF(t) ", " FOUR_OF(t) ", " FOUR_OF(t) ", " FOUR_OF(t)
#define ERR "type Err = enum\n  bad\n  worse(i32)\nend\n"
#define COUNT "fn g(n: i32) -> i32 rescue Err\n  return Err.bad if n < 0\n  n\nend\n"

static void check_band2(void) {
    /* ch2 6.7.3: an impl is discharged by name and signature. */
    expect(RANKED "impl Rock: Ranked[Rock]\n" BEST "fn f(xs: []Rock) -> f32\n  best(xs)\nend\n",
           "");
    expect("type Ranked[T] = interface\n  fn rank(v: T) -> f32\nend\nimpl Rock: Ranked[Rock]\n",
           "bootstrap:check-unsatisfied");
    expect("type Ranked[T] = interface\n  fn rank(v: T) -> f32\nend\n"
           "fn rank(v: Rock) -> i32\n  1\nend\nimpl Rock: Ranked[Rock]\n",
           "bootstrap:check-unsatisfied");
    expect(RANKED "impl Rock: Ranked\n", "bootstrap:check-arity");
    /* #161: a constraint with the wrong number of arguments resolves no member
       call. It is the one mistake reported, in the body and at a caller. */
    expect_only(BEST_OF("Ranked"), "bootstrap:check-arity");
    expect_only(BEST_OF("Ranked[T, T]"), "bootstrap:check-arity");
    /* More arguments than the checker holds are not built, in a body or an impl. */
    expect_whole("type Many[" SIXTEEN("A") ", Z] = interface\n  fn rank(v: Z) -> f32\nend\n"
                                           "fn f[T: Many[" SIXTEEN_OF(
                                               "T") ", T]](x: T) -> f32\n  rank(x)\nend\n",
                 "pending");
    expect_whole("type Many[" SIXTEEN("A") ", Z] = interface\n  fn rank(v: Z) -> f32\nend\n"
                                           "fn rank(v: Rock) -> f32\n  v.radius\nend\n"
                                           "impl Rock: Many[" SIXTEEN_OF("Rock") ", Rock]\n",
                 "pending");
    expect(RANKED "impl Rock: Ranked[Rock]\nimpl Rock: Ranked[Rock]\n",
           "bootstrap:check-duplicate");
    expect(RANKED "impl f32: Ranked[f32]\n", "bootstrap:check-orphan-impl");
    expect("impl Rock: Shape\n", "bootstrap:check-not-an-interface");

    /* ch2 5.4: satisfaction is declared, never structural -- rank exists
       but nothing says Rock is Ranked. */
    expect(RANKED BEST "fn f(xs: []Rock) -> f32\n  best(xs)\nend\n", "bootstrap:check-unsatisfied");

    /* ch2 6.4: an interface is a constraint only. */
    expect(RANKED "fn f(r: Ranked[Rock])\nend\n", "bootstrap:check-interface-as-type");
    expect("type Marker = interface\nend\nfn f(m: Marker)\nend\n",
           "bootstrap:check-interface-as-type");

    /* ch2 5.5.1: a member shadows the module's name, and two constraints
       providing it are ambiguous. */
    expect(RANKED "type Sized[T] = interface\n  fn rank(v: T) -> f32\nend\n"
                  "fn both[T: Ranked[T] + Sized[T]](x: T) -> f32\n  rank(x)\nend\n",
           "bootstrap:check-ambiguous-member");

    /* ch2 10.6, 10.6.0a: a bare rescue needs exactly one named error set. */
    expect(ERR COUNT "fn h(n: i32) -> i32 rescue\n  g(n) rescue return\nend\n", "");
    expect(ERR "fn h(n: i32) -> i32 rescue\n  n\nend\n", "bootstrap:check-no-error-set");
    expect(ERR COUNT "type Other = enum\n  x\nend\n"
                     "fn k() -> i32 rescue Other\n  1\nend\nfn h() -> i32 rescue\n  1\nend\n",
           "bootstrap:check-ambiguous-error-set");
    expect("fn h() -> i32 rescue Rock\n  1\nend\n", "bootstrap:check-not-an-error-set");
    expect(ERR "fn h() -> Err rescue Err\n  Err.bad\nend\n", "bootstrap:check-ambiguous-fallible");

    /* ch2 10.8-10.13: the tails, and each word handling one thing. */
    expect(ERR COUNT "fn h(n: i32) -> i32\n  g(n) rescue 0\nend\n", "");
    expect(ERR COUNT "fn h(n: i32) -> i32\n  g(n) rescue 0.5\nend\n", "bootstrap:check-mismatch");
    expect(ERR COUNT "fn h(n: i32) -> i32\n  g(n) rescue return\nend\n",
           "bootstrap:check-propagation");
    expect(ERR COUNT "type Other = enum\n  x\nend\n"
                     "fn h(n: i32) -> i32 rescue Other\n  g(n) rescue return\nend\n",
           "bootstrap:check-error-set-mismatch");
    expect(ERR COUNT
           "fn h(n: i32) -> i32\n  m := g(n) rescue e then\n    return 0\n  end\n  m\nend\n",
           "");
    expect(ERR COUNT
           "fn h(n: i32) -> i32\n  k: i32 = 0\n  m := g(n) rescue e then\n    k += 1\n  end\n"
           "  m\nend\n",
           "bootstrap:check-handler-falls-through");
    expect("fn h(n: i32) -> i32\n  n rescue 0\nend\n", "bootstrap:check-not-fallible");
    expect("fn h(n: ?i32) -> i32\n  n rescue 0\nend\n", "bootstrap:check-rescue-on-optional");
    expect(ERR COUNT "fn h(n: i32) -> i32\n  g(n) or 0\nend\n", "bootstrap:check-or-on-fallible");

    /* ch2 10.11: must-use, discharged by one token. */
    expect(ERR COUNT "fn h(n: i32)\n  g(n)\nend\n", "bootstrap:check-unused-fallible");
    expect(ERR COUNT "fn h(n: i32)\n  g(n)\n  _ = n\nend\n", "bootstrap:check-unused-fallible");
    expect(ERR COUNT "fn h(n: i32)\n  _ = g(n)\nend\n", "");

    /* ch2 10.6.1: the returned value's static type picks the side. */
    expect(ERR "fn h(n: i32) -> i32 rescue Err\n  return Err.worse(n) if n < 0\n  n\nend\n", "");
    expect(ERR "fn h(n: i32) -> i32 rescue Err\n  return true\nend\n", "bootstrap:check-mismatch");
}

/* The accept side of the rejections tests/reject/ witnesses (#149): the nearest
   legal program to each, and what one check must not say about another's. */
static void check_accepts(void) {
    /* ch2 14.1: an indirection ends the chain, and so does a signature. */
    expect("type Node = struct\n  children: List[Node]\n  visit: fn(Node) -> ?Node\nend\n", "");
    expect("type A = struct\n  b: ?Rock\n  c: Rock\nend\ntype B = struct\n  a: A\nend\n", "");
    /* ch4 12.9: the fold agrees with the evaluator at the edges. */
    expect("const A: u8 = 255 - 0\nconst B: u8 = ~A\nconst C: i32 = -(1 - 3) % 2\n"
           "const D: u32 = 1 << 31\nconst E: i64 = -9223372036854775807 - 1\n",
           "");
    expect("const A: u8 = 1 << 8\n", "bootstrap:check-constant-overflow");
    expect("const A: i32 = 1 << 32\n", "bootstrap:check-constant-overflow");
    /* ch2 8.3.1: a constant drops the same bits. */
    expect("const A: i32 = 1 << 31\nconst B: [(A + 2147483647 + 2) as usize]u8 = {7}\n", "");
    expect("const A: usize = 3 - 4\n", "bootstrap:check-constant-overflow");
    expect("const A: i32 = 1 % 0\n", "bootstrap:check-constant-division");
    expect("const Z: i32 = 0\nconst A: bool = 1 / Z == 2\n", "bootstrap:check-constant-division");
    /* ch2 2.5: a float quotient by zero is a value. */
    expect("const A: f32 = 1.0 / 0.0\n", "");
    /* ch4 12.3.1: reading a constant twice, or a later one, is no cycle. */
    expect("const A: i32 = B + B\nconst B: i32 = 1\n", "");
    /* ch1 5.9: a default is what lets a call pass fewer arguments. */
    expect("fn g(a: i32, b: i32 = 1) -> i32\n  a + b\nend\nfn f() -> i32\n  g(1)\nend\n", "");
    expect("fn g(a: i32, b: i32 = 1) -> i32\n  a + b\nend\nfn f() -> i32\n  g()\nend\n",
           "bootstrap:check-arity");
    /* ch2 13.1: a call through a dot may be UFCS. */
    expect("fn grow(r: Rock) -> f32\n  r.radius\nend\nfn f(r: Rock) -> f32\n  r.grow()\nend\n", "");
    /* ch1 12.2: each attribute on the declaration it marks. */
    expect("#align(16)\ntype B = struct\n  x: f32 = 0.0\nend\n#vertex\nfn v()\nend\n"
           "#fragment\nfn p()\nend\n",
           "");
    expect("#vertex\ntype B = struct\n  x: f32 = 0.0\nend\n", "bootstrap:check-unknown-attribute");
}

/* ---- Band 3 (#145): memory, views and container operations -------------------

   One program per rule and per shape a rule decides, accepts beside rejects:
   the tracking in ch3 3 and 7 is textual, so an accepted neighbour is what
   shows a rejection is not merely coarse. "" is clean and checked whole;
   "pending" is clean with a declaration a later band owns. */

typedef struct band3_case {
    const char *code;
    const char *body;
} band3_case;

static const band3_case band3_cases[] = {
    /* const length declared below */
    {"", "type B = struct\n"
         "  b: [N * 2]u8\n"
         "end\n"
         "const N: usize = 4\n"},
    /* zero length */
    {"", "fn f() -> usize\n"
         "  a: [0]i32 = {}\n"
         "  a.len\n"
         "end\n"},
    /* empty literal, N > 0 */
    {"bootstrap:check-literal-arity", "fn f() -> usize\n"
                                      "  a: [2]i32 = {}\n"
                                      "  a.len\n"
                                      "end\n"},
    /* too many items */
    {"bootstrap:check-literal-arity", "fn f() -> usize\n"
                                      "  a: [2]i32 = { 1, 2, 3 }\n"
                                      "  a.len\n"
                                      "end\n"},
    /* nested literals */
    {"", "fn f() -> i32\n"
         "  g: [2][2]i32 = { { 1, 2 }, { 3, 4 } }\n"
         "  g[1][0]\n"
         "end\n"},
    /* fill beside items */
    {"", "fn f() -> i32\n"
         "  a: [4]i32 = { 1, [_] = 2 }\n"
         "  a[3]\n"
         "end\n"},
    /* fill arm of zero elements */
    {"", "fn f() -> i32\n"
         "  a: [1]i32 = { 1, [_] = 2 }\n"
         "  a[0]\n"
         "end\n"},
    /* two fill arms */
    {"bootstrap:check-fill-arm", "fn f() -> i32\n"
                                 "  a: [4]i32 = { [_] = 2, [_] = 3 }\n"
                                 "  a[3]\n"
                                 "end\n"},
    /* length mismatch */
    {"bootstrap:check-mismatch", "fn g(a: [2]i32)\n"
                                 "end\n"
                                 "fn f(a: [3]i32)\n"
                                 "  g(a)\n"
                                 "end\n"},
    /* keyed item in array */
    {"bootstrap:check-literal-item", "fn f() -> i32\n"
                                     "  a: [4]i32 = { [2] = 2 }\n"
                                     "  a[3]\n"
                                     "end\n"},
    /* positional struct literal */
    {"bootstrap:check-literal-item", "fn f() -> Rock\n"
                                     "  { 1.0 }\n"
                                     "end\n"},
    /* unknown literal field */
    {"bootstrap:check-unknown-field", "fn f() -> Rock\n"
                                      "  { size = 1.0 }\n"
                                      "end\n"},
    /* field written twice */
    {"bootstrap:check-duplicate", "fn f() -> Rock\n"
                                  "  { radius = 1.0, radius = 2.0 }\n"
                                  "end\n"},
    /* item of wrong type */
    {"bootstrap:check-mismatch", "fn f() -> Rock\n"
                                 "  { radius = true }\n"
                                 "end\n"},
    /* all defaulted */
    {"", "fn f() -> Rock\n"
         "  {}\n"
         "end\n"},
    /* prefixed literal */
    {"", "fn f() -> f32\n"
         "  r := Rock{ radius = 1.0 }\n"
         "  r.radius\n"
         "end\n"},
    /* literal into optional */
    {"", "fn f() -> ?Rock\n"
         "  { radius = 1.0 }\n"
         "end\n"},
    /* literal as argument */
    {"", "fn g(r: Rock) -> f32\n"
         "  r.radius\n"
         "end\n"
         "fn f() -> f32\n"
         "  g({ radius = 1.0 })\n"
         "end\n"},
    /* self-inclusion through array */
    {"bootstrap:check-self-inclusion", "type Node = struct\n"
                                       "  kids: [4]Node\n"
                                       "end\n"},
    /* List breaks a cycle */
    {"", "type Node = struct\n"
         "  kids: List[Node]\n"
         "end\n"},
    /* literal for a number */
    {"bootstrap:check-mismatch", "fn f() -> i32\n"
                                 "  { 1 }\n"
                                 "end\n"},
    /* literal element in array of moves */
    {"bootstrap:check-fill-arm", "fn f(xs: List[i32]) -> usize\n"
                                 "  a: [2]List[i32] = { [_] = xs }\n"
                                 "  a.len\n"
                                 "end\n"},
    /* index wrong type */
    {"bootstrap:check-index", "fn f(xs: []i32, i: i32) -> i32\n"
                              "  xs[i]\n"
                              "end\n"},
    /* index a struct */
    {"bootstrap:check-index", "fn f(r: Rock) -> f32\n"
                              "  r[0]\n"
                              "end\n"},
    /* range of i32 slices */
    {"bootstrap:check-index", "fn f(xs: []i32, i: i32) -> usize\n"
                              "  v := xs[0..<i]\n"
                              "  v.len\n"
                              "end\n"},
    /* mixed range */
    {"bootstrap:check-operator", "fn f(a: i32, b: u32)\n"
                                 "  for i in a..<b do\n"
                                 "    _ = i\n"
                                 "  end\n"
                                 "end\n"},
    /* float range */
    {"bootstrap:check-operator", "fn f(a: f32)\n"
                                 "  for i in a..<a do\n"
                                 "    _ = i\n"
                                 "  end\n"
                                 "end\n"},
    /* range over i32 */
    {"", "fn f(n: i32) -> i32\n"
         "  t: i32 = 0\n"
         "  for i in 0..<n do\n"
         "    t += i\n"
         "  end\n"
         "  t\n"
         "end\n"},
    /* range bound to a name */
    {"", "fn f(xs: []i32) -> usize\n"
         "  r := 1..<xs.len\n"
         "  v := xs[r]\n"
         "  v.len\n"
         "end\n"},
    /* assign to a slice */
    {"bootstrap:check-not-a-place", "fn f(xs: ![]i32)\n"
                                    "  xs![0..<1] = xs[1..<2]\n"
                                    "end\n"},
    /* assign to len */
    {"bootstrap:check-not-a-place", "fn f(xs: !List[i32])\n"
                                    "  xs!.len = 0\n"
                                    "end\n"},
    /* write through unmarked view param */
    {"bootstrap:check-immutable", "fn f(xs: []i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"},
    /* two literals range */
    {"bootstrap:check-ambiguous-literal", "fn f()\n"
                                          "  for i in 0..<3 do\n"
                                          "    _ = i\n"
                                          "  end\n"
                                          "end\n"},
    /* array, List and view as []T */
    {"", "fn g(xs: []i32) -> usize\n"
         "  xs.len\n"
         "end\n"
         "fn f(a: [2]i32, l: List[i32], v: []i32) -> usize\n"
         "  g(a) + g(l) + g(v) + g(a[0..<1])\n"
         "end\n"},
    /* element type differs */
    {"bootstrap:check-mismatch", "fn g(xs: []i32)\n"
                                 "end\n"
                                 "fn f(a: [2]u32)\n"
                                 "  g(a)\n"
                                 "end\n"},
    /* generic over a view takes an array */
    {"", "fn g[T](xs: []T) -> T\n"
         "  xs[0]\n"
         "end\n"
         "fn f(a: [2]i32) -> i32\n"
         "  g(a)\n"
         "end\n"},
    /* ! view wants mark */
    {"bootstrap:check-unmarked-mutation", "fn grow(xs: ![]i32)\n"
                                          "  xs![0] = 1\n"
                                          "end\n"
                                          "fn f()\n"
                                          "  a: ![2]i32 = { 1, 2 }\n"
                                          "  grow(a)\n"
                                          "end\n"},
    /* ! view marked */
    {"", "fn grow(xs: ![]i32)\n"
         "  xs![0] = 1\n"
         "end\n"
         "fn f()\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  grow(a!)\n"
         "  grow(a![0..<1])\n"
         "end\n"},
    /* mark of immutable binding */
    {"bootstrap:check-immutable", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f()\n"
                                  "  a: [2]i32 = { 1, 2 }\n"
                                  "  grow(a!)\n"
                                  "end\n"},
    /* retake after mark */
    {"", "fn grow(xs: ![]i32)\n"
         "  xs![0] = 1\n"
         "end\n"
         "fn f() -> usize\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  v := a[0..<1]\n"
         "  grow(a!)\n"
         "  v = a[0..<2]\n"
         "  v.len\n"
         "end\n"},
    /* view killed by whole assignment */
    {"bootstrap:check-dead-view", "fn f() -> i32\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<1]\n"
                                  "  a = { 3, 4 }\n"
                                  "  v[0]\n"
                                  "end\n"},
    /* view of a view dies with first origin */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f() -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  w := v[0..<1]\n"
                                  "  grow(a!)\n"
                                  "  w.len\n"
                                  "end\n"},
    /* two views live */
    {"", "fn grow(xs: ![]i32)\n"
         "  xs![0] = 1\n"
         "end\n"
         "fn f() -> usize\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  v := a[0..<2]\n"
         "  w := a[0..<1]\n"
         "  v.len + w.len\n"
         "end\n"},
    /* helper(xs!, v) */
    {"bootstrap:check-dead-view", "fn h(xs: ![]i32, v: []i32)\n"
                                  "end\n"
                                  "fn f()\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  h(a!, v)\n"
                                  "end\n"},
    /* helper(v, xs!) */
    {"bootstrap:check-dead-view", "fn h(v: []i32, xs: ![]i32)\n"
                                  "end\n"
                                  "fn f()\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  h(v, a!)\n"
                                  "end\n"},
    /* unbound views beside a mark */
    {"", "fn h(v: []i32, xs: ![]i32)\n"
         "end\n"
         "fn f()\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  h(a[0..<1], a!)\n"
         "end\n"},
    /* view used on the next turn */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f(n: i32)\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  for i in 0..<n do\n"
                                  "    _ = v.len\n"
                                  "    grow(a!)\n"
                                  "  end\n"
                                  "end\n"},
    /* view retaken each turn */
    {"", "fn grow(xs: ![]i32)\n"
         "  xs![0] = 1\n"
         "end\n"
         "fn f(n: i32)\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  for i in 0..<n do\n"
         "    v := a[0..<2]\n"
         "    _ = v.len\n"
         "    grow(a!)\n"
         "  end\n"
         "end\n"},
    /* retake at loop head */
    {"", "fn grow(xs: ![]i32)\n"
         "  xs![0] = 1\n"
         "end\n"
         "fn f(n: i32)\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  v := a[0..<2]\n"
         "  for i in 0..<n do\n"
         "    v = a[0..<2]\n"
         "    _ = v.len\n"
         "    grow(a!)\n"
         "  end\n"
         "end\n"},
    /* retake only in a branch */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f(on: bool) -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  grow(a!)\n"
                                  "  if on then\n"
                                  "    v = a[0..<1]\n"
                                  "  end\n"
                                  "  v.len\n"
                                  "end\n"},
    /* retake under a modifier */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f(on: bool) -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  grow(a!)\n"
                                  "  v = a[0..<1] if on\n"
                                  "  v.len\n"
                                  "end\n"},
    /* view outlives origin */
    {"bootstrap:check-dead-view", "fn f(on: bool, p: []i32) -> usize\n"
                                  "  v := p[0..<1]\n"
                                  "  if on then\n"
                                  "    a: [2]i32 = { 1, 2 }\n"
                                  "    v = a[0..<1]\n"
                                  "  end\n"
                                  "  v.len\n"
                                  "end\n"},
    /* while condition reads dead view */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f()\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  while v[0] < 1 do\n"
                                  "    grow(a!)\n"
                                  "  end\n"
                                  "end\n"},
    /* for over a view whose origin is marked */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f()\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  for x in a[0..<1] do\n"
                                  "    grow(a!)\n"
                                  "  end\n"
                                  "end\n"},
    /* break carries a death out */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f(on: bool) -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  while on do\n"
                                  "    grow(a!)\n"
                                  "    break if on\n"
                                  "    v = a[0..<1]\n"
                                  "  end\n"
                                  "  v.len\n"
                                  "end\n"},
    /* continue carries a death round */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f(on: bool)\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  while on do\n"
                                  "    _ = v.len\n"
                                  "    grow(a!)\n"
                                  "    continue if on\n"
                                  "    v = a[0..<1]\n"
                                  "  end\n"
                                  "end\n"},
    /* view of a temporary bound */
    {"bootstrap:check-temporary-view", "fn mk() -> [2]i32\n"
                                       "  { 1, 2 }\n"
                                       "end\n"
                                       "fn f() -> usize\n"
                                       "  v := mk()[0..<1]\n"
                                       "  v.len\n"
                                       "end\n"},
    /* a literal lent as a view */
    {"", "fn n(xs: []i32) -> usize\n"
         "  xs.len\n"
         "end\n"
         "fn t(xs: []i32) -> []i32\n"
         "  xs[1..<xs.len]\n"
         "end\n"
         "fn f(o: ?[]i32) -> usize\n"
         "  n({ 1, 2 }) + n({}) + t({ 1, 2 }).len + n(o or { 1 })\n"
         "end\n"},
    /* a view of a literal bound through a call */
    {"bootstrap:check-temporary-view", "fn t(xs: []i32) -> []i32\n"
                                       "  xs[1..<xs.len]\n"
                                       "end\n"
                                       "fn f() -> usize\n"
                                       "  v := t({ 1, 2 })\n"
                                       "  v.len\n"
                                       "end\n"},
    /* a literal returned as a view */
    {"bootstrap:check-view-return", "fn f(xs: []i32) -> []i32\n"
                                    "  return { 1, 2 }\n"
                                    "end\n"},
    /* a literal has no place to mark */
    {"bootstrap:check-unmarked-mutation", "fn put(xs: ![]i32)\n"
                                          "  xs![0] = 1\n"
                                          "end\n"
                                          "fn f()\n"
                                          "  put({ 1, 2 })\n"
                                          "end\n"},
    /* typed arguments fix T for the literals, in any order */
    {"", "fn big[T](a: T, b: T) -> T\n"
         "  a\n"
         "end\n"
         "fn has[T](xs: []T, x: T) -> bool\n"
         "  true\n"
         "end\n"
         "fn f(x: f32, l: !List[f32]) -> bool\n"
         "  _ = big(x, 1.0)\n"
         "  _ = big(1.0 + 2.0, x)\n"
         "  _ = has({ 1.0, 2.0 }, x)\n"
         "  has({ 2.0, x }, 1.0) and has({ 1.0 as f32, 2.0 }, 3.0)\n"
         "end\n"},
    /* nested items, and a fill arm */
    {"", "fn big[T](a: T, b: T) -> T\n"
         "  a\n"
         "end\n"
         "fn has[T](xs: []T, x: T) -> bool\n"
         "  true\n"
         "end\n"
         "fn rows[T](xs: [][2]T, x: ?T) -> usize\n"
         "  xs.len\n"
         "end\n"
         "fn f(x: f32) -> usize\n"
         "  rows({ { 1.0, 2.0 }, { 3.0, [_] = x } }, 1.0)\n"
         "end\n"},
    /* a literal that T cannot hold */
    {"bootstrap:check-mismatch", "fn big[T](a: T, b: T) -> T\n"
                                 "  a\n"
                                 "end\n"
                                 "fn has[T](xs: []T, x: T) -> bool\n"
                                 "  true\n"
                                 "end\n"
                                 "fn f(n: i32) -> i32\n"
                                 "  big(n, 1.5)\n"
                                 "end\n"},
    /* a struct literal for T itself */
    {"bootstrap:check-untyped-literal", "fn big[T](a: T, b: T) -> T\n"
                                        "  a\n"
                                        "end\n"
                                        "fn has[T](xs: []T, x: T) -> bool\n"
                                        "  true\n"
                                        "end\n"
                                        "fn f(r: Rock) -> Rock\n"
                                        "  big(r, { radius = 1.0 })\n"
                                        "end\n"},
    /* a container handed on inside an item */
    {"bootstrap:check-dead-view", "fn big[T](a: T, b: T) -> T\n"
                                  "  a\n"
                                  "end\n"
                                  "fn has[T](xs: []T, x: T) -> bool\n"
                                  "  true\n"
                                  "end\n"
                                  "fn grow(l: !List[f32]) -> f32\n"
                                  "  l![0] = 1.0\n"
                                  "  l[0]\n"
                                  "end\n"
                                  "fn tail[T](xs: []T, ys: []T) -> usize\n"
                                  "  xs.len\n"
                                  "end\n"
                                  "fn f(l: !List[f32]) -> usize\n"
                                  "  tail(l[0..<1], { 1.0, grow(l!) })\n"
                                  "end\n"},
    /* a view inside a literal for a generic */
    {"bootstrap:check-stored-view", "fn big[T](a: T, b: T) -> T\n"
                                    "  a\n"
                                    "end\n"
                                    "fn has[T](xs: []T, x: T) -> bool\n"
                                    "  true\n"
                                    "end\n"
                                    "fn n[T](xs: []T) -> usize\n"
                                    "  xs.len\n"
                                    "end\n"
                                    "fn f(l: !List[f32]) -> usize\n"
                                    "  n({ l[0..<1] })\n"
                                    "end\n"},
    /* view of a temporary read at once */
    {"", "fn mk() -> [2]i32\n"
         "  { 1, 2 }\n"
         "end\n"
         "fn f() -> usize\n"
         "  mk()[0..<1].len\n"
         "end\n"},
    /* writable view local */
    {"", "fn grow(xs: ![]i32)\n"
         "  xs![0] = 1\n"
         "end\n"
         "fn f()\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  v := a![0..<2]\n"
         "  v![0] = 3\n"
         "  grow(v!)\n"
         "end\n"},
    /* unmarked view is not writable */
    {"bootstrap:check-immutable", "fn f()\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  v![0] = 3\n"
                                  "end\n"},
    /* marking a view leaves its sibling */
    {"", "fn f() -> usize\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  v := a![0..<2]\n"
         "  w := v[0..<1]\n"
         "  v![0] = 3\n"
         "  w.len\n"
         "end\n"},
    /* writable annotated view needs mark */
    {"bootstrap:check-unmarked-mutation", "fn f()\n"
                                          "  a: ![2]i32 = { 1, 2 }\n"
                                          "  v: ![]i32 = a[0..<2]\n"
                                          "  v![0] = 3\n"
                                          "end\n"},
    /* view payload in enum */
    {"bootstrap:check-stored-view", "type E = enum\n"
                                    "  a([]i32)\n"
                                    "end\n"},
    /* optional view in a field */
    {"bootstrap:check-stored-view", "type E = struct\n"
                                    "  a: ?[]i32\n"
                                    "end\n"},
    /* array of views */
    {"bootstrap:check-stored-view", "fn f(a: [2][]i32)\n"
                                    "end\n"},
    /* view from receiver */
    {"", "fn f(xs: []i32) -> []i32\n"
         "  xs[0..<1]\n"
         "end\n"},
    /* view via local */
    {"", "fn f(xs: []i32) -> []i32\n"
         "  v := xs[0..<1]\n"
         "  v\n"
         "end\n"},
    /* view of second parameter */
    {"bootstrap:check-view-return", "fn f(xs: []i32, ys: []i32) -> []i32\n"
                                    "  ys\n"
                                    "end\n"},
    /* writable return type */
    {"bootstrap:check-view-return", "fn f(xs: ![]i32) -> ![]i32\n"
                                    "  xs\n"
                                    "end\n"},
    /* optional view */
    {"", "fn f(xs: []i32) -> ?[]i32\n"
         "  return none if xs.len == 0\n"
         "  xs[0..<1]\n"
         "end\n"},
    /* view via call of a local */
    {"bootstrap:check-view-return", "fn head(xs: []i32) -> []i32\n"
                                    "  xs[0..<1]\n"
                                    "end\n"
                                    "fn f(xs: []i32) -> []i32\n"
                                    "  a: [2]i32 = { 1, 2 }\n"
                                    "  head(a)\n"
                                    "end\n"},
    /* view via call dies */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn head(xs: []i32) -> []i32\n"
                                  "  xs[0..<1]\n"
                                  "end\n"
                                  "fn f() -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := head(a)\n"
                                  "  grow(a!)\n"
                                  "  v.len\n"
                                  "end\n"},
    /* writable through call */
    {"", "fn grow(xs: ![]i32)\n"
         "  xs![0] = 1\n"
         "end\n"
         "fn head(xs: []i32) -> []i32\n"
         "  xs[0..<1]\n"
         "end\n"
         "fn f()\n"
         "  a: ![2]i32 = { 1, 2 }\n"
         "  grow(head(a!))\n"
         "end\n"},
    /* moved into argument */
    {"bootstrap:check-moved", "fn eat(xs: List[i32])\n"
                              "end\n"
                              "fn f(xs: List[i32]) -> usize\n"
                              "  eat(xs)\n"
                              "  xs.len\n"
                              "end\n"},
    /* lent as view does not move */
    {"", "fn see(xs: []i32)\n"
         "end\n"
         "fn f(xs: List[i32]) -> usize\n"
         "  see(xs)\n"
         "  xs.len\n"
         "end\n"},
    /* moved twice in a loop */
    {"bootstrap:check-moved", "fn eat(xs: List[i32])\n"
                              "end\n"
                              "fn f(xs: List[i32], n: i32)\n"
                              "  for i in 0..<n do\n"
                              "    eat(xs)\n"
                              "  end\n"
                              "end\n"},
    /* move out of ! parameter */
    {"bootstrap:check-move-out", "fn f(xs: !List[i32]) -> usize\n"
                                 "  ys := xs\n"
                                 "  ys.len\n"
                                 "end\n"},
    /* move out of a view */
    {"bootstrap:check-move-out", "fn f(xs: []List[i32]) -> usize\n"
                                 "  ys := xs[0]\n"
                                 "  ys.len\n"
                                 "end\n"},
    /* move of a field moves the root */
    {"bootstrap:check-moved", "type Bag = struct\n"
                              "  items: List[i32]\n"
                              "end\n"
                              "fn f(b: Bag) -> usize\n"
                              "  xs := b.items\n"
                              "  b.items.len + xs.len\n"
                              "end\n"},
    /* move then return */
    {"", "fn f(xs: List[i32]) -> List[i32]\n"
         "  ys := xs\n"
         "  ys\n"
         "end\n"},
    /* view dies when origin moves */
    {"bootstrap:check-dead-view", "fn eat(xs: List[i32])\n"
                                  "end\n"
                                  "fn f(xs: List[i32]) -> usize\n"
                                  "  v := xs[0..<1]\n"
                                  "  eat(xs)\n"
                                  "  v.len\n"
                                  "end\n"},
    /* early return moves only there */
    {"", "fn f(xs: List[i32], on: bool) -> List[i32]\n"
         "  return xs if on\n"
         "  xs\n"
         "end\n"},
    /* moved in a branch */
    {"bootstrap:check-moved", "fn eat(xs: List[i32])\n"
                              "end\n"
                              "fn f(xs: List[i32], on: bool) -> usize\n"
                              "  if on then\n"
                              "    eat(xs)\n"
                              "  end\n"
                              "  xs.len\n"
                              "end\n"},
    /* hand the container to a ! parameter */
    {"bootstrap:check-structural-iteration", "fn cut(xs: !List[i32])\n"
                                             "  xs!.truncate(0)\n"
                                             "end\n"
                                             "fn f(xs: !List[i32])\n"
                                             "  for x in xs do\n"
                                             "    cut(xs!)\n"
                                             "  end\n"
                                             "end\n"},
    /* element write while iterating */
    {"", "fn f(xs: !List[i32])\n"
         "  for x in xs do\n"
         "    xs![0] = x\n"
         "  end\n"
         "end\n"},
    /* one value, two names */
    {"bootstrap:check-loop-names", "fn f(xs: List[i32])\n"
                                   "  for i, x in xs do\n"
                                   "  end\n"
                                   "end\n"},
    /* structural mutation in writable loop */
    {"bootstrap:check-structural-iteration", "fn f(xs: !List[i32])\n"
                                             "  for x in xs! do\n"
                                             "    xs!.truncate(0)\n"
                                             "  end\n"
                                             "end\n"},
    /* unmarked method */
    {"bootstrap:check-unmarked-mutation", "fn f(xs: !List[i32])\n"
                                          "  xs.truncate(0)\n"
                                          "end\n"},
    /* method on immutable */
    {"bootstrap:check-immutable", "fn f(xs: List[i32])\n"
                                  "  xs!.truncate(0)\n"
                                  "end\n"},
    /* clear */
    {"bootstrap:check-no-such-method", "fn f(xs: !List[i32])\n"
                                       "  xs!.clear()\n"
                                       "end\n"},
    /* swap_remove index type */
    {"bootstrap:check-mismatch", "fn f(xs: !List[i32], i: i32)\n"
                                 "  _ = xs!.swap_remove(i)\n"
                                 "end\n"},
    /* for over a number */
    {"pending", "fn f(n: i32)\n"
                "  for i in n do\n"
                "  end\n"
                "end\n"},
    /* destructure */
    {"", "fn two(n: i32) -> i32, bool\n"
         "  return n, true\n"
         "end\n"
         "fn f() -> i32\n"
         "  a, _ := two(1)\n"
         "  a\n"
         "end\n"},
    /* forward a group */
    {"", "fn two(n: i32) -> i32, bool\n"
         "  return n, true\n"
         "end\n"
         "fn f() -> i32, bool\n"
         "  two(1)\n"
         "end\n"
         "fn g() -> i32, bool\n"
         "  return two(1)\n"
         "end\n"},
    /* forward a different group */
    {"bootstrap:check-group", "fn two(n: i32) -> i32, bool\n"
                              "  return n, true\n"
                              "end\n"
                              "fn f() -> i32, i32\n"
                              "  two(1)\n"
                              "end\n"},
    /* destructure too few */
    {"bootstrap:check-group", "fn t() -> i32, i32, i32\n"
                              "  return 1, 2, 3\n"
                              "end\n"
                              "fn f() -> i32\n"
                              "  a, b := t()\n"
                              "  a + b\n"
                              "end\n"},
    /* destructure one value */
    {"bootstrap:check-group", "fn f(n: i32) -> i32\n"
                              "  a, b := n\n"
                              "  a\n"
                              "end\n"},
    /* group as argument */
    {"bootstrap:check-group", "fn two(n: i32) -> i32, bool\n"
                              "  return n, true\n"
                              "end\n"
                              "fn g(n: i32)\n"
                              "end\n"
                              "fn f()\n"
                              "  g(two(1))\n"
                              "end\n"},
    /* group discarded whole */
    {"bootstrap:check-group", "fn two(n: i32) -> i32, bool\n"
                              "  return n, true\n"
                              "end\n"
                              "fn f()\n"
                              "  _ = two(1)\n"
                              "end\n"},
    /* group as statement */
    {"bootstrap:check-group", "fn two(n: i32) -> i32, bool\n"
                              "  return n, true\n"
                              "end\n"
                              "fn f()\n"
                              "  two(1)\n"
                              "end\n"},
    /* wrong count returned */
    {"bootstrap:check-arity", "fn f() -> i32, i32\n"
                              "  return 1, 2, 3\n"
                              "end\n"},
    /* one value for a group */
    {"bootstrap:check-arity", "fn f() -> i32, i32\n"
                              "  return 1\n"
                              "end\n"},
    /* two values for one */
    {"bootstrap:check-arity", "fn f() -> i32\n"
                              "  return 1, 2\n"
                              "end\n"},
    /* wrong type in a group */
    {"bootstrap:check-mismatch", "fn f() -> i32, bool\n"
                                 "  return 1, 2\n"
                                 "end\n"},
    /* view beside a value */
    {"", "fn f(xs: []i32) -> []i32, i32\n"
         "  return xs[0..<1], 1\n"
         "end\n"
         "fn g(xs: []i32) -> usize\n"
         "  v, _ := f(xs)\n"
         "  v.len\n"
         "end\n"},
    /* view in a group dies */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn t(xs: []i32) -> []i32, i32\n"
                                  "  return xs, 1\n"
                                  "end\n"
                                  "fn g() -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v, _ := t(a)\n"
                                  "  grow(a!)\n"
                                  "  v.len\n"
                                  "end\n"},
    /* casts */
    {"", "fn f(a: i32, b: f32, c: u8, d: Id, e: usize) -> f64\n"
         "  _ = d as u32\n"
         "  _ = (a as u32) as Id\n"
         "  _ = b as u8\n"
         "  _ = e as f32\n"
         "  c as f64\n"
         "end\n"},
    /* distinct to other */
    {"bootstrap:check-cast", "fn f(d: Id) -> i32\n"
                             "  d as i32\n"
                             "end\n"},
    /* struct cast */
    {"bootstrap:check-cast", "fn f(r: Rock) -> i32\n"
                             "  r as i32\n"
                             "end\n"},
    /* a literal takes the type it is cast to */
    {"", "const A: f32 = 3 as f32\n"
         "const B: u8 = 65 as u8\n"
         "fn f() -> $.Radians\n"
         "  _ = -128 as i8\n"
         "  _ = (7) as Id\n"
         "  return -0.5 as $.Radians\n"
         "end\n"},
    /* a negative literal cast to an unsigned type */
    {"bootstrap:check-operator", "fn f() -> u8\n"
                                 "  -1 as u8\n"
                                 "end\n"},
    /* a bit pattern past the target's greatest */
    {"bootstrap:check-literal-range", "fn f() -> i32\n"
                                      "  0xFFFFFFFF as i32\n"
                                      "end\n"},
    /* a literal cast to char */
    {"bootstrap:check-cast", "fn f()\n"
                             "  _ = 65 as char\n"
                             "end\n"},
    /* a literal cast to an optional */
    {"bootstrap:check-cast", "fn f()\n"
                             "  _ = 1 as ?i32\n"
                             "end\n"},
    /* an operation on literals is not a literal */
    {"bootstrap:check-ambiguous-literal", "fn f() -> f32\n"
                                          "  (1 + 2) as f32\n"
                                          "end\n"},
    /* constant cast */
    {"", "const A: i32 = 255\n"
         "const B: u8 = A as u8\n"
         "const C: f32 = 1.5\n"
         "const D: f64 = C as f64\n"},
    /* constant float cast loses */
    {"bootstrap:check-constant-cast", "const C: f32 = 1.5\n"
                                      "const D: i32 = C as i32\n"},
    /* same-width reinterpretation folds */
    {"", "const C: i32 = -1\n"
         "const D: u32 = C as u32\n"},
    /* narrowing a negative loses */
    {"bootstrap:check-constant-cast", "const C: i32 = -1\n"
                                      "const D: u8 = C as u8\n"},
    /* big int to float loses */
    {"bootstrap:check-constant-cast", "const C: i32 = 16777217\n"
                                      "const D: f32 = C as f32\n"},
    /* align 16 */
    {"", "#align(16)\n"
         "type B = struct\n"
         "  x: f32\n"
         "end\n"},
    /* align const */
    {"", "const A: usize = 16\n"
         "#align(A)\n"
         "type B = struct\n"
         "  x: f32\n"
         "end\n"},
    /* align zero */
    {"bootstrap:check-align", "#align(0)\n"
                              "type B = struct\n"
                              "  x: f32\n"
                              "end\n"},
    /* align below nested */
    {"bootstrap:check-align", "#align(16)\n"
                              "type In = struct\n"
                              "  x: f32\n"
                              "end\n"
                              "#align(8)\n"
                              "type B = struct\n"
                              "  x: In\n"
                              "end\n"},
    /* scoped array param by index */
    {"", "fn f(a: !Rock, xs: ![]Rock)\n"
         "  xs![0].radius = a.radius\n"
         "end\n"},
    /* dead in handler */
    {"bootstrap:check-dead-view", "type E = enum\n"
                                  "  bad\n"
                                  "end\n"
                                  "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn g() -> i32 rescue E\n"
                                  "  1\n"
                                  "end\n"
                                  "fn f() -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<2]\n"
                                  "  n := g() rescue e then\n"
                                  "    grow(a!)\n"
                                  "    return 0\n"
                                  "  end\n"
                                  "  _ = n\n"
                                  "  v.len\n"
                                  "end\n"},
    /* match binding a view dies */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn h(xs: []i32) -> ?[]i32\n"
                                  "  xs\n"
                                  "end\n"
                                  "fn f() -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  match h(a) do\n"
                                  "    some(v) then\n"
                                  "      grow(a!)\n"
                                  "      return v.len\n"
                                  "    end\n"
                                  "    none then\n"
                                  "      return 0\n"
                                  "    end\n"
                                  "  end\n"
                                  "end\n"},
    /* payload moves out */
    {"bootstrap:check-moved", "fn eat(xs: List[i32])\n"
                              "end\n"
                              "fn f(m: ?List[i32]) -> bool\n"
                              "  match m do\n"
                              "    some(l) then\n"
                              "      eat(l)\n"
                              "    end\n"
                              "    none then\n"
                              "    end\n"
                              "  end\n"
                              "  n := m\n"
                              "  _ = n\n"
                              "  true\n"
                              "end\n"},
    /* match on a list payload by ref */
    {"", "fn f(m: ?[]i32) -> usize\n"
         "  match m do\n"
         "    some(l) then\n"
         "      return l.len\n"
         "    end\n"
         "    none then\n"
         "      return 0\n"
         "    end\n"
         "  end\n"
         "end\n"},
    /* or over views */
    {"", "fn f(m: ?[]i32, d: []i32) -> usize\n"
         "  v := m or d\n"
         "  v.len\n"
         "end\n"},
    /* or over views, one dies */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f(m: ?[]i32) -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := m or a\n"
                                  "  grow(a!)\n"
                                  "  v.len\n"
                                  "end\n"},
    /* compound assign on element */
    {"", "fn f(xs: ![]i32)\n"
         "  xs![0] += 1\n"
         "  xs![1] = xs[0]\n"
         "end\n"},
    /* rebinding revives a moved list */
    {"", "fn eat(xs: List[i32])\n"
         "end\n"
         "fn f(xs: List[i32], ys: List[i32]) -> usize\n"
         "  l := xs\n"
         "  eat(l)\n"
         "  l = ys\n"
         "  l.len\n"
         "end\n"},
    /* self move in assignment */
    {"bootstrap:check-moved", "fn f(xs: List[i32], ys: List[i32]) -> usize\n"
                              "  l := xs\n"
                              "  l = xs\n"
                              "  l.len\n"
                              "end\n"},
    /* unknown indexed name */
    {"bootstrap:check-unknown-name", "fn f() -> usize\n"
                                     "  zzz[0]\n"
                                     "end\n"},
    /* array compared */
    {"pending", "fn f(a: [2]i32, b: [2]i32) -> bool\n"
                "  a == b\n"
                "end\n"},
    /* optional chain len */
    {"", "type T = struct\n"
         "  a: [2]i32\n"
         "end\n"
         "fn f(t: ?T) -> usize\n"
         "  t?.a.len or 0\n"
         "end\n"},
    /* a returned list */
    {"", "fn id(x: List[i32]) -> List[i32]\n"
         "  x\n"
         "end\n"
         "fn f(xs: List[i32]) -> usize\n"
         "  ys := id(xs)\n"
         "  ys.len\n"
         "end\n"},
    /* ch3 3.3.1: no type parameter stands for a container, however it is held */
    {"bootstrap:check-container-argument", "fn id[T](x: T) -> T\n"
                                           "  x\n"
                                           "end\n"
                                           "fn f(xs: ?List[i32]) -> ?List[i32]\n"
                                           "  id(xs)\n"
                                           "end\n"},
    {"bootstrap:check-container-argument", "fn n[T](xs: []T) -> usize\n"
                                           "  xs.len\n"
                                           "end\n"
                                           "fn f(xs: List[List[i32]]) -> usize\n"
                                           "  n(xs)\n"
                                           "end\n"},
    {"bootstrap:check-container-argument", "fn swap[T](a: !T, b: !T)\n"
                                           "  t := a\n"
                                           "  a! = b\n"
                                           "  b! = t\n"
                                           "end\n"
                                           "fn f(x: !List[i32], y: !List[i32])\n"
                                           "  swap(x!, y!)\n"
                                           "end\n"},
    {"bootstrap:check-container-argument", "fn second[A, B](a: A, b: B) -> B\n"
                                           "  b\n"
                                           "end\n"
                                           "fn f(n: i32, xs: List[i32]) -> List[i32]\n"
                                           "  second(n, xs)\n"
                                           "end\n"},
    /* but a list lends its elements, and one generic calls another */
    {"", "fn first[T](xs: []T) -> ?T\n"
         "  for x in xs do\n"
         "    return x\n"
         "  end\n"
         "  return none\n"
         "end\n"
         "fn again[T](xs: []T) -> ?T\n"
         "  first(xs)\n"
         "end\n"
         "fn f(xs: List[i32]) -> ?i32\n"
         "  again(xs)\n"
         "end\n"},
    /* call moves */
    {"bootstrap:check-moved", "fn id(x: List[i32]) -> List[i32]\n"
                              "  x\n"
                              "end\n"
                              "fn f(xs: List[i32]) -> usize\n"
                              "  ys := id(xs)\n"
                              "  ys.len + xs.len\n"
                              "end\n"},
    /* view through generic dies */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn id[T](x: T) -> T\n"
                                  "  x\n"
                                  "end\n"
                                  "fn f() -> usize\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := id(a[0..<1])\n"
                                  "  grow(a!)\n"
                                  "  v.len\n"
                                  "end\n"},
    /* nested loops death */
    {"bootstrap:check-dead-view", "fn grow(xs: ![]i32)\n"
                                  "  xs![0] = 1\n"
                                  "end\n"
                                  "fn f(n: i32)\n"
                                  "  a: ![2]i32 = { 1, 2 }\n"
                                  "  v := a[0..<1]\n"
                                  "  for i in 0..<n do\n"
                                  "    for j in 0..<n do\n"
                                  "      _ = v.len\n"
                                  "    end\n"
                                  "    grow(a!)\n"
                                  "  end\n"
                                  "end\n"},
    /* array replaced under its loop */
    {"bootstrap:check-structural-iteration", "fn f()\n"
                                             "  a: ![2]i32 = { 1, 2 }\n"
                                             "  for x in a do\n"
                                             "    a = { x, x }\n"
                                             "  end\n"
                                             "end\n"},
    /* sibling field written under a loop */
    {"", "type B = struct\n"
         "  n: i32\n"
         "  items: List[i32]\n"
         "end\n"
         "fn f(b: !B)\n"
         "  for x in b.items do\n"
         "    b!.n = x\n"
         "  end\n"
         "end\n"},
    /* panic as a tail */
    {"", "fn f() -> i32\n"
         "  $.panic(\"no\")\n"
         "end\n"},
    /* assert without message */
    {"bootstrap:check-arity", "fn f()\n"
                              "  $.assert(true)\n"
                              "end\n"},
    /* assert non-bool */
    {"bootstrap:check-mismatch", "fn f(n: i32)\n"
                                 "  $.assert(n, \"x\")\n"
                                 "end\n"},
    /* a message is bytes: one that is built, an array's and a literal's, but no number */
    {"", "fn f(n: i32)\n"
         "  room: ![40]u8 = { [_] = 0 }\n"
         "  $.assert(n > 0, format(room!, \"got {}\", n))\n"
         "  $.assert(n > 1, room)\n"
         "  $.assert(n > 2, room![0..<4])\n"
         "  $.panic(format(room!, \"got {}\", n))\n"
         "end\n"},
    {"bootstrap:check-mismatch", "fn f(n: i32)\n"
                                 "  $.panic(n)\n"
                                 "end\n"},
    /* handle field */
    {"", "type T = struct\n"
         "  h: ?Handle[Rock]\n"
         "end\n"
         "fn f(a: Handle[Rock], b: Handle[Rock]) -> bool\n"
         "  a == b\n"
         "end\n"},
    /* handles of different types */
    {"bootstrap:check-mismatch", "fn f(a: Handle[Rock], b: Handle[Shape]) -> bool\n"
                                 "  a == b\n"
                                 "end\n"},
    /* List arity */
    {"bootstrap:check-arity", "fn f(a: List[i32, i32])\n"
                              "end\n"},
    /* List of blessed */
    {"", "fn f(a: List[$.vec2]) -> f32\n"
         "  a[0].x\n"
         "end\n"},
    /* ivec2 component */
    {"", "fn f(a: $.ivec2) -> i32\n"
         "  a.y\n"
         "end\n"},
};

static void check_band3(void) {
    for (size_t i = 0; i < sizeof band3_cases / sizeof band3_cases[0]; i++) {
        expect_whole(band3_cases[i].body, band3_cases[i].code);
    }
}

/* The spec review (#129): what moves or dies under `some`, a group, a generic,
   a `!` parameter, a loop's next turn or another argument (ch3 3.1.2, 6.3.3,
   6.5.1, 7.1.3, 7.2.1, 7.3.1). */
static const band3_case wrapped_cases[] = {
    {"bootstrap:check-moved", "fn f(l: List[i32]) -> usize\n"
                              "  x := some(l)\n"
                              "  l.len\n"
                              "end\n"},
    {"bootstrap:check-move-out", "fn f(l: !List[i32]) -> ?List[i32]\n"
                                 "  return some(l)\n"
                                 "end\n"},
    {"bootstrap:check-move-out", "fn f(l: !List[i32]) -> ?List[i32]\n"
                                 "  some(l)\n"
                                 "end\n"},
    {"bootstrap:check-move-out", "persist p: !List[i32] = List.from(heap, { 1 })\n"
                                 "x := some(p)\n"},
    {"bootstrap:check-scratch-escape", "persist p: !?List[i32] = none\n"
                                       "frame(screen: !Target, scratch: !Scratch)\n"
                                       "  l: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
                                       "  p! = some(l)\n"
                                       "end\n"},
    {"bootstrap:check-moved", "type Bag = struct\n"
                              "  items: List[i32]\n"
                              "end\n"
                              "fn f(b: Bag) -> usize\n"
                              "  x := some(b)?.items\n"
                              "  b.items.len\n"
                              "end\n"},
    {"bootstrap:check-move-out", "type Bag = struct\n"
                                 "  items: List[i32]\n"
                                 "end\n"
                                 "fn f(b: !?Bag, c: Bag) -> usize\n"
                                 "  x := (b or c).items\n"
                                 "  1\n"
                                 "end\n"},
    {"bootstrap:check-moved", "fn f(l: List[i32]) -> List[i32], List[i32]\n"
                              "  return l, l\n"
                              "end\n"},
    {"bootstrap:check-moved", "fn f(l: List[i32]) -> ?List[i32], List[i32]\n"
                              "  return some(l), l\n"
                              "end\n"},
    {"bootstrap:check-moved", "fn f(l: List[i32]) -> List[i32], usize\n"
                              "  return l, l.len\n"
                              "end\n"},
    {"", "fn f(l: List[i32]) -> usize, List[i32]\n"
         "  return l.len, l\n"
         "end\n"},
    {"", "fn f(l: List[i32], c: bool) -> List[i32], usize\n"
         "  if c then\n"
         "    return l, 1\n"
         "  end\n"
         "  n := l.len\n"
         "  return l, n\n"
         "end\n"},
    {"bootstrap:check-move-out", "fn f(l: List[i32]) -> List[i32], []i32\n"
                                 "  return l, l[0..<1]\n"
                                 "end\n"},
    {"bootstrap:check-move-out", "fn f(l: List[i32]) -> []i32, List[i32]\n"
                                 "  return l[0..<1], l\n"
                                 "end\n"},
    {"bootstrap:check-stored-view", "fn boxed[T](x: T) -> [2]T\n"
                                    "  { x, x }\n"
                                    "end\n"
                                    "fn f(p: []i32) -> usize\n"
                                    "  a := boxed(p[0..<2])\n"
                                    "  a.len\n"
                                    "end\n"},
    {"bootstrap:check-view-escape", "fn f(d: !?[]u8)\n"
                                    "  b: [4]u8 = { [_] = 65 }\n"
                                    "  d! = b[0..<1]\n"
                                    "end\n"},
    {"bootstrap:check-view-escape", "fn f(d: !$.graphics.TextDesc)\n"
                                    "  b: [4]u8 = { [_] = 65 }\n"
                                    "  d!.text = b\n"
                                    "end\n"},
    {"bootstrap:check-view-escape", "fn f(d: !$.graphics.TextDesc, v: []u8)\n"
                                    "  d!.text = v\n"
                                    "end\n"},
    {"bootstrap:check-view-escape", "fn f(d: !$.graphics.TextDesc, e: $.graphics.TextDesc)\n"
                                    "  d! = e\n"
                                    "end\n"},
    {"bootstrap:check-view-escape", "fn f(d: ![]u8, v: []u8)\n"
                                    "  d! = v\n"
                                    "end\n"},
    {"", "fn f(d: !?[]u8)\n"
         "  d! = none\n"
         "end\n"},
    {"", "fn f(d: !$.graphics.TextDesc)\n"
         "  d!.text = d.text[0..<1]\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn g(v: []i32, l: !List[i32])\n"
                                  "  _ = l!.push(1)\n"
                                  "end\n"
                                  "fn f(l: !List[i32])\n"
                                  "  g(l[0..<1], l!)\n"
                                  "end\n"},
    {"bootstrap:check-dead-view", "fn g(v: []i32, n: i32) -> i32\n"
                                  "  n\n"
                                  "end\n"
                                  "fn grow(l: !List[i32]) -> i32\n"
                                  "  _ = l!.push(1)\n"
                                  "  1\n"
                                  "end\n"
                                  "fn f(l: !List[i32]) -> i32\n"
                                  "  g(l[0..<1], grow(l!))\n"
                                  "end\n"},
    {"bootstrap:check-mismatch", "fn g(l: !?List[i32])\n"
                                 "  l! = none\n"
                                 "end\n"
                                 "fn f(l: !List[i32]) -> usize\n"
                                 "  g(l!)\n"
                                 "  l.len\n"
                                 "end\n"},
    {"bootstrap:check-mismatch", "fn g(l: !?i32)\n"
                                 "  l! = none\n"
                                 "end\n"
                                 "fn f() -> i32\n"
                                 "  x: !i32 = 1\n"
                                 "  g(x!)\n"
                                 "  x\n"
                                 "end\n"},
    {"bootstrap:check-dead-view", "fn g(a: !List[i32], b: !List[i32]) -> i32\n"
                                  "  v := a[0..<1]\n"
                                  "  _ = b!.push(1)\n"
                                  "  v[0]\n"
                                  "end\n"
                                  "fn f(l: !List[i32]) -> i32\n"
                                  "  g(l!, l!)\n"
                                  "end\n"},
    {"bootstrap:check-dead-view", "fn look(v: []i32)\n"
                                  "end\n"
                                  "fn f(l: !List[i32], n: i32)\n"
                                  "  b: [1]i32 = { 1 }\n"
                                  "  v := b[0..<1]\n"
                                  "  for i in 0..<n do\n"
                                  "    _ = l!.push(1)\n"
                                  "    if i == 0 then\n"
                                  "      v = l[0..<1]\n"
                                  "    end\n"
                                  "    look(v)\n"
                                  "  end\n"
                                  "end\n"},
    {"bootstrap:check-moved", "fn mk(l: List[i32]) -> List[i32] rescue OutOfMemory\n"
                              "  l\n"
                              "end\n"
                              "fn f(l: List[i32]) -> usize\n"
                              "  r := mk(l)\n"
                              "  a := r rescue e then\n"
                              "    return 0\n"
                              "  end\n"
                              "  b := r rescue e then\n"
                              "    return 0\n"
                              "  end\n"
                              "  1\n"
                              "end\n"},
    {"bootstrap:check-scratch-escape", "persist p: !List[i32] = List.from(heap, { 1 })\n"
                                       "fn mk(s: !Scratch) -> List[i32], i32\n"
                                       "  a: List[i32] = List.from(s!, { 1 }) rescue e then\n"
                                       "    $.panic(\"x\")\n"
                                       "  end\n"
                                       "  return a, 1\n"
                                       "end\n"
                                       "frame(screen: !Target, scratch: !Scratch)\n"
                                       "  a, b := mk(scratch!)\n"
                                       "  p! = a\n"
                                       "end\n"},
    {"", "fn look(v: []i32)\n"
         "end\n"
         "fn f(l: !List[i32], n: i32)\n"
         "  b: [1]i32 = { 1 }\n"
         "  v := b[0..<1]\n"
         "  for i in 0..<n do\n"
         "    _ = l!.push(1)\n"
         "    v = l[0..<1]\n"
         "    look(v)\n"
         "  end\n"
         "  look(v)\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn look(v: []i32)\n"
                                  "end\n"
                                  "fn f(l: !List[i32], n: i32)\n"
                                  "  b: [1]i32 = { 1 }\n"
                                  "  v := b[0..<1]\n"
                                  "  for i in 0..<n do\n"
                                  "    _ = l!.push(1)\n"
                                  "    if i == 0 then\n"
                                  "      v = l[0..<1]\n"
                                  "    end\n"
                                  "  end\n"
                                  "  look(v)\n"
                                  "end\n"},
    {"", "fn look(v: []i32)\n"
         "end\n"
         "fn f(l: !List[i32], n: i32)\n"
         "  b: [1]i32 = { 1 }\n"
         "  v := b[0..<1]\n"
         "  for i in 0..<n do\n"
         "    look(v)\n"
         "    _ = l!.push(1)\n"
         "    if i == 0 then\n"
         "      v = l[0..<1]\n"
         "      continue\n"
         "    end\n"
         "    v = b[0..<1]\n"
         "  end\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn look(v: []i32)\n"
                                  "end\n"
                                  "fn f(l: !List[i32], n: i32)\n"
                                  "  b: [1]i32 = { 1 }\n"
                                  "  v := b[0..<1]\n"
                                  "  for i in 0..<n do\n"
                                  "    _ = l!.push(1)\n"
                                  "    if i == 0 then\n"
                                  "      v = l[0..<1]\n"
                                  "      continue\n"
                                  "    end\n"
                                  "    if i == 1 then\n"
                                  "      continue\n"
                                  "    end\n"
                                  "    v = b[0..<1]\n"
                                  "  end\n"
                                  "  look(v)\n"
                                  "end\n"},
    {"", "fn look(v: []i32)\n"
         "end\n"
         "fn f(l: !List[i32], n: i32)\n"
         "  v := l[0..<1]\n"
         "  for i in 0..<n do\n"
         "    look(v)\n"
         "    v = l[0..<1]\n"
         "  end\n"
         "  look(v)\n"
         "  _ = l!.push(1)\n"
         "end\n"},
    {"", "fn look(v: []i32)\n"
         "end\n"
         "fn f(l: !List[i32], n: i32)\n"
         "  b: [1]i32 = { 1 }\n"
         "  v := b[0..<1]\n"
         "  while n > 0 do\n"
         "    look(v)\n"
         "    v = l[0..<1]\n"
         "    break if n > 1\n"
         "  end\n"
         "  look(v)\n"
         "end\n"},
    {"", "fn f(l: List[i32], n: i32) -> List[i32], usize\n"
         "  for i in 0..<n do\n"
         "    return l, 1 if i == 3\n"
         "  end\n"
         "  return l, 2\n"
         "end\n"},
    {"bootstrap:check-moved", "fn eat(l: List[i32])\n"
                              "end\n"
                              "fn f(l: List[i32], n: i32)\n"
                              "  for i in 0..<n do\n"
                              "    if i == 3 then\n"
                              "      eat(l)\n"
                              "    end\n"
                              "  end\n"
                              "end\n"},
    {"bootstrap:check-moved", "fn eat(l: List[i32]) -> i32\n"
                              "  1\n"
                              "end\n"
                              "fn f(l: List[i32]) -> i32\n"
                              "  x := eat(l)\n"
                              "  return x if x > 3\n"
                              "  l.len as i32\n"
                              "end\n"},
    {"bootstrap:check-moved", "type Bag = struct\n"
                              "  a: List[i32]\n"
                              "  b: List[i32]\n"
                              "end\n"
                              "fn f(l: List[i32]) -> Bag\n"
                              "  { a = l, b = l }\n"
                              "end\n"},
    {"", "type Bag = struct\n"
         "  a: List[i32]\n"
         "end\n"
         "fn f(l: List[i32], n: i32) -> Bag\n"
         "  if n > 0 then\n"
         "    return { a = l }\n"
         "  end\n"
         "  k := l.len\n"
         "  return { a = l }\n"
         "end\n"},
    {"", "type Bag = struct\n"
         "  a: List[i32]\n"
         "end\n"
         "fn f(b: Bag) -> []i32\n"
         "  b.a[0..<1]\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn grow(l: !List[i32]) -> usize\n"
                                  "  _ = l!.push(1)\n"
                                  "  0\n"
                                  "end\n"
                                  "fn f(l: !List[i32]) -> i32\n"
                                  "  l[0..<1][grow(l!)]\n"
                                  "end\n"},
    {"", "fn grow(l: !List[i32]) -> usize\n"
         "  _ = l!.push(1)\n"
         "  0\n"
         "end\n"
         "fn f(l: !List[i32]) -> i32\n"
         "  l[grow(l!)]\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn grow(l: !List[i32]) -> usize\n"
                                  "  _ = l!.push(1)\n"
                                  "  0\n"
                                  "end\n"
                                  "fn f(l: !List[i32]) -> i32\n"
                                  "  v := l[0..<1]\n"
                                  "  v[grow(l!)]\n"
                                  "end\n"},
    {"bootstrap:check-dead-view", "fn grow(l: !List[u8]) -> i32\n"
                                  "  _ = l!.push(1)\n"
                                  "  1\n"
                                  "end\n"
                                  "fn f(l: !List[u8])\n"
                                  "  b: ![8]u8 = { [_] = 0 }\n"
                                  "  $.print(format(b!, \"{} {}\", l[0..<1], grow(l!)))\n"
                                  "end\n"},
    {"bootstrap:check-dead-view", "fn grow(l: !List[i32]) -> i32\n"
                                  "  _ = l!.push(1)\n"
                                  "  1\n"
                                  "end\n"
                                  "fn f(l: !List[i32]) -> []i32, i32\n"
                                  "  return l[0..<1], grow(l!)\n"
                                  "end\n"},
    {"", "fn grow(l: !List[i32]) -> i32\n"
         "  _ = l!.push(1)\n"
         "  1\n"
         "end\n"
         "fn f(l: !List[i32]) -> i32, []i32\n"
         "  return grow(l!), l[0..<1]\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn grow(l: !List[i32]) -> i32\n"
                                  "  _ = l!.push(1)\n"
                                  "  1\n"
                                  "end\n"
                                  "fn g(x: !i32, n: i32)\n"
                                  "  x! = n\n"
                                  "end\n"
                                  "fn f(l: !List[i32])\n"
                                  "  g(l![0], grow(l!))\n"
                                  "end\n"},
    {"bootstrap:check-dead-view", "fn g(x: !i32, l: !List[i32])\n"
                                  "  _ = l!.push(1)\n"
                                  "  x! = 2\n"
                                  "end\n"
                                  "fn f(l: !List[i32])\n"
                                  "  g(l![0], l!)\n"
                                  "end\n"},
    {"", "fn grow(l: !List[i32]) -> i32\n"
         "  _ = l!.push(1)\n"
         "  1\n"
         "end\n"
         "fn g(n: i32, x: !i32)\n"
         "  x! = n\n"
         "end\n"
         "fn f(l: !List[i32])\n"
         "  g(grow(l!), l![0])\n"
         "end\n"},
    {"", "fn grow(l: !List[i32]) -> i32\n"
         "  _ = l!.push(1)\n"
         "  1\n"
         "end\n"
         "fn g(l: !List[i32], n: i32)\n"
         "  _ = l!.push(n)\n"
         "end\n"
         "fn f(l: !List[i32])\n"
         "  g(l!, grow(l!))\n"
         "  _ = l!.push(grow(l!))\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn growo(l: !List[List[i32]]) -> i32\n"
                                  "  _ = l!.reserve(10)\n"
                                  "  1\n"
                                  "end\n"
                                  "fn f(l: !List[List[i32]])\n"
                                  "  _ = l![0].push(growo(l!))\n"
                                  "end\n"},
    {"bootstrap:check-dead-view", "fn eat(l: List[i32]) -> i32\n"
                                  "  1\n"
                                  "end\n"
                                  "fn g(l: !List[i32], n: i32)\n"
                                  "end\n"
                                  "fn f(n: i32)\n"
                                  "  l: !List[i32] = mk()\n"
                                  "  g(l!, eat(l))\n"
                                  "end\n"
                                  "fn mk() -> List[i32]\n"
                                  "  $.panic(\"x\")\n"
                                  "end\n"},
    {"bootstrap:check-moved", "fn g(v: []i32, m: List[i32])\n"
                              "end\n"
                              "fn f(l: List[i32])\n"
                              "  g(l[0..<1], l)\n"
                              "end\n"},
    {"bootstrap:check-moved", "fn g(m: List[i32], v: []i32)\n"
                              "end\n"
                              "fn f(l: List[i32])\n"
                              "  g(l, l[0..<1])\n"
                              "end\n"},
    {"bootstrap:check-dead-view", "fn g(v: []i32, m: !List[i32])\n"
                                  "end\n"
                                  "fn f(l: !List[i32])\n"
                                  "  g(l, l!)\n"
                                  "end\n"},
    {"", "fn g(v: usize, m: !List[i32])\n"
         "end\n"
         "fn f(l: !List[i32])\n"
         "  g(l.len, l!)\n"
         "end\n"},
    {"", "fn g(a: ![]i32, b: []i32, c: []i32)\n"
         "end\n"
         "fn f(l: !List[i32])\n"
         "  g(l![0..<1], l[1..<2], l[2..<3])\n"
         "  g(l!, l, l)\n"
         "end\n"},
    {"", "fn g(a: !List[i32], b: []i32)\n"
         "end\n"
         "fn f(l: !List[i32], m: !List[i32])\n"
         "  g(l!, m)\n"
         "  g(m!, l)\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn grow(l: !List[i32]) -> i32\n"
                                  "  _ = l!.push(1)\n"
                                  "  1\n"
                                  "end\n"
                                  "type R = struct\n"
                                  "  n: i32\n"
                                  "end\n"
                                  "fn g(r: R, v: []i32, n: i32)\n"
                                  "end\n"
                                  "fn f(l: !List[i32], r: R)\n"
                                  "  r.g(l[0..<1], grow(l!))\n"
                                  "end\n"},
    {"", "fn id[T](x: T) -> T\n"
         "  x\n"
         "end\n"
         "fn f(p: []i32, l: List[i32], o: ?[]i32) -> usize\n"
         "  a := id(p[0..<1])\n"
         "  b := id(l[0..<1])\n"
         "  c := id(o)\n"
         "  a.len + b.len\n"
         "end\n"},
    {"", "fn may[T](x: T, on: bool) -> ?T\n"
         "  if on then\n"
         "    return x\n"
         "  end\n"
         "  none\n"
         "end\n"
         "fn f(p: []i32) -> usize\n"
         "  v := may(p, true) or p\n"
         "  v.len\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn id[T](x: T) -> ?T\n"
                                  "  x\n"
                                  "end\n"
                                  "fn f(l: !List[i32]) -> usize\n"
                                  "  v := id(l[0..<1])\n"
                                  "  _ = l!.push(1)\n"
                                  "  match v do\n"
                                  "  some(x) then\n"
                                  "    return x.len\n"
                                  "  end\n"
                                  "  none then\n"
                                  "    return 0\n"
                                  "  end\n"
                                  "  end\n"
                                  "end\n"},
    {"bootstrap:check-stored-view", "fn boxed[T](x: T) -> [2]T\n"
                                    "  { x, x }\n"
                                    "end\n"
                                    "fn f(s: !Scratch)\n"
                                    "  a := boxed(s)\n"
                                    "end\n"},
    {"", "fn boxed[T](x: T) -> [2]T\n"
         "  { x, x }\n"
         "end\n"
         "fn f(n: i32) -> i32\n"
         "  a := boxed(n)\n"
         "  a[0]\n"
         "end\n"},
    {"bootstrap:check-stored-view", "fn boxed[T](x: T, y: !T)\n"
                                    "end\n"
                                    "fn f(d: !$.graphics.TextDesc)\n"
                                    "  boxed(d, d!)\n"
                                    "end\n"},
    {"bootstrap:check-dead-view", "persist l: !List[i32] = List.from(heap, { 1 })\n"
                                  "fn g(v: []i32, l: !List[i32])\n"
                                  "end\n"
                                  "frame(screen: !Target, scratch: !Scratch)\n"
                                  "  g(l[0..<1], l!)\n"
                                  "end\n"},
    {"bootstrap:check-moved", "fn f(l: List[i32]) -> usize\n"
                              "  match some(l) do\n"
                              "  some(x) then\n"
                              "    _ = x.len\n"
                              "  end\n"
                              "  none then\n"
                              "  end\n"
                              "  end\n"
                              "  l.len\n"
                              "end\n"},
    {"bootstrap:check-moved", "fn f(a: ?List[i32], b: List[i32]) -> usize\n"
                              "  x := a or b\n"
                              "  b.len\n"
                              "end\n"},
    {"bootstrap:check-moved", "fn eat(x: ?List[i32])\n"
                              "end\n"
                              "fn f(a: ?List[i32], b: List[i32])\n"
                              "  eat(some(a or b))\n"
                              "  eat(a)\n"
                              "end\n"},
    {"bootstrap:check-dead-view", "fn f(l: !List[i32]) -> i32\n"
                                  "  o := some(l[0..<1])\n"
                                  "  _ = l!.push(1)\n"
                                  "  match o do\n"
                                  "  some(v) then\n"
                                  "    return v[0]\n"
                                  "  end\n"
                                  "  none then\n"
                                  "    return 0\n"
                                  "  end\n"
                                  "  end\n"
                                  "end\n"},
    {"bootstrap:check-view-return", "fn f(n: i32) -> ?[]i32\n"
                                    "  b: [2]i32 = { 1, 2 }\n"
                                    "  some(b[0..<1])\n"
                                    "end\n"},
    {"bootstrap:check-view-return", "fn f(n: i32) -> ?[]i32\n"
                                    "  b: [2]i32 = { 1, 2 }\n"
                                    "  b\n"
                                    "end\n"},
    {"bootstrap:check-scratch-escape", "fn f(n: i32, s: !Scratch) -> ?List[i32]\n"
                                       "  l: List[i32] = List.from(s!, { 1 }) rescue e then\n"
                                       "    return none\n"
                                       "  end\n"
                                       "  some(l)\n"
                                       "end\n"},
    {"bootstrap:check-scratch-escape", "persist p: !List[i32] = List.from(heap, { 1 })\n"
                                       "fn mk() -> ?List[i32]\n"
                                       "  none\n"
                                       "end\n"
                                       "frame(screen: !Target, scratch: !Scratch)\n"
                                       "  l: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
                                       "  p! = mk() or l\n"
                                       "end\n"},
    {"bootstrap:check-scratch-escape", "persist p: !List[List[i32]] = List.from(heap, {})\n"
                                       "frame(screen: !Target, scratch: !Scratch)\n"
                                       "  l: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
                                       "  _ = p!.push(l)\n"
                                       "end\n"},
    {"bootstrap:check-scratch-escape", "type Bag = struct\n"
                                       "  a: ?List[i32] = none\n"
                                       "end\n"
                                       "persist p: !Bag = {}\n"
                                       "frame(screen: !Target, scratch: !Scratch)\n"
                                       "  l: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
                                       "  p!.a = l\n"
                                       "end\n"},
    {"bootstrap:check-scratch-escape", "persist p: !List[i32] = List.from(heap, { 1 })\n"
                                       "frame(screen: !Target, scratch: !Scratch)\n"
                                       "  l: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
                                       "  match some(l) do\n"
                                       "  some(x) then\n"
                                       "    p! = x\n"
                                       "  end\n"
                                       "  none then\n"
                                       "  end\n"
                                       "  end\n"
                                       "end\n"},
    {"bootstrap:check-stored-view", "persist p: ?[]i32 = none\n"},
    {"bootstrap:check-dead-view", "fn two(xs: []i32) -> []i32, i32\n"
                                  "  return xs[0..<1], 1\n"
                                  "end\n"
                                  "fn f(l: !List[i32]) -> i32\n"
                                  "  v, n := two(l)\n"
                                  "  _ = l!.push(1)\n"
                                  "  v[0]\n"
                                  "end\n"},
    {"bootstrap:check-view-return", "fn two(xs: []i32) -> []i32, i32\n"
                                    "  return xs[0..<1], 1\n"
                                    "end\n"
                                    "fn f(n: i32) -> []i32, i32\n"
                                    "  a: [2]i32 = { 1, 2 }\n"
                                    "  two(a)\n"
                                    "end\n"},
    {"bootstrap:check-dead-view", "fn both[T](x: T, y: T) -> T, T\n"
                                  "  return x, y\n"
                                  "end\n"
                                  "fn f(l: !List[i32], m: []i32) -> i32\n"
                                  "  a, b := both(m, l[0..<1])\n"
                                  "  _ = l!.push(1)\n"
                                  "  b[0]\n"
                                  "end\n"},
    {"bootstrap:check-view-return", "fn pick[T](x: T, y: T) -> T\n"
                                    "  y\n"
                                    "end\n"
                                    "fn f(m: []i32) -> []i32\n"
                                    "  a: [2]i32 = { 1, 2 }\n"
                                    "  pick(m, a[0..<1])\n"
                                    "end\n"},
    {"bootstrap:check-dead-view", "fn pick[T](x: T, y: T) -> ?T\n"
                                  "  some(y)\n"
                                  "end\n"
                                  "fn f(m: []i32, l: !List[i32]) -> usize\n"
                                  "  v := pick(m, l[0..<1])\n"
                                  "  _ = l!.push(1)\n"
                                  "  w := v or m\n"
                                  "  w.len\n"
                                  "end\n"},
    {"bootstrap:check-moved", "fn both(x: List[i32], n: i32) -> List[i32], i32\n"
                              "  return x, n\n"
                              "end\n"
                              "fn f(l: List[i32]) -> usize\n"
                              "  a, b := both(l, 1)\n"
                              "  l.len\n"
                              "end\n"},
    {"bootstrap:check-move-out", "fn f(o: !?List[i32]) -> usize\n"
                                 "  match o do\n"
                                 "    some(l) then\n"
                                 "      k := l\n"
                                 "      return k.len\n"
                                 "    end\n"
                                 "    none then\n"
                                 "      return 0\n"
                                 "    end\n"
                                 "  end\n"
                                 "end\n"},
    {"bootstrap:check-move-out", "persist p: !?List[i32] = none\n"
                                 "fn eat(l: List[i32])\n"
                                 "end\n"
                                 "frame(screen: !Target, scratch: !Scratch)\n"
                                 "  match p do\n"
                                 "    some(l) then\n"
                                 "      eat(l)\n"
                                 "    end\n"
                                 "    none then\n"
                                 "    end\n"
                                 "  end\n"
                                 "end\n"},
    {"", "fn n[T](x: T) -> usize\n"
         "  1\n"
         "end\n"
         "fn f(s: !Scratch) -> usize\n"
         "  n(s)\n"
         "end\n"},
    {"bootstrap:check-moved", "fn id(x: List[i32]) -> List[i32]\n"
                              "  x\n"
                              "end\n"
                              "fn f(l: List[i32]) -> List[i32], List[i32]\n"
                              "  return id(l), l\n"
                              "end\n"},
    {"bootstrap:check-moved", "type B = struct\n"
                              "  a: ?List[i32]\n"
                              "  b: ?List[i32]\n"
                              "end\n"
                              "fn f(l: List[i32]) -> B\n"
                              "  { a = some(l), b = some(l) }\n"
                              "end\n"},
    {"bootstrap:check-moved", "fn f(l: List[i32])\n"
                              "  a: [2]?List[i32] = { some(l), some(l) }\n"
                              "end\n"},
    {"bootstrap:check-scratch-escape", "persist p: !List[i32] = List.from(heap, { 1 })\n"
                                       "fn id[T](x: T) -> T\n"
                                       "  x\n"
                                       "end\n"
                                       "frame(screen: !Target, scratch: !Scratch)\n"
                                       "  l: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
                                       "  p! = id(l)\n"
                                       "end\n"},
    {"", "fn swap[T](a: !T, b: !T)\n"
         "  t := a\n"
         "  a! = b\n"
         "  b! = t\n"
         "end\n"
         "fn f()\n"
         "  x: !i32 = 1\n"
         "  y: !i32 = 2\n"
         "  swap(x!, y!)\n"
         "end\n"},
    {"bootstrap:check-dead-view", "fn f(l: !List[i32]) -> usize\n"
                                  "  v := l[0..<1]\n"
                                  "  l! = mk(v)\n"
                                  "  v.len\n"
                                  "end\n"
                                  "fn mk(v: []i32) -> List[i32]\n"
                                  "  $.panic(\"x\")\n"
                                  "end\n"},
};

/* Ch1 3.2.1 and ch2 17.2.1: a type's least literal, and where a string widens. */
static const band3_case literal_cases[] = {
    {"bootstrap:check-mismatch", "fn f(p: []u8) -> usize\n"
                                 "  v := p\n"
                                 "  v = \"abc\"\n"
                                 "  v.len\n"
                                 "end\n"},
    {"bootstrap:check-mismatch", "fn f(p: ?[]u8) -> usize\n"
                                 "  v := p or \"abc\"\n"
                                 "  v.len\n"
                                 "end\n"},
    {"", "fn f[T](p: T, n: []u8, m: ?[]u8) -> usize\n"
         "  n.len\n"
         "end\n"
         "fn g(n: i32) -> usize\n"
         "  f(n, \"abc\", \"de\")\n"
         "end\n"},
    {"", "fn f(p: []u8) -> []u8, ?[]u8\n"
         "  return \"abc\", \"de\"\n"
         "end\n"},
    {"", "fn f(p: []u8) -> ?[]u8 rescue OutOfMemory\n"
         "  \"abc\"\n"
         "end\n"},
    {"bootstrap:check-literal-range", "const A: i8 = -129\n"},
    {"bootstrap:check-literal-range", "const A: i8 = 128\n"},
    {"bootstrap:check-constant-overflow", "const A: i8 = -(-128)\n"},
    {"bootstrap:check-literal-range", "const A: i8 = -(128)\n"},
    {"", "const A: i8 = -128\nconst B: i32 = -2147483648\n"
         "const C: i64 = -9223372036854775808\n"},
    {"bootstrap:check-literal-range", "const C: i64 = -9223372036854775809\n"},
    {"bootstrap:check-literal-range", "const C: i64 = 9223372036854775808\n"},
    {"bootstrap:check-constant-overflow", "const C: i64 = -(-9223372036854775808)\n"},
    {"bootstrap:check-operator", "const A: u8 = -1\n"},
};

/* ch2 7.1.1 (#177): a function type keeps its parameters' marks. The programs
   it refuses are in the reject corpus; these are their accepted neighbours. */
static const struct {
    const char *code;
    const char *body;
} mark_cases[] = {
    /* called through a value, with the mark a direct call takes */
    {"", "fn cut(xs: !List[i32])\n  xs!.truncate(0)\nend\n"
         "fn f(xs: !List[i32])\n  g := cut\n  g(xs!)\nend\n"},
    {"bootstrap:check-dead-view", "fn cut(xs: !List[i32])\n  xs!.truncate(0)\nend\n"
                                  "fn f(xs: !List[i32]) -> i32\n"
                                  "  g := cut\n  v := xs[0..<1]\n  g(xs!)\n  v[0]\nend\n"},
    /* passed, stored in a field and returned */
    {"", "fn hurt(r: !Rock)\n  r!.radius -= 1.0\nend\n"
         "fn each(xs: ![]Rock, act: fn(!Rock))\n"
         "  for i in 0..<xs.len do\n    act(xs![i])\n  end\nend\n"
         "fn f(xs: ![]Rock)\n  each(xs!, hurt)\nend\n"},
    {"", "type Hook = struct\n  run: fn(!Rock)\nend\n"
         "fn hurt(r: !Rock)\n  r!.radius -= 1.0\nend\n"
         "fn pick() -> fn(!Rock)\n  hurt\nend\n"
         "fn f(r: !Rock)\n  h: Hook = { run = pick() }\n  g := h.run\n  g(r!)\nend\n"},
    /* only the marked parameter takes one */
    {"", "fn copy(to: ![]i32, from: []i32)\n  to![0] = from[0]\nend\n"
         "fn f(to: ![]i32, from: []i32)\n  g := copy\n  g(to!, from)\nend\n"},
    {"bootstrap:check-mismatch", "fn copy(to: ![]i32, from: []i32)\n  to![0] = from[0]\nend\n"
                                 "fn run(act: fn([]i32, ![]i32))\nend\nfn f()\n  run(copy)\nend\n"},
    /* through a generic's parameter and an interface's member */
    {"", "fn zero(xs: ![]i32)\n  xs![0] = 0\nend\n"
         "fn on[T](xs: ![]T, act: fn(![]T))\n  act(xs!)\nend\n"
         "fn f(xs: ![]i32)\n  on(xs!, zero)\nend\n"},
    {"", "type Fill[T] = interface\n  fn fill(v: T, out: ![]f32)\nend\n"
         "fn fill(v: Rock, out: ![]f32)\n  out![0] = v.radius\nend\n"
         "impl Rock: Fill[Rock]\n"
         "fn once[T: Fill[T]](v: T, out: ![]f32)\n  fill(v, out!)\nend\n"},
};

/* ch4 12.2.1, 12.2.2 (#197): a const holds an array or a struct literal. */
#define LEVEL "type Level = struct\n  lives: i32 = START\n  speed: f32 = calc()\nend\n"
#define CALC "const START: i32 = 3\nfn calc() -> f32\n  1.0\nend\n"
static const band3_case built_cases[] = {
    /* each may name a later one, at any depth, and a default may name one too */
    {"", "const ALL: [2]Pair = { ONE, { b = { 3, [_] = N } } }\n"
         "const ONE: Pair = { a = 1 }\n"
         "type Pair = struct\n  a: i32 = N * 2\n  b: [3]i32 = ROW\nend\n"
         "const ROW: [3]i32 = { [_] = N }\nconst N: i32 = 4\n"},
    {"", "const A: [2]?i32 = { 1, 2 }\nconst B: [2][2]bool = { { true, false }, { [_] = 1 < N } }\n"
         "const N: i32 = 4\n"},
    {"", "const A: [2]string = { \"a\", \"b\" }\nconst B: [2]string = (A)\n"},
    /* 12.2.2 (#302): the length and the bytes of a string fold, and a slice does not */
    {"", "const A: string = \"\\u{e9}b\"\nconst B: [A.len - 2]u8 = { A[2] }\n"
         "const C: [\"\\u{e9}\".len - 1]u8 = { \"x\"[B[0] as usize - 98] }\n"},
    {"bootstrap:check-constant-bounds", "const A: string = \"ab\"\nconst B: u8 = A[A.len]\n"},
    {"bootstrap:check-constant-bounds", "const A: u8 = \"\"[0]\n"},
    {"bootstrap:check-not-constant",
     "fn text() -> string\n  \"a\"\nend\nconst A: usize = text().len\n"},
    {"bootstrap:check-not-constant", "const A: string = \"ab\"\nconst B: []u8 = A[0..<1]\n"},
    /* only the default a literal takes has to fold, and only in a constant */
    {"", CALC LEVEL "const A: Level = { speed = 2.0 }\nfn f() -> Level\n  {}\nend\n"},
    {"bootstrap:check-not-constant", CALC LEVEL "const A: [1]Level = { { lives = 2 } }\n"},
    {"bootstrap:check-not-constant", CALC "const A: [2]f32 = { 1.0, calc() }\n"},
    /* 12.2.3 (#295): a variant that holds nothing, and `none`, written or as a default */
    {"", "const A: [1]?i32 = { none }\nconst B: ?[]i32 = none\nconst C: ?i32 = (A[0])\n"},
    {"", "const A: [1]Shape = { Shape.point }\nconst B: ?Shape = Shape.point\n"
         "const C = Shape.point\nconst D: Shape = A[0]\n"},
    {"", "const A: [2]$.input.Key = { $.input.Key.w, $.input.Key.up }\n"},
    {"", "type Aim = struct\n  dir: f64\n  at: ?f64 = none\n  shape: Shape = Shape.point\n"
         "  blend: $.graphics.Blend = $.graphics.Blend.additive\nend\n"
         "const A: Aim = { dir = 1.0 }\nconst B: [2]?Aim = { none, { dir = 2.0, at = 3.0 } }\n"},
    {"bootstrap:check-not-constant", "const R: f32 = 1.0\nconst A: Shape = Shape.circle(R)\n"},
    {"bootstrap:check-not-constant", "const A: $.Color = $.rgb8(1, 2, 3)\n"},
    {"bootstrap:check-constant-cycle", "type S = enum\n  a\n  b([N.len]u8)\nend\n"
                                       "const N: [2]S = { S.a, S.a }\n"},
    /* 12.2.4 (#342): the canvas's size, its components, and what is computed from either */
    {"", "const A: $.vec2 = $.graphics.canvas_size\nconst B = $.graphics.canvas_size\n"
         "const C: [A.x as usize - 1279]u8 = { 7 }\nconst D: [B.y as usize - 719]u8 = { 7 }\n"
         "const E: [$.graphics.canvas_size.x as usize - 1279]u8 = { 7 }\n"},
    {"", "const A: $.vec2 = -($.graphics.canvas_size * 0.5 - B) + B\n"
         "const B: $.vec2 = $.graphics.canvas_size\n"
         "fn f(x: [A.x as usize]u8, y: [A.y as usize]u8) -> [1920]u8\n  x\nend\n"
         "fn g(x: [A.x as usize]u8, y: [A.y as usize]u8) -> [1080]u8\n  y\nend\n"},
    {"bootstrap:check-mismatch", "const A: f32 = $.graphics.canvas_size.y / 2.0\n"
                                 "fn f(x: [A as usize]u8) -> [361]u8\n  x\nend\n"},
    {"", "type Box = struct\n  at: ?$.vec2 = none\n  size: $.vec2 = $.graphics.canvas_size\nend\n"
         "const A: [2]Box = { {}, { size = $.graphics.canvas_size * 2.0 } }\n"
         "fn f(x: [A[0].size.x as usize]u8) -> [1280]u8\n  x\nend\n"
         "fn g(x: [A[1].size.y as usize]u8) -> [1440]u8\n  x\nend\n"},
    {"bootstrap:check-constant-cast", "const A: i8 = $.graphics.canvas_size.x as i8\n"},
    {"bootstrap:check-not-constant", "const A: $.vec2 = $.vec2(1.0, 2.0)\n"},
    {"bootstrap:check-not-constant",
     "const A: $.vec2 = $.graphics.canvas_size + $.vec2(1.0, 2.0)\n"},
    {"bootstrap:check-not-constant", "const A: f32 = $.vec2(1.0, 2.0).x\n"},
    {"bootstrap:check-not-constant", "const A: $.graphics.Font = $.graphics.default_font\n"},
    /* 12.9: a cast between floats rounds, and one too large for f32 is an infinity */
    {"", "const A: f64 = 16777217.0\nconst B: f32 = A as f32\n"
         "const C: [B as usize - 16777215]u8 = { 7 }\n"},
    {"", "const A: f64 = 1.0e300\nconst B: f32 = A as f32\n"},
    {"bootstrap:check-constant-cast", "const A: f64 = 1.0e300\nconst B: f32 = A as f32\n"
                                      "const C: i32 = B as i32\n"},
    /* what a value in one does wrong, it does as any constant */
    {"bootstrap:check-constant-division", "const A: [2]i32 = { 1, 1 / 0 }\n"},
    {"bootstrap:check-constant-overflow", "const A: [2]i8 = { [_] = 100 + 100 }\n"},
    {"bootstrap:check-constant-cast", "const N: i32 = 300\nconst A: [1]u8 = { N as u8 }\n"},
    {"bootstrap:check-constant-division", "type D = struct\n  n: i32 = 1 / 0\nend\n"
                                          "const A: [2]D = { {}, {} }\n"},
    {"bootstrap:check-literal-arity", "const A: [3]i32 = { 1, 2 }\n"},
    {"bootstrap:check-untyped-literal", "const A = { 1, 2 }\n"},
    /* a zero-length array lets a default reach its own type */
    {"bootstrap:check-constant-cycle", "type S = struct\n  k: [0]S = K\nend\n"
                                       "const K: [0]S = { [_] = {} }\n"},
    {"bootstrap:check-not-constant", "type S = struct\n  k: [0]S = { [_] = {} }\nend\n"
                                     "const K: S = {}\n"},
    /* reading an element, a field or a len folds, at any depth and in any order */
    {"", "fn f(a: [SIZES[0]]u8, b: [SIZES[1] * SIZES.len]u8) -> usize\n  a.len\nend\n"
         "const SIZES: [2]usize = { 3, N }\nconst N: usize = 2\n"
         "fn g() -> usize\n  f({ 1, 2, 3 }, { 1, 2, 3, 4 })\nend\n"},
    {"", "type Big = struct\n  a: [X[0].size + X[1].size + X[0].buf.len + X[2].size]u8\nend\n"
         "const X: [3]Small = { {}, { size = 5 }, { buf = { 1, 2 } } }\n"
         "type Small = struct\n  size: usize = 3\n  buf: [N[1]]u8 = { [_] = 0 }\nend\n"
         "const N: [2]usize = { 1, 2 }\n"},
    {"", "const F: [4]usize = { 1, [_] = 7 }\nconst G: [F[3]]i32 = { [_] = 0 }\n"
         "fn f() -> [7]i32\n  G\nend\n"},
    {"bootstrap:check-constant-bounds", "const A: [1]i32 = { 1 }\nconst B: i32 = A[1]\n"},
    /* a distinct number folds as its base does */
    {"", "type M = distinct usize\nconst N: usize = 3\nconst X: M = N as M\n"
         "fn f(a: [X as usize]u8) -> [3]u8\n  a\nend\n"},
    {"bootstrap:check-mismatch",
     "type M = distinct usize\nconst N: usize = 3\nconst X: M = N as M\n"
     "fn f(a: [X as usize]u8) -> [4]u8\n  a\nend\n"},
    /* no view, and no `or` on an optional; `or` on a bool is as it was */
    {"bootstrap:check-not-constant", "const A: [1][2]i32 = { { 1, 2 } }\nconst B: ?[]i32 = A[0]\n"},
    {"bootstrap:check-not-constant", "const A: [1]?usize = { 7 }\nconst B: [1]i32 = { 1 }\n"
                                     "const C: i32 = B[A[0] or 9]\n"},
    {"bootstrap:check-not-constant", "const A: [1]?usize = { 7 }\nfn f(x: [A[0] or 0]u8)\nend\n"},
    {"", "const T: bool = true\nconst B: bool = T or false\n"},
    /* a constant that failed says so once */
    {"bootstrap:check-constant-division", "const A: [1]usize = { 1 / 0 }\n"
                                          "fn f(xs: [A[0]]u8)\nend\n"},
    {"bootstrap:check-not-constant", "const A: [1]i32 = { 1 }\n"
                                     "fn f(i: usize) -> i32\n  b: [A[i]]i32 = {}\n  0\nend\n"},
    {"bootstrap:check-constant-cycle", "const A: [2]i32 = { 1, A[0] }\n"},
    {"bootstrap:check-constant-cycle", "const A: [A.len]i32 = { 1 }\n"},
    {"bootstrap:check-constant-cycle", "type S = struct\n  a: [0]T\n  n: [K[0].z]u8\nend\n"
                                       "type T = struct\n  s: [0]S\n  z: usize\nend\n"
                                       "const K: [1]T = { { s = {}, z = 1 } }\n"},
    {"", "const A: [2]i32 = { 1, 2 }\nfn f(xs: []i32) -> i32\n  xs[0] + A[1]\nend\n"
         "fn g() -> i32\n  s: i32 = f(A) + f(A[1..<2])\n  for x in A do\n    s += x\n  end\n"
         "  s\nend\n"},
    {"bootstrap:check-index", "const N: i32 = 1\nfn f() -> i32\n  N[0]\nend\n"},
    /* and nothing writes one */
    {"bootstrap:check-unmarked-mutation", "const A: [1]i32 = { 1 }\nfn f()\n  A[0] = 2\nend\n"},
    {"bootstrap:check-immutable", "const A: [1]i32 = { 1 }\nfn f()\n  A![0] = 2\nend\n"},
    {"bootstrap:check-immutable", "const A: [1]i32 = { 1 }\nfn g(xs: ![]i32)\nend\n"
                                  "fn f()\n  g(A!)\nend\n"},
};

static void check_review(void) {
    for (size_t i = 0; i < sizeof built_cases / sizeof built_cases[0]; i++) {
        expect_whole(built_cases[i].body, built_cases[i].code);
    }
    for (size_t i = 0; i < sizeof mark_cases / sizeof mark_cases[0]; i++) {
        expect_whole(mark_cases[i].body, mark_cases[i].code);
    }
    for (size_t i = 0; i < sizeof wrapped_cases / sizeof wrapped_cases[0]; i++) {
        expect_whole(wrapped_cases[i].body, wrapped_cases[i].code);
    }
    for (size_t i = 0; i < sizeof literal_cases / sizeof literal_cases[0]; i++) {
        expect_whole(literal_cases[i].body, literal_cases[i].code);
    }
}

/* Band 4 (#146): the mapping, and a program of more than one module. */

static const char geo_source[] = "library geo\n"
                                 "pub const SIDES: usize = 4\n"
                                 "pub fn area() -> f32\n  1.0\nend\n";

static void check_supply(void) {
    static const test_file program[] = {
        {"main.ludo", "use \"geo\"\n", 0},
        {"libs/geo/geo.ludo", geo_source, 0},
        {"libs/geo-fork/root.ludo", geo_source, 0},
    };
    const ludo_diagnostic *refused = NULL;
    size_t count = 0;

    /* ch4 7.4, 6.5: refused when it is supplied, and both claims are places. */
    ludo_session *session = NULL;
    test_program files;
    LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
    LUDO_CHECK(test_program_parse(session, program, 3, &files));
    LUDO_CHECK(ludo_session_supply(session, &files.mapping, &refused, &count) ==
               LUDO_FRONTEND_MISUSE);
    LUDO_CHECK(count == 1);
    if (count == 1) {
        LUDO_CHECK(strcmp(refused[0].code, "bootstrap:check-duplicate-library") == 0);
        LUDO_CHECK(strcmp(refused[0].entity, "geo") == 0);
        LUDO_CHECK(refused[0].primary.file == files.files[2]->id);
        LUDO_CHECK(refused[0].secondary_count == 1 &&
                   refused[0].secondary[0].span.file == files.files[1]->id);
    }
    /* Nothing was supplied, so a mapping without the second claim still can
       be; a second one after it cannot, and it is the caller's error. */
    files.mapping.file_count = 2;
    LUDO_CHECK(ludo_session_supply(session, &files.mapping, &refused, &count) == LUDO_FRONTEND_OK);
    LUDO_CHECK(refused == NULL && count == 0);
    LUDO_CHECK(ludo_session_supply(session, &files.mapping, &refused, &count) ==
               LUDO_FRONTEND_MISUSE);
    LUDO_CHECK(refused == NULL && count == 0);
    ludo_session_destroy(session);

    /* A mapping that names a file or a directory it does not hold. */
    LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
    LUDO_CHECK(test_program_parse(session, program, 2, &files));
    files.directory_of[1] = 9;
    LUDO_CHECK(ludo_session_supply(session, &files.mapping, &refused, &count) ==
               LUDO_FRONTEND_MISUSE);
    files.directory_of[1] = 2;
    files.mapping.file_count = 3;
    LUDO_CHECK(ludo_session_supply(session, &files.mapping, &refused, &count) ==
               LUDO_FRONTEND_MISUSE);
    LUDO_CHECK(refused == NULL && count == 0);
    ludo_session_destroy(session);
}

static void check_modules(void) {
    /* ch4 4.5: a `use` cycle is no error, and neither is a file that uses
       itself. The `library` line may come after the names (ch4 2.2.1). */
    static const test_file program[] = {
        {"main.ludo",
         "use \"geo\"\nuse \"./a.ludo\"\n"
         "const N: usize = geo.SIDES * 2\n"
         "fn f(xs: [N]f32, p: a.Pair) -> f32\n  geo := xs[0]\n  geo + p.x\nend\n",
         0},
        {"a.ludo",
         "use \"./b.ludo\"\nuse \"./a.ludo\"\n"
         "pub type Pair = struct\n  x: f32\nend\n"
         "pub fn twice(n: i32) -> i32\n  b.next(n) + a.one()\nend\n"
         "pub fn one() -> i32\n  1\nend\n",
         0},
        {"b.ludo", "use \"./a.ludo\"\npub fn next(n: i32) -> i32\n  n + a.one()\nend\n", 0},
        {"libs/geo/geo.ludo", geo_source, 0},
        {"libs/unused/unused.ludo", "library unused\nfn broken() -> i32\nend\n", 0},
    };
    ludo_session *session = NULL;
    test_program files;
    LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
    const ludo_checked_program *checked = test_program_check(session, program, 5, &files);
    LUDO_CHECK(checked != NULL);
    if (checked != NULL) {
        LUDO_CHECK(checked->diagnostic_count == 0);

        /* The program is what the entry file reaches: a module follows those
           it uses, the entry file is last and its node ids are its own. */
        LUDO_CHECK(checked->module_count == 4);
        LUDO_CHECK(checked->modules[0].file == files.files[3]);
        LUDO_CHECK(checked->modules[1].file == files.files[2]);
        LUDO_CHECK(checked->modules[2].file == files.files[1]);
        LUDO_CHECK(checked->modules[3].file == files.files[0] && checked->modules[3].base == 0);
        LUDO_CHECK(ludo_program_module(checked, checked->ast.count) == NULL);

        /* What #147 and #148 read: a `use` and the name it binds point at the
           module, and the access through it at the declaration. */
        ludo_node_id area = ludo_checked_lookup(checked, "geo.area", 8);
        size_t length = 0;
        LUDO_CHECK(ludo_program_module(checked, area) == &checked->modules[0]);
        const char *text = ludo_program_text(checked, area, &length);
        LUDO_CHECK(length == 4 && memcmp(text, "area", 4) == 0);
        LUDO_CHECK(ludo_checked_lookup(checked, "area", 4) == 0);
        LUDO_CHECK(ludo_checked_lookup(checked, "b.next", 6) == 0);
        ludo_node_id use = checked->ast.nodes[checked->ast.root].first_child;
        LUDO_CHECK(checked->facts[use].ref == LUDO_REF_MODULE);
        LUDO_CHECK(ludo_program_module(checked, checked->facts[use].target) ==
                   &checked->modules[0]);
        LUDO_CHECK(checked->facts[ludo_checked_lookup(checked, "f", 1)].state ==
                   LUDO_CHECK_CHECKED);
    }
    ludo_session_destroy(session);

    /* A session with no mapping: a library use names nothing (ch4 7.2). */
    expect("use \"geo\"\n", "bootstrap:check-unknown-library");
}

/* ---- Band 5 (#147): the entry file's top level, and what outlives a frame ----
   Each case is a whole entry file, and "pending" is one a later band still
   owns. */
static const struct {
    const char *code;
    const char *source;
} band5_cases[] = {
    /* a statement is a program (ch5 2.8) */
    {"", "$.print(\"hi\")\n"},
    /* bytes */
    {"", "type T = struct\n"
         "  text: [3]u8 = { [_] = 65 }\n"
         "end\n"
         "fn show(t: T)\n"
         "  $.print(t.text)\n"
         "  $.print(t.text[0..<2])\n"
         "end\n"},
    /* print's argument */
    {"bootstrap:check-mismatch", "$.print(true)\n"},
    /* print's arity */
    {"bootstrap:check-arity", "$.print(\"a\", \"b\")\n"},
    /* a string widens at parameter position (ch2 17.2) */
    {"", "fn size(text: []u8) -> usize\n"
         "  text.len\n"
         "end\n"
         "n := size(\"four\")\n"},
    /* a literal's bytes are no one's to kill */
    {"", "fn same(text: []u8) -> []u8\n"
         "  text\n"
         "end\n"
         "word := \"a\"\n"
         "view := same(word)\n"
         "word = \"b\"\n"
         "$.print(view)\n"},
    /* statements run in order */
    {"", "n: i32 = 1\n"
         "n += 1\n"
         "while n < 5 do\n"
         "  n += 1\n"
         "end\n"
         "m := n * 2\n"
         "$.print(\"two\") if m > 2\n"},
    /* a binding below its use */
    {"bootstrap:check-unknown-name", "m := n\n"
                                     "n: i32 = 1\n"},
    /* a function sees no top-level binding */
    {"bootstrap:check-unknown-name", "n: i32 = 1\n"
                                     "fn f() -> i32\n"
                                     "  n\n"
                                     "end\n"},
    /* nothing to return from */
    {"bootstrap:check-top-level-return", "return\n"},
    /* nothing to propagate to */
    {"bootstrap:check-top-level-return", "type Bad = enum\n"
                                         "  bad\n"
                                         "end\n"
                                         "fn get() -> i32 rescue Bad\n"
                                         "  1\n"
                                         "end\n"
                                         "n := get() rescue return\n"},
    /* the failure handled */
    {"", "type Bad = enum\n"
         "  bad\n"
         "end\n"
         "fn get() -> i32 rescue Bad\n"
         "  1\n"
         "end\n"
         "n := get() rescue 0\n"
         "persist m: i32 = get() rescue 2\n"},
    /* moved at top level */
    {"bootstrap:check-moved", "fn eat(xs: List[i32]) -> usize\n"
                              "  xs.len\n"
                              "end\n"
                              "fn go(xs: List[i32])\n"
                              "  a := eat(xs)\n"
                              "  b := eat(xs)\n"
                              "end\n"},
    /* the style */
    {"", "$.graphics.set_canvas($.graphics.Style.smooth)\n"},
    /* a style is a value */
    {"", "fn pick(s: $.graphics.Style) -> $.graphics.Style\n"
         "  s\n"
         "end\n"
         "type T = struct\n"
         "  style: $.graphics.Style = $.graphics.Style.crisp\n"
         "end\n"},
    /* no such style */
    {"bootstrap:check-unknown-variant", "$.graphics.set_canvas($.graphics.Style.soft)\n"},
    /* the style twice */
    {"bootstrap:check-canvas-site", "$.graphics.set_canvas($.graphics.Style.crisp)\n"
                                    "$.graphics.set_canvas($.graphics.Style.crisp)\n"},
    /* the style in a function */
    {"bootstrap:check-canvas-site", "fn f()\n"
                                    "  $.graphics.set_canvas($.graphics.Style.crisp)\n"
                                    "end\n"},
    /* the style in a branch */
    {"bootstrap:check-canvas-site", "if true then\n"
                                    "  $.graphics.set_canvas($.graphics.Style.crisp)\n"
                                    "end\n"},
    /* the style if */
    {"bootstrap:check-canvas-site", "$.graphics.set_canvas($.graphics.Style.crisp) if true\n"},
    /* the style computed */
    {"bootstrap:check-canvas-style", "fn pick() -> $.graphics.Style\n"
                                     "  $.graphics.Style.crisp\n"
                                     "end\n"
                                     "$.graphics.set_canvas(pick())\n"},
    /* the rest of the facades */
    {"pending", "fn f()\n"
                "  $.graphics.decode_font(1)\n"
                "end\n"},
    /* persist */
    {"", "persist tick: !u64 = 0\n"
         "persist name: !TextBuf[32] = {}\n"
         "persist rock: Rock = { radius = 1.0 }\n"
         "tick! += 1\n"
         "rock2 := rock\n"
         "r := rock.radius\n"},
    /* persist without ! */
    {"bootstrap:check-immutable", "persist tick: u64 = 0\n"
                                  "tick! += 1\n"},
    /* persist without the mark */
    {"bootstrap:check-unmarked-mutation", "persist tick: !u64 = 0\n"
                                          "tick = 1\n"},
    /* persist without the mark, compound */
    {"bootstrap:check-unmarked-mutation", "persist tick: !u64 = 0\n"
                                          "tick += 1\n"},
    /* persist replaced whole */
    {"", "persist rock: !Rock = { radius = 1.0 }\n"
         "rock! = { radius = 2.0 }\n"
         "rock!.radius = 3.0\n"},
    /* no initialiser */
    {"bootstrap:check-persist-initialiser", "persist tick: !u64\n"},
    /* wrong initialiser */
    {"bootstrap:check-mismatch", "persist tick: !u64 = true\n"},
    /* a persist passed on */
    {"", "persist rock: !Rock = { radius = 1.0 }\n"
         "fn grow(r: !Rock)\n"
         "  r!.radius += 1.0\n"
         "end\n"
         "grow(rock!)\n"},
    /* a persist named in a function */
    {"bootstrap:check-persist-scope", "persist tick: !u64 = 0\n"
                                      "fn f() -> u64\n"
                                      "  tick\n"
                                      "end\n"},
    /* a persist marked in a function */
    {"bootstrap:check-persist-scope", "persist tick: !u64 = 0\n"
                                      "fn f()\n"
                                      "  tick! += 1\n"
                                      "end\n"},
    /* a persist's element in a function */
    {"bootstrap:check-persist-scope", "persist xs: [2]i32 = { 1, 2 }\n"
                                      "fn f() -> i32\n"
                                      "  xs[0]\n"
                                      "end\n"},
    /* a persist's method in a function */
    {"bootstrap:check-persist-scope", "persist xs: !List[i32] = List.from(heap, {})\n"
                                      "fn f()\n"
                                      "  xs!.truncate(0)\n"
                                      "end\n"},
    /* a persist in a default */
    {"bootstrap:check-persist-scope", "persist n: i32 = 1\n"
                                      "type T = struct\n"
                                      "  n: i32 = n\n"
                                      "end\n"},
    /* a persist in a constant */
    {"bootstrap:check-not-constant", "persist n: i32 = 1\n"
                                     "const M: i32 = n\n"},
    /* a parameter of its name */
    {"", "persist n: i32 = 1\n"
         "fn f(n: i32) -> i32\n"
         "  n\n"
         "end\n"
         "m := f(n)\n"},
    /* a persist above its declaration */
    {"bootstrap:check-persist-scope", "m := n\n"
                                      "persist n: i32 = 1\n"},
    /* a persist in its own initialiser */
    {"bootstrap:check-persist-scope", "persist n: i32 = n\n"},
    /* a persist from an earlier one */
    {"", "persist n: i32 = 1\n"
         "persist m: i32 = n + 1\n"},
    /* a view in a persist */
    {"bootstrap:check-stored-view", "persist text: []u8 = \"a\"\n"},
    /* a function in a persist */
    {"bootstrap:check-persist-function", "type T = struct\n"
                                         "  each: ?fn(i32) -> i32 = none\n"
                                         "end\n"
                                         "persist all: List[T] = List.from(heap, {})\n"},
    /* a list that holds itself */
    {"", "type T = struct\n"
         "  kids: List[T]\n"
         "end\n"
         "persist all: List[T] = List.from(heap, {})\n"},
    /* a target in a persist */
    {"bootstrap:check-stored-target", "type T = struct\n"
                                      "  screen: ?Target = none\n"
                                      "end\n"
                                      "persist t: T = {}\n"},
    /* a target at top level */
    {"bootstrap:check-stored-target", "t: ?Target = none\n"},
    /* a target passed on */
    {"", "fn g(t: Target)\n"
         "end\n"
         "fn f(t: Target)\n"
         "  g(t)\n"
         "end\n"},
    /* lists */
    {"", "persist a: !List[Rock] = List.from(heap, { { radius = 1.0 }, { radius = 2.0 } })\n"
         "persist b: !List[$.vec2] = List.from(heap, {})\n"
         "a!.truncate(1)\n"
         "n := a.len + b.len\n"
         "r := a[0].radius\n"},
    /* a list in a struct */
    {"", "type Bag = struct\n"
         "  items: List[i32]\n"
         "end\n"
         "persist bag: !Bag = { items = List.from(heap, { 1, 2 }) }\n"},
    /* a list's item */
    {"bootstrap:check-mismatch", "persist a: List[i32] = List.from(heap, { true })\n"},
    /* a list's items are bare */
    {"bootstrap:check-literal-item", "persist a: List[i32] = List.from(heap, { [_] = 1 })\n"},
    /* a list's arity */
    {"bootstrap:check-arity", "persist a: List[i32] = List.from(heap)\n"},
    /* heap at top level */
    {"bootstrap:check-heap", "xs: List[i32] = List.from(heap, { 1 })\n"},
    /* heap in a function */
    {"bootstrap:check-heap", "fn f()\n"
                             "  h := heap\n"
                             "end\n"},
    /* a program's own heap */
    {"", "fn f(heap: i32) -> i32\n"
         "  heap\n"
         "end\n"},
    /* another allocator */
    {"bootstrap:check-persist-allocator",
     "type Pool = struct\n"
     "  used: usize = 0\n"
     "end\n"
     "type Bag = struct\n"
     "  items: List[i32]\n"
     "end\n"
     "persist pool: !Pool = {}\n"
     "persist bag: Bag = { items = List.from(pool, { 1 }) }\n"},
    /* an allocation rescued */
    {"bootstrap:check-persist-rescue",
     "persist a: List[i32] = List.from(heap, { 1 }) rescue return\n"},
    /* a list elsewhere */
    {"pending", "fn f(a: Allocator)\n"
                "  xs := List.from(a, { 1 as i32 })\n"
                "end\n"},
    /* a persist moved out */
    {"bootstrap:check-move-out", "persist a: !List[i32] = List.from(heap, {})\n"
                                 "b := a\n"},
    /* a persist moved out, unmarked */
    {"bootstrap:check-move-out", "persist a: List[i32] = List.from(heap, {})\n"
                                 "persist b: List[i32] = a\n"},
    /* a view of a persist dies at its mark */
    {"bootstrap:check-dead-view", "persist a: !List[i32] = List.from(heap, { 1 })\n"
                                  "v := a[0..<1]\n"
                                  "a!.truncate(0)\n"
                                  "n := v.len\n"},
    /* a text buffer's size */
    {"bootstrap:check-arity", "persist a: TextBuf[1, 2] = {}\n"},
    /* a text buffer's constant */
    {"", "const N: usize = 4\n"
         "persist a: TextBuf[N * 2] = {}\n"},
    /* a text buffer's size folds */
    {"bootstrap:check-not-constant", "n: usize = 2\n"
                                     "persist a: TextBuf[n] = {}\n"},
    /* text buffers of two sizes */
    {"bootstrap:check-mismatch", "persist a: TextBuf[4] = {}\n"
                                 "persist b: TextBuf[8] = a\n"},
    /* an asset has a path */
    {"bootstrap:check-extern-path", "extern image rock\n"},
    /* a slot has none */
    {"bootstrap:check-extern-path", "extern storage save = \"a\"\n"},
    /* ch6 8.19: nor has a folder, and a tool has one */
    {"", "extern folder project\n"},
    {"bootstrap:check-extern-path", "extern folder project = \"art\"\n"},
    {"bootstrap:check-second-folder", "extern folder project\nextern folder other\n"},
};

/* A file's name is the caller's: with no mapping to say what the module is
   called, it is quoted whole and not read as a path. */
static void check_module_name(void) {
    ludo_session *session = NULL;
    const ludo_parsed_file *file = NULL;
    const ludo_checked_program *checked = NULL;
    LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
    LUDO_CHECK(ludo_parse_file(session, "a.b/c.d", "return\n", 7, &file) == LUDO_FRONTEND_OK);
    LUDO_CHECK(ludo_check_program(session, file, &checked) == LUDO_FRONTEND_OK);
    LUDO_CHECK(checked != NULL && checked->diagnostic_count == 1 &&
               strcmp(checked->diagnostics[0].entity, "a.b/c.d") == 0);
    ludo_session_destroy(session);
}

static void check_band5(void) {
    for (size_t i = 0; i < sizeof band5_cases / sizeof band5_cases[0]; i++) {
        expect_whole(band5_cases[i].source, band5_cases[i].code);
    }

    /* ch3 9.10, ch5 4.5.1: the message names the field that is at fault, and the
       entity is the declaration. */
    static const struct {
        const char *source;
        const char *path;
        const char *entity;
    } paths[] = {
        {"type Bump = struct\n  used: usize = 0\nend\n"
         "type Bag = struct\n  items: List[i32]\nend\n"
         "bump: Bump = {}\n"
         "persist bag: Bag = { items = List.from(bump, { 1 }) }\n",
         "`bag.items`", "bag"},
        {"type Hook = struct\n  run: fn(i32) -> i32\nend\n"
         "type Pair = struct\n  hooks: [2]Hook\nend\n"
         "fn double(n: i32) -> i32\n  n + n\nend\n"
         "persist pair: Pair = { hooks = { { run = double }, { run = double } } }\n",
         "`pair.hooks.run`", "pair"},
        {"type View = struct\n  screen: ?Target = none\nend\npersist view: View = {}\n",
         "`view.screen`", "view"},
        {"return\n", "nothing to return from", "t"},
    };
    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++) {
        ludo_session *session = NULL;
        test_program files;
        const test_file program[] = {{"t.ludo", paths[i].source, 0}};
        LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
        const ludo_checked_program *checked = test_program_check(session, program, 1, &files);
        LUDO_CHECK(checked != NULL && checked->diagnostic_count == 1 &&
                   strstr(checked->diagnostics[0].message, paths[i].path) != NULL &&
                   checked->diagnostics[0].entity != NULL &&
                   strcmp(checked->diagnostics[0].entity, paths[i].entity) == 0);
        ludo_session_destroy(session);
    }

    /* ch5 2.3, 4.2.1, 8.2: what an imported module's top level may hold. A slot
       is the entry file's (ch6 8.2.1). */
    static const struct {
        const char *code;
        const char *source;
    } imported[] = {
        {"", "extern image rock = \"rock.png\"\npub fn art() -> i32\n  1\nend\n"},
        {"bootstrap:check-module-statement", "$.print(\"side\")\n"},
        {"bootstrap:check-module-statement", "n: i32 = 1\n"},
        {"bootstrap:check-module-persist", "persist n: i32 = 1\n"},
        {"bootstrap:check-module-persist", "persist n: i32\n"},
        {"bootstrap:check-module-storage", "extern storage save1\n"},
        {"bootstrap:check-module-folder", "extern folder project\n"},
        {"", "pub fn first(folder: $.storage.Folder) -> []u8 rescue $.storage.FileError\n"
             "  count := folder.list_files() rescue return\n"
             "  return $.storage.FileError.missing if count == 0\n"
             "  $.storage.read_file(folder, folder.listed_file(0))\nend\n"},
        {"", "pub fn keep(slot: $.storage.Slot) -> ?[]u8\n"
             "  _ = $.storage.write(slot, \"a\")\n  slot.read()\nend\n"},
    };
    for (size_t i = 0; i < sizeof imported / sizeof imported[0]; i++) {
        test_file program[] = {{"main.ludo", "use \"./side.ludo\"\n", 0},
                               {"side.ludo", imported[i].source, 0}};
        ludo_session *session = NULL;
        test_program files;
        LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
        const ludo_checked_program *checked = test_program_check(session, program, 2, &files);
        LUDO_CHECK(checked != NULL);
        if (checked != NULL && imported[i].code[0] == '\0') {
            LUDO_CHECK(checked->diagnostic_count == 0 && !any_pending(checked));
        } else if (checked != NULL) {
            /* One mistake is one error, in the module that made it. */
            LUDO_CHECK(checked->diagnostic_count == 1);
            LUDO_CHECK(checked->diagnostic_count == 1 &&
                       strcmp(checked->diagnostics[0].code, imported[i].code) == 0 &&
                       checked->diagnostics[0].primary.file == files.files[1]->id);
        }
        ludo_session_destroy(session);
    }
}

/* Band 6 (#148): the frame body and what it calls. Each case is a whole entry
   file; "pending" is one a later ticket still owns. */
#define FRAME(body) "frame(screen: !Target, scratch: !Scratch)\n" body "end\n"

#define PIXELS "persist own: !$.graphics.Image = $.graphics.create_pixel_image($.vec2(8.0, 8.0))\n"

static const struct {
    const char *code;
    const char *source;
} band6_cases[] = {
    /* ch6 8.4.1, ch3 9.6.1: the write's error set absorbs OutOfMemory. */
    {"", "fn f() -> $.storage.WriteError\n  $.storage.WriteError.OutOfMemory\nend\n"},
    {"bootstrap:check-unknown-variant",
     "fn f() -> $.storage.WriteError\n  $.storage.WriteError.full\nend\n"},
    /* ch5 3.2-3.4: one entry, in the entry file, with these two parameters. */
    {"", FRAME("")},
    {"bootstrap:check-duplicate", FRAME("") FRAME("")},
    {"bootstrap:check-frame-parameters", "frame()\nend\n"},
    {"bootstrap:check-frame-parameters", "frame(screen: !Target)\nend\n"},
    {"bootstrap:check-frame-parameters", "frame(screen: Target, scratch: !Scratch)\nend\n"},
    {"bootstrap:check-frame-parameters", "frame(scratch: !Scratch, screen: !Target)\nend\n"},
    {"bootstrap:check-frame-parameters", "frame(target: !Target, scratch: !Scratch)\nend\n"},
    {"bootstrap:check-frame-parameters",
     "frame(screen: !Target, scratch: !Scratch, dt: f32)\nend\n"},
    /* ch5 4.2.5: a persist is in scope there, and written through its mark. */
    {"", "persist n: !i32 = 0\n" FRAME("  n! += 1\n  n! = n * 2\n")},
    {"bootstrap:check-unmarked-mutation", "persist n: !i32 = 0\n" FRAME("  n += 1\n")},
    {"bootstrap:check-immutable", "persist n: i32 = 0\n" FRAME("  n! += 1\n")},
    /* ch5 2.6: a top-level binding is read there and never written. */
    {"", "k: i32 = 3\n" FRAME("  n := k + 1\n  _ = n\n")},
    {"bootstrap:check-immutable", "k: i32 = 3\n" FRAME("  k = 4\n")},
    {"bootstrap:check-immutable", "k: i32 = 3\n" FRAME("  k += 4\n")},
    {"bootstrap:check-immutable", "k: ![2]i32 = { 1, 2 }\n" FRAME("  k![0] = 4\n")},
    /* The frame runs again, so what one turn kills the next cannot read. */
    {"bootstrap:check-dead-view",
     "persist xs: ![4]i32 = { [_] = 0 }\nv := xs[0..<2]\n" FRAME("  n := v[0]\n  xs![0] = n\n")},
    {"bootstrap:check-no-loop", FRAME("  break\n")},
    /* ch2 10.8.1: nothing to hand the failure on to, so the turn ends. */
    {"",
     "persist xs: !List[i32] = List.from(heap, { 1 })\n" FRAME("  xs!.push(2) rescue return\n")},
    {"",
     "fn f(xs: !List[i32])\n  xs!.reserve(4) rescue return\n  xs!.push(2) rescue return\nend\n"},
    {"bootstrap:check-propagation",
     "fn f(xs: !List[i32]) -> i32\n  xs!.push(2) rescue return\n  1\nend\n"},
    /* ch3 11.6, 11.11: a container call is fallible, with one nominal error. */
    {"bootstrap:check-unused-fallible", "fn f(xs: !List[i32])\n  xs!.push(2)\nend\n"},
    {"bootstrap:check-unmarked-mutation",
     "fn f(xs: !List[i32])\n  xs.push(2) rescue return\nend\n"},
    {"bootstrap:check-mismatch", "fn f(xs: !List[i32])\n  xs!.push(true) rescue return\nend\n"},
    {"", "fn f(xs: !List[i32]) -> i32 rescue OutOfMemory\n  xs!.push(2) rescue return\n  1\nend\n"},
    {"bootstrap:check-error-set-mismatch",
     "type E = enum\n  bad\nend\nfn f(xs: !List[i32]) -> i32 rescue E\n"
     "  xs!.push(2) rescue return\n  1\nend\n"},
    /* ch3 9.7, 11.6: List.from over the frame's arena. */
    {"", FRAME("  xs: !List[i32] = List.from(scratch!, { 1, 2 }) rescue return\n"
               "  xs!.push(3) rescue return\n  _ = xs.len\n")},
    {"bootstrap:check-mismatch", FRAME("  xs: List[i32] = List.from(scratch!, { 1, 2 })\n")},
    {"bootstrap:check-unmarked-mutation",
     FRAME("  xs: List[i32] = List.from(scratch, { 1 }) rescue return\n  _ = xs.len\n")},
    /* ch3 7.5: the next allocation marks the arena, and the list derives from it. */
    {"bootstrap:check-dead-view",
     FRAME("  xs: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
           "  ys: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
           "  _ = xs.len\n  _ = ys.len\n")},
    {"bootstrap:check-stored-scratch", "type S = struct\n  arena: Scratch\nend\n"},
    {"bootstrap:check-stored-scratch", "fn f(xs: List[Scratch])\nend\n"},
    {"bootstrap:check-scratch-escape",
     "persist xs: !List[i32] = List.from(heap, { 1 })\n" FRAME(
         "  ys: List[i32] = List.from(scratch!, { 1 }) rescue return\n  xs! = ys\n")},
    {"bootstrap:check-scratch-escape",
     "type Bag = struct\n  items: List[i32]\nend\n" FRAME(
         "  ys: List[i32] = List.from(scratch!, { 1 }) rescue return\n"
         "  b: Bag = { items = ys }\n  _ = b.items.len\n")},
    {"bootstrap:check-scratch-escape",
     "fn keep(xs: List[i32]) -> usize\n  xs.len\nend\n" FRAME(
         "  ys: List[i32] = List.from(scratch!, { 1 }) rescue return\n  _ = keep(ys)\n")},
    {"", "fn make(s: !Scratch) -> List[i32] rescue OutOfMemory\n"
         "  xs: List[i32] = List.from(s!, { 1 }) rescue return\n  xs\nend\n"},
    {"bootstrap:check-scratch-escape",
     "fn make(n: i32, s: !Scratch) -> List[i32] rescue OutOfMemory\n"
     "  xs: List[i32] = List.from(s!, { n }) rescue return\n  xs\nend\n"},
    /* ch3 12.2: a writable view per element. */
    {"", "fn f(xs: !List[i32])\n  for x in xs! do\n    x! = x + 1\n  end\nend\n"},
    {"", "fn f(rs: !List[Rock])\n  for r in rs! do\n    r!.radius = 1.0\n  end\nend\n"},
    {"bootstrap:check-immutable",
     "fn f(xs: !List[i32])\n  for x in xs! do\n    x = 1\n  end\nend\n"},
    {"bootstrap:check-immutable",
     "fn f(xs: !List[i32])\n  for x in xs do\n    x! = 1\n  end\nend\n"},
    {"bootstrap:check-immutable",
     "fn f(xs: List[i32])\n  for x in xs! do\n    x! = 1\n  end\nend\n"},
    {"bootstrap:check-structural-iteration",
     "fn f(xs: !List[i32])\n  for x in xs! do\n    xs!.push(x) rescue return\n  end\nend\n"},
    {"bootstrap:check-dead-view",
     "fn f(xs: !List[i32])\n  for x in xs! do\n    xs![0] = 1\n    x! = 2\n  end\nend\n"},
    {"", "fn f(xs: !List[i32])\n  for x in xs! do\n    x! = 2\n    xs![0] = 1\n  end\nend\n"},
    /* ch2 17.2.2 (#302): a string is read as its bytes are, and never written. */
    {"", "fn f(t: string, i: usize) -> []u8\n  _ = t[i] == t[t.len - 1]\n  t[i..<t.len]\nend\n"},
    {"", "fn f(_p: []u8) -> []u8\n  t: string = \"ab\"\n  t[0..<1]\nend\n"},
    {"", "fn set(t: !string)\n  t! = \"b\"\nend\n"
         "fn f()\n  ts: ![2]string = { \"a\", \"b\" }\n  set(ts![0])\n  ts![1] = \"c\"\nend\n"},
    {"bootstrap:check-unmarked-mutation", "fn f(ts: ![2]string)\n  ts[1] = \"c\"\nend\n"},
    {"bootstrap:check-unmarked-mutation", "fn set(t: !string)\n  t! = \"b\"\nend\n"
                                          "fn f(ts: ![2]string)\n  set(ts[0])\nend\n"},
    {"bootstrap:check-index", "fn f(t: string, i: i32) -> u8\n  t[i]\nend\n"},
    {"bootstrap:check-index", "fn f(t: string) -> []u8\n  t[1>..0]\nend\n"},
    {"bootstrap:check-not-a-place", "fn f(t: !string)\n  t!.len = 1\nend\n"},
    {"bootstrap:check-not-a-place", "fn f(t: !string)\n  t![0..<1] = \"a\"\nend\n"},
    {"bootstrap:check-immutable", "fn f(t: string)\n  t[0] = 1\nend\n"},
    {"bootstrap:check-immutable", "fn f(t: !string)\n  (t![0]) += 1\nend\n"},
    {"bootstrap:check-immutable", "fn f(t: !string)\n  v: ![]u8 = t![0..<1]\nend\n"},
    {"bootstrap:check-immutable",
     "fn f(t: !string, b: ![]u8)\n  v: ![]u8 = b!\n  v = t![0..<1]\nend\n"},
    {"bootstrap:check-immutable", "fn f(t: !string)\n  v := t![0..<1]\n  v![0] = 1\nend\n"},
    {"bootstrap:check-immutable", "fn g(b: !u8)\n  b! = 1\nend\n"
                                  "fn f(ts: ![2]string)\n  g(ts![0][0])\nend\n"},
    {"bootstrap:check-immutable", "fn g(b: ![]u8)\n  b![0] = 1\nend\n"
                                  "fn f(t: !string)\n  g(t![0..<1])\nend\n"},
    {"bootstrap:check-immutable", "fn g(b: ![]u8)\n  b![0] = 1\nend\n"
                                  "fn f(t: !string)\n  g(t!)\nend\n"},
    {"bootstrap:check-immutable",
     "fn f(t: !string)\n  for b in t![0..<1] do\n    b! = 1\n  end\nend\n"},
    /* ch2 17.7: chars yields scalars, of a string or of bytes. */
    {"", "fn f(b: []u8) -> usize\n  n: usize = 0\n  for c in b.chars() do\n    _ = c\n"
         "    n += 1\n  end\n  for c in \"abc\".chars() do\n    _ = c\n  end\n  n\nend\n"},
    {"bootstrap:check-arity", "fn f(b: []u8)\n  for c in b.chars(1) do\n    _ = c\n  end\nend\n"},
    /* ch2 17.5: the holes are counted and typed here. */
    {"",
     "fn f(b: ![]u8, x: f32) -> []u8\n  format(b!, \"{} {}{}{}{}\", x, x > 1.0, \"s\", b, b.len)\n"
     "end\n"},
    {"bootstrap:check-format", "fn f(b: ![]u8) -> []u8\n  format(b!, \"{} {}\", b.len)\nend\n"},
    {"bootstrap:check-format", "fn f(b: ![]u8) -> []u8\n  format(b!, \"{}\", b.len, b.len)\nend\n"},
    {"bootstrap:check-format", "fn f(b: ![]u8, s: string) -> []u8\n  format(b!, s)\nend\n"},
    {"bootstrap:check-format", "fn f(b: ![]u8, p: $.vec2) -> []u8\n  format(b!, \"{}\", p)\nend\n"},
    {"bootstrap:check-format", "fn f(b: ![]u8, r: Rock) -> []u8\n  format(b!, \"{}\", r)\nend\n"},
    {"bootstrap:check-unmarked-mutation",
     "fn f(b: ![]u8) -> []u8\n  format(b, \"{}\", b.len)\nend\n"},
    {"bootstrap:check-mismatch", "fn f(b: ![4]i32)\n  _ = format(b!, \"x\")\nend\n"},
    {"bootstrap:check-ambiguous-literal", "fn f(b: ![]u8) -> []u8\n  format(b!, \"{}\", 1)\nend\n"},
    /* ch2 17.10, ch3 7.1: the line derives from the buffer. */
    {"bootstrap:check-dead-view",
     FRAME("  b: ![8]u8 = { [_] = 0 }\n  one := format(b!, \"a\")\n  two := format(b!, \"b\")\n"
           "  $.print(one)\n  $.print(two)\n")},
    /* ch2 17.6 */
    {"",
     "persist t: !TextBuf[8] = {}\n" FRAME("  t!.clear()\n  t!.append(\"abc\")\n  _ = t.len\n")},
    {"bootstrap:check-unmarked-mutation",
     "persist t: !TextBuf[8] = {}\n" FRAME("  t.append(\"abc\")\n")},
    {"bootstrap:check-not-a-place", "persist t: !TextBuf[8] = {}\n" FRAME("  t!.len = 2\n")},
    /* ch2 13.1, 7.5: a.f(b) is f(a, b) for an f beside a's type. */
    {"", "fn grown(r: Rock, by: f32) -> f32\n  r.radius + by\nend\n"
         "fn f(r: Rock) -> f32\n  r.grown(1.0)\nend\n"},
    {"", "fn grow_by(r: !Rock, by: f32)\n  r!.radius = by\nend\n"
         "fn f(r: !Rock)\n  r!.grow_by(1.0)\nend\n"},
    {"bootstrap:check-unmarked-mutation", "fn grow_by(r: !Rock, by: f32)\n  r!.radius = by\nend\n"
                                          "fn f(r: !Rock)\n  r.grow_by(1.0)\nend\n"},
    {"bootstrap:check-mismatch", "fn grown(r: Rock, by: f32) -> f32\n  r.radius + by\nend\n"
                                 "fn f(r: Rock) -> f32\n  r.grown(true)\nend\n"},
    {"bootstrap:check-arity", "fn grown(r: Rock, by: f32) -> f32\n  r.radius + by\nend\n"
                              "fn f(r: Rock) -> f32\n  r.grown()\nend\n"},
    {"bootstrap:check-method-value",
     "fn f(a: Rock, b: Rock, cmp: fn(Rock, Rock) -> i32) -> i32\n  a.cmp(b)\nend\n"},
    {"bootstrap:check-no-such-method", "fn f(a: Rock)\n  a.vanish()\nend\n"},
    /* ch6 4.4.1: the target is marked, and takes the call's own descriptor. */
    {"", FRAME("  screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.graphics.canvas_size,"
               " paint = $.rgb8(1, 2, 3) })\n"
               "  $.graphics.fill_rect(screen!, { position = $.vec2(0.0, 0.0),"
               " size = $.vec2(1.0, 1.0), paint = $.rgb8(1, 2, 3),"
               " blend = $.graphics.Blend.multiply })\n")},
    {"bootstrap:check-unmarked-mutation",
     FRAME("  screen.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 1.0),"
           " paint = $.rgb8(1, 2, 3) })\n")},
    {"bootstrap:check-missing-field",
     FRAME("  screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 1.0) })\n")},
    {"bootstrap:check-unknown-field",
     FRAME("  screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 1.0),"
           " thickness = 1.0, paint = $.rgb8(1, 2, 3) })\n")},
    {"bootstrap:check-duplicate",
     FRAME("  screen!.fill_rect({ position = $.vec2(0.0, 0.0), position = $.vec2(1.0, 1.0),"
           " size = $.vec2(1.0, 1.0), paint = $.rgb8(1, 2, 3) })\n")},
    {"bootstrap:check-mismatch",
     FRAME("  screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 1.0),"
           " paint = 3.0 })\n")},
    {"bootstrap:check-literal-range", FRAME("  _ = $.rgb8(256, 0, 0)\n")},
    /* ch6 4.3.7.2: the alpha is a u8 too, and is not left out. */
    {"", FRAME("  faint: $.Color = $.rgba8(1, 2, 3, 128)\n"
               "  screen!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 1.0),"
               " paint = faint })\n")},
    {"bootstrap:check-literal-range", FRAME("  _ = $.rgba8(1, 2, 3, 256)\n")},
    {"bootstrap:check-mismatch", FRAME("  _ = $.rgba8(1, 2, 3, 0.5)\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.rgba8(1, 2, 3)\n")},
    /* ch6 4.3.7.3: a colour's channels are read, each a u8, and never written. */
    {"", "fn f(c: $.Color, d: ?$.Color) -> u8\n  a: ?u8 = d?.a\n  c.g + c.b + (a or c.r)\nend\n"},
    {"", "fn f(cs: ![2]$.Color)\n  cs![0] = $.rgba8(cs[1].r, 0, 0, cs[1].a)\nend\n"},
    {"bootstrap:check-mismatch", "fn f(c: $.Color) -> f32\n  c.r\nend\n"},
    {"bootstrap:check-unknown-field", "fn f(c: $.Color) -> u8\n  c.x\nend\n"},
    {"bootstrap:check-immutable", "fn f(c: !$.Color)\n  c!.a = 128\nend\n"},
    {"bootstrap:check-immutable", "fn f(c: !$.Color)\n  c.a = 128\nend\n"},
    {"bootstrap:check-immutable", "fn f(cs: ![2]$.Color)\n  (cs![0].g) += 1\nend\n"},
    {"bootstrap:check-immutable", "fn g(b: !u8)\n  b! = 1\nend\n"
                                  "fn f(c: !$.Color)\n  g(c!.b)\nend\n"},
    {"bootstrap:check-unknown-variant", FRAME("  _ = $.graphics.Blend.none\n")},
    /* ch6 4.5.3, 4.5.8: a line is its two ends, and only its blend has a default. */
    {"", FRAME("  screen!.stroke_line({ point_a = $.vec2(0.0, 0.0), point_b = $.vec2(9.0, 9.0),"
               " thickness = 2.0, paint = $.rgb8(1, 2, 3) })\n"
               "  d: $.graphics.LineDesc = { point_a = $.vec2(0.0, 0.0),"
               " point_b = $.vec2(9.0, 9.0), thickness = 2.0, paint = $.rgb8(1, 2, 3),"
               " blend = $.graphics.Blend.additive }\n"
               "  $.graphics.stroke_line(screen!, d)\n")},
    {"bootstrap:check-missing-field",
     FRAME("  screen!.stroke_line({ point_a = $.vec2(0.0, 0.0), thickness = 2.0,"
           " paint = $.rgb8(1, 2, 3) })\n")},
    {"bootstrap:check-unknown-field",
     FRAME("  screen!.stroke_line({ point_a = $.vec2(0.0, 0.0), point_b = $.vec2(9.0, 9.0),"
           " size = $.vec2(1.0, 1.0), thickness = 2.0, paint = $.rgb8(1, 2, 3) })\n")},
    /* ch6 4.5.3, 4.5.8: the triangles, and the outlines of an ellipse and of a sprite. */
    {"", FRAME("  white := $.rgb8(255, 255, 255)\n"
               "  d: $.graphics.TriangleDesc = { point_a = $.vec2(0.0, 0.0),"
               " point_b = $.vec2(9.0, 9.0), point_c = $.vec2(0.0, 9.0), paint = white }\n"
               "  screen!.fill_triangle(d)\n"
               "  s: $.graphics.TriangleStrokeDesc = { point_a = d.point_a, point_b = d.point_b,"
               " point_c = d.point_c, thickness = 2.0, paint = d.paint, blend = d.blend }\n"
               "  screen!.stroke_triangle(s)\n"
               "  e: $.graphics.EllipseStrokeDesc = { position = $.vec2(0.0, 0.0),"
               " size = $.vec2(9.0, 9.0), thickness = 2.0, paint = white }\n"
               "  $.graphics.stroke_ellipse(screen!, e)\n"
               "  o: $.graphics.SpriteStrokeDesc = { image = $.graphics.debug_image,"
               " position = $.vec2(0.0, 0.0), size = $.vec2(9.0, 9.0), thickness = 2.0 }\n"
               "  $.graphics.stroke_sprite(screen!, o)\n")},
    {"bootstrap:check-missing-field",
     FRAME("  screen!.fill_triangle({ point_a = $.vec2(0.0, 0.0), point_b = $.vec2(9.0, 9.0),"
           " paint = $.rgb8(1, 2, 3) })\n")},
    {"bootstrap:check-unknown-field",
     FRAME("  screen!.fill_triangle({ point_a = $.vec2(0.0, 0.0), point_b = $.vec2(9.0, 9.0),"
           " point_c = $.vec2(0.0, 9.0), thickness = 2.0, paint = $.rgb8(1, 2, 3) })\n")},
    {"bootstrap:check-missing-field",
     FRAME("  screen!.stroke_ellipse({ position = $.vec2(0.0, 0.0), size = $.vec2(9.0, 9.0),"
           " thickness = 2.0 })\n")},
    {"bootstrap:check-missing-field",
     FRAME("  screen!.stroke_sprite({ image = $.graphics.debug_image,"
           " position = $.vec2(0.0, 0.0), size = $.vec2(9.0, 9.0) })\n")},
    {"bootstrap:check-unmarked-mutation",
     FRAME("  screen.stroke_sprite({ image = $.graphics.debug_image, thickness = 1.0,"
           " position = $.vec2(0.0, 0.0), size = $.vec2(9.0, 9.0) })\n")},
    /* ch3 6.3.2: a descriptor with text in it is under the view rule. */
    {"bootstrap:check-dead-view",
     FRAME("  b: ![8]u8 = { [_] = 0 }\n  line := format(b!, \"a\")\n"
           "  d: $.graphics.TextDesc = { text = line, font = $.graphics.default_font,"
           " font_size = 1.0, position = $.vec2(0.0, 0.0), anchor = $.vec2(0.0, 0.0),"
           " paint = $.rgb8(1, 2, 3) }\n  b![0] = 1\n  screen!.fill_text(d)\n")},
    {"bootstrap:check-stored-view", "type S = struct\n  d: $.graphics.TextDesc\nend\n"},
    {"", FRAME("  b: [4]u8 = { [_] = 65 }\n"
               "  d: $.graphics.TextDesc = { text = b, font = $.graphics.default_font,"
               " font_size = 1.0, position = $.vec2(0.0, 0.0), anchor = $.vec2(0.0, 0.0),"
               " paint = $.rgb8(1, 2, 3) }\n"
               "  w: f32 = $.graphics.measure_text(d).bounds.size.x\n  _ = w\n")},
    /* ch5 8.1: the asset's name is an Image, and no other class is. */
    {"", "extern image rock = \"rock.png\"\n" FRAME(
             "  screen!.fill_sprite({ image = rock, position = $.vec2(0.0, 0.0),"
             " size = $.vec2(1.0, 1.0) })\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME(
         "  screen!.fill_sprite({ image = slot, position = $.vec2(0.0, 0.0),"
         " size = $.vec2(1.0, 1.0) })\n")},
    /* ch6 4.9.8: part of an image is an Image, and may be kept wherever one may (4.9.9.1). */
    {"", "extern image sheet = \"sheet.png\"\n"
         "type Look = struct\n  image: $.graphics.Image\nend\n"
         "fn tile(n: f32) -> $.graphics.Image\n"
         "  sheet.slice_image({ position = $.vec2(n * 8.0, 0.0), size = $.vec2(8.0, 8.0) })\nend\n"
         "whole: $.graphics.Rect = { position = $.vec2(0.0, 0.0), size = $.vec2(16.0, 8.0) }\n"
         "persist kept: !$.graphics.Image = $.graphics.slice_image(sheet, whole)\n"
         "looks: [2]Look = { { image = tile(0.0) }, { image = tile(1.0) } }\n" FRAME(
             "  screen!.fill_sprite({ image = looks[1].image, position = $.vec2(0.0, 0.0),"
             " size = $.vec2(1.0, 1.0) })\n  kept! = looks[0].image\n")},
    {"bootstrap:check-arity",
     "extern image sheet = \"sheet.png\"\n" FRAME("  _ = $.graphics.slice_image(sheet)\n")},
    {"bootstrap:check-mismatch", "extern image sheet = \"sheet.png\"\n" FRAME(
                                     "  _ = $.graphics.slice_image(sheet, $.vec2(8.0, 8.0))\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME("  _ = $.graphics.slice_image(slot, {"
                                   " position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 1.0) })\n")},
    /* ch6 4.9.12: at top level too, and a call, not a field. */
    {"", "extern image sheet = \"sheet.png\"\n"
         "whole: $.vec2 = $.graphics.image_size(sheet)\n"
         "persist wide: !f32 = $.graphics.image_size($.graphics.debug_image).x\n" FRAME(
             "  wide! = whole.y + sheet.image_size().x\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.graphics.image_size()\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME("  _ = $.graphics.image_size(slot)\n")},
    /* ch6 4.9.13: at top level too, and only to look at. No binding is where the pixels are from,
       so a mark on what the image was read out of does not end the view, and a function may return
       it.
     */
    {"", "extern image sheet = \"sheet.png\"\n"
         "type Look = struct\n  image: $.graphics.Image\n  turns: i32 = 0\nend\n"
         "fn part(n: i32, of: $.graphics.Image) -> []u32\n  of.read_pixels()\nend\n"
         "persist look: !Look = { image = sheet }\n"
         "first := $.graphics.read_pixels(sheet)\n"
         "seen: u32 = $.graphics.image_version(sheet)\n" FRAME(
             "  pixels := look.image.read_pixels()\n  look!.turns += 1\n"
             "  same := pixels[0] == first[0] and part(1, sheet).len == 0\n"
             "  look!.turns = 0 if same and sheet.image_version() != seen\n")},
    {"bootstrap:check-unmarked-mutation",
     "extern image sheet = \"sheet.png\"\n" FRAME(
         "  pixels: ![]u32 = sheet.read_pixels()\n  pixels![0] = 1\n")},
    {"bootstrap:check-unmarked-mutation",
     "extern image sheet = \"sheet.png\"\npersist kept: !$.graphics.Image = sheet\n" FRAME(
         "  pixels: ![]u32 = kept!.read_pixels()\n  pixels![0] = 1\n")},
    {"", "extern image sheet = \"sheet.png\"\npersist kept: !$.graphics.Image = sheet\n" FRAME(
             "  pixels := kept!.read_pixels()\n  kept! = sheet\n  _ = pixels.len\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME("  _ = $.graphics.read_pixels(slot)\n")},
    /* ch6 8.6.1: nor is one where a slot's bytes are from. */
    {"", "extern storage slot\n"
         "type Kept = struct\n  slot: $.storage.Slot\n  turns: i32 = 0\nend\n"
         "fn held(n: i32, it: $.storage.Slot) -> ?[]u8\n  it.read()\nend\n"
         "persist kept: !Kept = { slot = slot }\n" FRAME(
             "  if bytes := kept.slot.read() then\n    kept!.turns += 1\n"
             "    kept!.turns += 1 if bytes.len == 0\n  end\n  _ = held(1, slot)\n")},
    /* ch6 4.12: a target image is an Image, kept in a persist, and each frame asks for the Target.
     */
    {"", "type Kept = struct\n  picture: ?$.graphics.Image = none\nend\n"
         "fn kept(size: $.vec2) -> Kept\n"
         "  return { picture = $.graphics.create_target_image(size) }\nend\n"
         "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(320.0, 180.0))\n"
         "persist other: !Kept = kept($.vec2(32.0, 18.0))\n"
         "fn page(k: !Kept, screen: !Target) -> Target\n"
         "  if picture := k.picture then\n    held: !$.graphics.Image = picture\n"
         "    return $.graphics.draw_into(held!)\n  end\n  screen\nend\n" FRAME(
             "  into: !Target = $.graphics.draw_into(small!)\n"
             "  into!.fill_rect({ position = $.vec2(0.0, 0.0), size = $.vec2(1.0, 1.0),"
             " paint = $.rgb8(1, 2, 3) })\n"
             "  into!.set_camera({ zoom = 2.0 })\n"
             "  again: !Target = page(other!, screen!)\n"
             "  again!.fill_sprite({ image = small, position = into.to_world($.vec2(0.0, 0.0)),"
             " size = $.vec2(1.0, 1.0) })\n")},
    {"bootstrap:check-unmarked-mutation",
     "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(8.0, 8.0))\n" FRAME(
         "  into: !Target = $.graphics.draw_into(small)\n")},
    {"bootstrap:check-mismatch", FRAME("  _ = $.graphics.create_target_image(8.0)\n")},
    {"bootstrap:check-stored-target",
     "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(8.0, 8.0))\n"
     "persist into: !Target = $.graphics.draw_into(small!)\n" FRAME("  $.print(\"\")\n")},
    /* ch5 2.7: top level cannot draw, there either. */
    {"bootstrap:check-before-frame",
     "persist small: !$.graphics.Image = $.graphics.create_target_image($.vec2(8.0, 8.0))\n"
     "fn begun(image: !$.graphics.Image) -> i32\n  _ = $.graphics.draw_into(image!)\n  1\nend\n"
     "n := begun(small!)\n" FRAME("  $.print(\"\")\n")},
    /* ch6 4.2.9: setting the camera writes to the target, and reading it does not. */
    {"", "persist view: !$.graphics.CameraDesc = { zoom = 2.0 }\n"
         "fn aim(screen: Target) -> $.vec2\n"
         "  screen.to_world($.input.pointer_position())\nend\n" FRAME(
             "  screen!.set_camera({})\n  screen!.set_camera(view)\n"
             "  screen!.set_camera({ position = aim(screen), angle = 1.0 as $.Radians })\n"
             "  view!.zoom = view.position.x\n"
             "  at: $.vec2 = $.graphics.to_logical(screen, screen.to_world($.vec2(1.0, 2.0)))\n")},
    {"bootstrap:check-unmarked-mutation", FRAME("  screen.set_camera({})\n")},
    {"bootstrap:check-mismatch", FRAME("  screen!.set_camera({ angle = 1.0 })\n")},
    {"bootstrap:check-arity", FRAME("  screen!.set_camera()\n")},
    {"bootstrap:check-arity", FRAME("  _ = screen.to_world(1.0, 2.0)\n")},
    /* ch6 4.9.3, 4.9.15: a pixel image is made at top level and kept, and its view is written. Its
       slices are kept as any other's (4.9.9.1). */
    {"", PIXELS "persist part: !$.graphics.Image = own.slice_image({ position = $.vec2(0.0, 0.0),\n"
                "  size = $.vec2(4.0, 4.0) })\n"
                "fn fill(image: !$.graphics.Image, colour: u32)\n"
                "  pixels: ![]u32 = image!.get_pixels()\n  pixels![0] = colour\nend\n"
                "fill(own!, 0xff000000)\n" FRAME(
                    "  own!.resize_image($.vec2(4.0, 2.0))\n  fill(own!, 7)\n"
                    "  pixels: ![]u32 = $.graphics.get_pixels(own!)\n"
                    "  for p in pixels! do\n    p! = 0xff102030\n  end\n"
                    "  screen!.fill_sprite({ image = part, position = $.vec2(0.0, 0.0),"
                    " size = $.vec2(8.0, 8.0) })\n")},
    {"bootstrap:check-unmarked-mutation", PIXELS FRAME("  _ = own.get_pixels()\n")},
    {"bootstrap:check-unmarked-mutation", PIXELS FRAME("  own.resize_image($.vec2(1.0, 1.0))\n")},
    /* ch6 4.9.16: it may fail, and the view is of what the image was. */
    {"", PIXELS "fn show(image: !$.graphics.Image, bytes: []u8)\n"
                "  $.graphics.decode_image(image!, bytes) rescue err then\n    match err do\n"
                "      malformed then\n      end\n      oversize then\n      end\n"
                "      OutOfMemory then\n      end\n    end\n    return\n  end\nend\n"
                "show(own!, \"no picture\")\n" FRAME(
                    "  own!.decode_image(\"\") rescue err then\n"
                    "    return if err == $.graphics.DecodeError.malformed\n    return\n  end\n")},
    {"bootstrap:check-unmarked-mutation", PIXELS FRAME("  _ = own.decode_image(\"\")\n")},
    {"bootstrap:check-mismatch", PIXELS FRAME("  _ = own!.decode_image(own.read_pixels())\n")},
    {"bootstrap:check-dead-view",
     PIXELS FRAME("  pixels: ![]u32 = own!.get_pixels()\n  _ = own!.decode_image(\"\")\n"
                  "  pixels![0] = 1\n")},
    {"bootstrap:check-mismatch", FRAME("  _ = $.graphics.create_pixel_image(8.0)\n")},
    {"bootstrap:check-dead-view",
     PIXELS FRAME("  pixels: ![]u32 = own!.get_pixels()\n  own!.resize_image($.vec2(1.0, 1.0))\n"
                  "  pixels![0] = 1\n")},
    /* ch6 5.2, 3.7 */
    {"", FRAME("  v := $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
               " amplitude = 1.0, pan = 0.0 })\n  $.audio.set(v, { pan = 0.5 })\n"
               "  s: $.Seconds = $.audio.seconds($.audio.cursor(), $.audio.sample_rate())\n"
               "  t := (s + s) as f64\n  _ = t\n")},
    {"", FRAME("  v := $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
               " amplitude = 1.0, pan = 0.0 })\n  $.audio.stop(v)\n  v.stop()\n")},
    /* ch6 5.2.8.1: what shapes a voice is written at note-on, and only there. */
    {"", FRAME("  _ = $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
               " amplitude = 1.0, pan = 0.0, attack = 0.1, decay = 0.1, sustain = 0.5,"
               " release = 0.1, pitch_offset = -1.0, pitch_time = 0.1, looping = true })\n")},
    {"bootstrap:check-mismatch",
     FRAME("  _ = $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
           " amplitude = 1.0, pan = 0.0, looping = 1.0 })\n")},
    {"pending", FRAME("  v := $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
                      " amplitude = 1.0, pan = 0.0 })\n  $.audio.set(v, { decay = 0.5 })\n")},
    /* ch6 5.4.9, 5.4.10: so are its delay and its hold, and none is a hold too. */
    {"", FRAME("  desc: $.audio.VoiceDesc = { waveform = $.audio.Waveform.saw, frequency = 1.0,"
               " amplitude = 1.0, pan = 0.0, delay = 0.5, hold = 0.25 }\n"
               "  held: ?f32 = desc.hold\n"
               "  v := $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
               " amplitude = 1.0, pan = 0.0, delay = desc.delay, hold = held })\n"
               "  _ = $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
               " amplitude = 1.0, pan = 0.0, hold = none })\n"
               "  same: ?$.audio.Voice = $.audio.get(v)\n  _ = same\n"
               "  if live := v.get() then\n    live.stop()\n  end\n")},
    {"pending", FRAME("  v := $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
                      " amplitude = 1.0, pan = 0.0 })\n  v.set({ hold = 0.5 })\n")},
    {"bootstrap:check-mismatch",
     FRAME("  _ = $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
           " amplitude = 1.0, pan = 0.0, delay = true })\n")},
    {"bootstrap:check-mismatch",
     FRAME("  v := $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
           " amplitude = 1.0, pan = 0.0 })\n  same: $.audio.Voice = $.audio.get(v)\n")},
    {"bootstrap:check-arity", FRAME("  $.audio.stop()\n")},
    {"", FRAME("  $.audio.stop_all()\n")},
    {"bootstrap:check-arity", FRAME("  $.audio.stop_all($.audio.cursor())\n")},
    /* ch6 5.2.8.1, 5.10.1: the filter, which a patch changes too. */
    {"", FRAME("  low: ?$.audio.FilterType = $.audio.FilterType.lowpass\n"
               "  desc: $.audio.VoiceDesc = { waveform = $.audio.Waveform.saw, frequency = 1.0,"
               " amplitude = 1.0, pan = 0.0, filter = low, cutoff = 9.0, resonance = 1.0 }\n"
               "  hertz: f32 = desc.cutoff * desc.resonance\n"
               "  same := desc.filter\n  v := $.audio.play(desc)\n"
               "  v.set({ filter = $.audio.FilterType.highpass, cutoff = hertz })\n"
               "  v.set({ filter = same, resonance = 2.0 })\n")},
    {"bootstrap:check-unknown-variant", FRAME("  _ = $.audio.FilterType.notch\n")},
    {"bootstrap:check-mismatch",
     FRAME("  v := $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
           " amplitude = 1.0, pan = 0.0 })\n  v.set({ filter = $.audio.Waveform.saw })\n")},
    {"bootstrap:check-mismatch", FRAME("  $.audio.stop($.audio.cursor())\n")},
    {"bootstrap:check-missing-field",
     FRAME("  _ = $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
           " amplitude = 1.0 })\n")},
    {"bootstrap:check-mismatch", FRAME("  s: f64 = $.audio.seconds($.audio.cursor(), 48000)\n")},
    {"bootstrap:check-mismatch",
     FRAME("  s := $.audio.seconds($.audio.sample_rate(), $.audio.sample_rate())\n")},
    /* ch6 12.4.3 */
    {"bootstrap:check-unknown-type", "fn f(s: Seconds)\nend\n"},
    {"bootstrap:check-unknown-type", "fn f(s: Color)\nend\n"},
    {"", "fn f(s: $.Seconds, c: $.Color, r: $.Radians)\nend\n"},
    /* ch6 6: every query's trailing parameters have defaults. */
    {"", FRAME("  _ = $.input.direction()\n  _ = $.input.direction($.input.Side.right)\n"
               "  _ = $.input.direction($.input.Side.right, 1)\n"
               "  _ = $.input.button_pressed($.input.Button.twelve)\n"
               "  _ = $.input.button_pressed($.input.Button.one, 3)\n"
               "  _ = $.input.button_down($.input.Button.one) or"
               " $.input.button_released($.input.Button.two, 1)\n"
               "  _ = $.input.connected() or $.input.connected(1)\n"
               "  _ = $.input.gamepad_present() or $.input.gamepad_present(3)\n")},
    {"bootstrap:check-mismatch", FRAME("  _ = $.input.gamepad_present($.input.Button.one)\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.input.gamepad_present(0, 1)\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.input.connected(0, 1)\n")},
    {"", FRAME("  k := $.input.Key.end_key\n"
               "  _ = $.input.key_down(k) or $.input.key_pressed($.input.Key.a)"
               " or $.input.key_released($.input.Key.intl_yen)\n")},
    {"bootstrap:check-unknown-variant", FRAME("  _ = $.input.key_down($.input.Key.f13)\n")},
    {"bootstrap:check-mismatch", FRAME("  _ = $.input.key_down($.input.Button.one)\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.input.key_down($.input.Key.a, 1)\n")},
    {"", FRAME("  _ = $.input.key_down($.input.Key.plus)\n")},
    /* ch6 6.5.6: a view that the program may hand on, and neither write to nor keep. */
    {"", "fn count(typed: []u8) -> usize\n  typed.len\nend\n"
         "persist name: !TextBuf[8] = {}\n" FRAME("  now: []u8 = $.input.text()\n  _ = count(now)\n"
                                                  "  _ = name!.append($.input.text())\n")},
    {"bootstrap:check-view-return", "fn typed() -> []u8\n  $.input.text()\nend\n"},
    {"bootstrap:check-arity", FRAME("  _ = $.input.text(0)\n")},
    {"bootstrap:check-mismatch", FRAME("  s: string = $.input.text()\n  _ = s\n")},
    {"bootstrap:check-unmarked-mutation", FRAME("  now: ![]u8 = $.input.text()\n  now![0] = 1\n")},
    {"bootstrap:check-stored-view",
     "persist kept: !?[]u8 = none\n" FRAME("  kept! = $.input.text()\n")},
    {"bootstrap:check-stored-view", "type Name = struct\n  text: []u8\nend\n" FRAME(
                                        "  n: Name = { text = $.input.text() }\n  _ = n\n")},
    /* ch6 6.6.1: the pointer, and what was used last. */
    {"", FRAME("  at: $.vec2 = $.input.pointer_position() + $.input.scroll()\n"
               "  _ = $.input.pointer_over() and $.input.pointer_down($.input.PointerButton.left)\n"
               "  _ = $.input.pointer_pressed($.input.PointerButton.middle) or"
               " $.input.pointer_released($.input.PointerButton.right)\n"
               "  source: $.input.Source = $.input.last_source()\n"
               "  _ = source == $.input.Source.keyboard or source == $.input.Source.mouse or"
               " source == $.input.Source.gamepad\n")},
    {"", FRAME("  any: bool = $.input.any_pressed()\n  _ = any\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.input.any_pressed(0)\n")},
    {"", FRAME("  far: $.vec2 = $.input.pointer_motion()\n"
               "  $.input.set_cursor_visible(not $.input.cursor_visible())\n"
               "  $.input.request_pointer_lock() if not $.input.pointer_locked()\n"
               "  $.input.release_pointer_lock() if far.x > 1.0\n")},
    {"bootstrap:check-arity", FRAME("  $.input.set_cursor_visible()\n")},
    {"bootstrap:check-mismatch", FRAME("  $.input.set_cursor_visible(1)\n")},
    /* ch6 6.4.7.2. */
    {"", "fn second() -> ?i32\n  1\nend\n" FRAME("  $.input.set_keyboard_player(none)\n"
                                                 "  $.input.set_keyboard_player(1)\n"
                                                 "  $.input.set_keyboard_player(second())\n"
                                                 "  slot: i32 = 3\n"
                                                 "  $.input.set_keyboard_player(slot)\n")},
    {"bootstrap:check-arity", FRAME("  $.input.set_keyboard_player()\n")},
    {"bootstrap:check-mismatch", FRAME("  $.input.set_keyboard_player(true)\n")},
    {"bootstrap:check-mismatch", FRAME("  slot: usize = 1\n"
                                       "  $.input.set_keyboard_player(slot)\n")},
    /* ch6 6.4.11: whether it was granted is no answer of the request. */
    {"bootstrap:check-mismatch", FRAME("  got: bool = $.input.request_pointer_lock()\n")},
    {"bootstrap:check-mismatch", FRAME("  _ = $.input.pointer_down($.input.Button.one)\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.input.pointer_down()\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.input.pointer_position(0)\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.input.button_pressed()\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.input.button_pressed($.input.Button.one, 3, 4)\n")},
    /* ch6 7.12: an argument off the grid is clamped, never refused. */
    {"",
     FRAME("  if $.video.render_scale() > 0.5 then\n    $.video.set_render_scale(4.0)\n  end\n")},
    /* ch6 8.4, 8.10: the write's one failure is a value. */
    {"", "extern storage slot\n" FRAME("  b: [4]u8 = { [_] = 0 }\n  slot.write(b) rescue return\n"
                                       "  $.storage.write(slot, b) rescue err then\n"
                                       "    _ = err\n    return\n  end\n")},
    {"bootstrap:check-unused-fallible",
     "extern storage slot\n" FRAME("  b: [4]u8 = { [_] = 0 }\n  slot.write(b)\n")},
    {"bootstrap:check-mismatch",
     "extern image rock = \"rock.png\"\n" FRAME(
         "  b: [4]u8 = { [_] = 0 }\n  $.storage.write(rock, b) rescue return\n")},
    /* ch6 8.4, 8.6: the read's absence is its first launch. 8.6.1: what it gives
       is a view, never writable and never stored, that no write ends. */
    {"", "extern storage slot\n" FRAME("  spare: [1]u8 = { 0 }\n"
                                       "  was := $.storage.read(slot) or spare[0..<0]\n"
                                       "  slot.write(\"new\") rescue return\n"
                                       "  $.print(was)\n"
                                       "  match slot.read() do\n    some(bytes) then\n"
                                       "      $.print(bytes)\n    end\n"
                                       "    none then\n    end\n  end\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME("  b: []u8 = $.storage.read(slot)\n  _ = b\n")},
    {"bootstrap:check-unmarked-mutation",
     "extern storage slot\n" FRAME("  spare: ![1]u8 = { 0 }\n  b: ![]u8 = $.storage.read(slot) or "
                                   "spare![0..<0]\n  b![0] = 1\n")},
    {"bootstrap:check-stored-view",
     "extern storage slot\npersist kept: !?[]u8 = $.storage.read(slot)\n"},
    {"bootstrap:check-mismatch",
     "extern image rock = \"rock.png\"\n" FRAME("  _ = $.storage.read(rock)\n")},
    {"bootstrap:check-arity", FRAME("  _ = $.storage.read()\n")},
    /* ch6 8.2.2, 8.2.4: a slot is a value, kept wherever an image is. */
    {"", "extern storage one\nextern storage two\n"
         "type Save = struct\n  slot: $.storage.Slot\n  spare: ?$.storage.Slot = none\nend\n"
         "fn other(first: bool) -> $.storage.Slot\n  return one if first\n  two\nend\n"
         "persist kept: !$.storage.Slot = other(true)\n"
         "persist all: !List[$.storage.Slot] = List.from(heap, { one, two })\n"
         "both: [2]Save = { { slot = one }, { slot = two, spare = one } }\n" FRAME(
             "  kept! = both[1].slot\n  _ = kept.write(\"a\")\n  _ = all[0].read()\n")},
    /* 8.2.3: and only its declaration makes one. */
    {"bootstrap:check-mismatch", FRAME("  s: $.storage.Slot = 1\n  _ = s\n")},
    {"bootstrap:check-mismatch", FRAME("  s: $.storage.Slot = {}\n  _ = s\n")},
    {"bootstrap:check-missing-field",
     "type Save = struct\n  slot: $.storage.Slot\nend\n" FRAME("  s: Save = {}\n  _ = s\n")},
    {"bootstrap:check-mismatch",
     "extern image rock = \"rock.png\"\n" FRAME("  s: $.storage.Slot = rock\n  _ = s\n")},
    /* ch6 8.20 to 8.24: a folder is listed and read, and every failure is a value. */
    {"", "extern folder project\n" FRAME(
             "  count := $.storage.list_files(project) rescue return\n"
             "  for i in 0..<count do\n    $.print(project.listed_file(i))\n  end\n"
             "  bytes := project.read_file(\"a/b.txt\") rescue err then\n"
             "    match err do\n      missing then\n        $.print(\"m\")\n      end\n"
             "      outside then\n        $.print(\"o\")\n      end\n"
             "      failed then\n        $.print(\"f\")\n      end\n"
             "      OutOfMemory then\n        $.print(\"n\")\n      end\n    end\n"
             "    return\n  end\n  $.print(bytes)\n")},
    {"bootstrap:check-unused-fallible",
     "extern folder project\n" FRAME("  project.list_files()\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME("  _ = $.storage.list_files(slot) rescue return\n")},
    {"bootstrap:check-mismatch",
     "extern folder project\n" FRAME("  _ = $.storage.read(project)\n")},
    {"bootstrap:check-mismatch",
     "extern folder project\n" FRAME("  b: []u8 = project.read_file(\"a\")\n  _ = b\n")},
    {"bootstrap:check-stored-view",
     "extern folder project\npersist kept: ![]u8 = project.read_file(\"a\") rescue return\n"},
    {"bootstrap:check-operator", "extern folder project\n" FRAME("  _ = project == project\n")},
    /* ch6 8.26, 8.27: a file is written, and has a version. */
    {"",
     "extern folder project\n" FRAME(
         "  $.storage.write_file(project, \"a.txt\", \"one\") rescue return\n"
         "  version: u64 = project.file_version(\"a.txt\") rescue 0\n"
         "  project.write_file(\"b.txt\", project.read_file(\"a.txt\") rescue return) rescue err"
         " then\n"
         "    $.print(\"no\") if err == $.storage.FileError.failed\n    return\n  end\n"
         "  $.print(\"yes\") if version > 0\n")},
    {"bootstrap:check-unused-fallible",
     "extern folder project\n" FRAME("  project.write_file(\"a\", \"b\")\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME("  $.storage.write_file(slot, \"a\", \"b\") rescue return\n")},
    /* ch6 8.28, 8.29: a file is deleted, and another gets a new name. */
    {"", "extern folder project\n" FRAME(
             "  $.storage.delete_file(project, \"a.txt\") rescue return\n"
             "  project.rename_file(\"b.txt\", \"c.txt\") rescue err then\n"
             "    $.print(\"no\") if err == $.storage.FileError.failed\n    return\n  end\n")},
    {"bootstrap:check-unused-fallible",
     "extern folder project\n" FRAME("  project.delete_file(\"a\")\n")},
    {"bootstrap:check-unused-fallible",
     "extern folder project\n" FRAME("  project.rename_file(\"a\", \"b\")\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME("  $.storage.delete_file(slot, \"a\") rescue return\n")},
    {"bootstrap:check-mismatch",
     "extern storage slot\n" FRAME("  $.storage.rename_file(slot, \"a\", \"b\") rescue return\n")},
    /* Still later: the calls the program does not make. */
    {"pending", FRAME("  _ = $.audio.play({ waveform = $.audio.Waveform.saw, frequency = 1.0,"
                      " amplitude = 1.0, pan = 0.0, seed = 1 })\n")},
};

static void check_band6(void) {
    for (size_t i = 0; i < sizeof band6_cases / sizeof band6_cases[0]; i++) {
        expect_whole(band6_cases[i].source, band6_cases[i].code);
    }
}

/* ch2 4.6-4.6.3 (#162, ADR-0062): what a name in a pattern is depends on where
   it stands. Hit has more variants than any case names, so each match ends in
   a `_` that is reachable without deciding nested coverage. */
#define ARM(pattern) "    " pattern " then\n      return 1.0\n    end\n"
#define ON(type, arms) "fn f(s: " type ") -> f32\n  match s do\n" arms "  end\nend\n"
#define HIT "type Hit = enum\n  miss\n  far\n  on(Shape)\n  maybe(?Shape)\n  at(f32)\nend\n"
#define ON_HIT(pattern) HIT ON("Hit", ARM(pattern) ARM("_"))

static const struct {
    const char *source;
    const char *code;
} pattern_names[] = {
    /* A whole arm: a bare name is a variant or an error, first or last. */
    {ON("Shape", ARM("point") ARM("circle(r)")), ""},
    {ON("Shape", ARM("pont") ARM("circle(r)")), "bootstrap:check-unknown-variant"},
    {ON("Shape", ARM("circle(r)") ARM("pont")), "bootstrap:check-unknown-variant"},
    {ON("Shape", ARM("circle") ARM("point")), "bootstrap:check-arity"},
    {ON("?f32", ARM("some(x)") ARM("nonee")), "bootstrap:check-unknown-variant"},
    {ON("Shape", ARM("Shape.point") ARM("circle(r)")), "bootstrap:check-pattern-spelling"},
    {ON("Shape", ARM("point") ARM("Shape.circle(r)")), "bootstrap:check-pattern-spelling"},
    {ON("i32", ARM("n")), "bootstrap:check-pattern-spelling"},
    /* Its uses are not reported a second time. */
    {"fn f(s: Shape) -> f32\n  match s do\n    other then\n      return size(other)\n    end\n"
     "  end\nend\nfn size(s: Shape) -> f32\n  1.0\nend\n",
     "bootstrap:check-unknown-variant"},
    /* Inside a payload: a bare name binds, and a variant is qualified. */
    {ON_HIT("on(s2)"), ""},
    {ON_HIT("on(pont)"), ""}, /* the hole ch2 4.5.3 records */
    {ON_HIT("on(Shape.point)"), ""},
    {ON_HIT("on(circle(r))"), ""},
    {ON_HIT("on(_)"), ""},
    {ON_HIT("on(point)"), "bootstrap:check-pattern-spelling"},
    {ON_HIT("on(circle)"), "bootstrap:check-arity"},
    {ON_HIT("on(Shape.pont)"), "bootstrap:check-unknown-variant"},
    {ON_HIT("on(Shape.circle)"), "bootstrap:check-arity"},
    {ON_HIT("on(Shape.circle(r))"), "bootstrap:check-pattern-spelling"},
    {ON_HIT("on(Shpe.point)"), "bootstrap:check-unknown-type"},
    {ON_HIT("on(Hit.miss)"), "bootstrap:check-mismatch"},
    {ON_HIT("at(Shape.point)"), "bootstrap:check-mismatch"},
    /* An optional has no name to qualify `none` with. */
    {ON_HIT("maybe(m)"), ""},
    {ON_HIT("maybe(some(x))"), ""},
    {ON_HIT("maybe(some(Shape.point))"), ""},
    {ON_HIT("maybe(none)"), "bootstrap:check-pattern-spelling"},
    {ON_HIT("maybe(some)"), "bootstrap:check-arity"},
};

static void check_pattern_names(void) {
    for (size_t i = 0; i < sizeof pattern_names / sizeof pattern_names[0]; i++) {
        expect_only(pattern_names[i].source, pattern_names[i].code);
    }
}

/* ch1 6.11-6.14.1, ch2 9.8 (#199): the name is in scope where the check
   succeeded, and nowhere else. */
#define PEEK "fn peek(n: i32) -> ?i32\n  return none if n > 2\n  n\nend\n"
#define FIRST_OF "fn front(xs: []i32) -> ?[]i32\n  return none if xs.len == 0\n  xs[0..<1]\nend\n"
#define LISTS "fn eat(l: List[i32]) -> usize\n  l.len\nend\n"

static const struct {
    const char *source;
    const char *code;
} binding_conditions[] = {
    {PEEK "fn f() -> i32\n  if e := peek(1) then\n    return e\n  end\n  0\nend\n", ""},
    {PEEK "fn f() -> i32\n  n: i32 = 0\n  while e := peek(n) do\n    n = e + 1\n  end\n  n\nend\n",
     ""},
    {PEEK "fn f() -> i32\n  return 0 unless e := peek(1)\n  e\nend\n", ""},
    {PEEK "fn f() -> i32\n  return e if e := peek(1)\n  0\nend\n", ""},
    {PEEK "fn f(m: i32)\n  for i in 0..<m do\n    continue unless e := peek(i)\n    _ = e\n"
          "    break if g := peek(e)\n  end\nend\n",
     ""},
    {PEEK "fn f() -> i32\n  $.panic(\"none\") unless e := peek(1)\n  e\nend\n", ""},
    /* The name shadows the optional it came from. */
    {"fn f(r: ?Rock) -> f32\n  if r := r then\n    return r.radius\n  end\n  0.0\nend\n", ""},
    {"fn f(n: ??i32) -> i32\n  if a := n then\n    return b if b := a\n  end\n  0\nend\n", ""},

    /* Not on the other path, and not after. */
    {PEEK "fn f() -> i32\n  if e := peek(1) then\n    return e\n  else\n    return e\n  end\nend\n",
     "bootstrap:check-unknown-name"},
    {PEEK "fn f() -> i32\n  if e := peek(1) then\n    return 1\n  elseif e > 1 then\n    return 2\n"
          "  end\n  0\nend\n",
     "bootstrap:check-unknown-name"},
    {PEEK "fn f() -> i32\n  if e := peek(1) then\n    return 1\n  end\n  e\nend\n",
     "bootstrap:check-unknown-name"},
    {PEEK "fn f() -> i32\n  while e := peek(9) do\n    return 1\n  end\n  e\nend\n",
     "bootstrap:check-unknown-name"},
    {PEEK "fn f() -> i32\n  return 0 if e := peek(1)\n  e\nend\n", "bootstrap:check-unknown-name"},
    {PEEK "fn f() -> i32\n  return e unless e := peek(1)\n  e\nend\n",
     "bootstrap:check-unknown-name"},
    {PEEK "fn f() -> i32\n  if true then\n    return 0 unless e := peek(1)\n  end\n  e\nend\n",
     "bootstrap:check-unknown-name"},

    /* The modified statement diverges, whichever word carries the bind. */
    {PEEK "fn f() -> i32\n  x: i32 = 0\n  x = 1 unless e := peek(1)\n  x + e\nend\n",
     "bootstrap:check-modifier-falls-through"},
    {PEEK "fn f() -> i32\n  x: i32 = 0\n  x = e if e := peek(1)\n  x\nend\n",
     "bootstrap:check-modifier-falls-through"},
    {PEEK "fn g()\nend\nfn f()\n  g() unless e := peek(1)\nend\n",
     "bootstrap:check-modifier-falls-through"},

    /* Only a ?T: no bool, and a failure is not an absence. Its uses are silent. */
    {"fn f(b: bool) -> i32\n  if e := b then\n    return e\n  end\n  0\nend\n",
     "bootstrap:check-condition"},
    {ERR COUNT "fn f() -> i32\n  return 0 unless e := g(1)\n  e\nend\n",
     "bootstrap:check-condition"},
    {"fn f(n: i32) -> i32\n  while e := n do\n    return e\n  end\n  0\nend\n",
     "bootstrap:check-condition"},
    /* The bound value is a T. */
    {"fn f(n: ?i32) -> f32\n  return 0.0 unless e := n\n  e\nend\n", "bootstrap:check-mismatch"},
    {"fn f(r: ?Rock)\n  if e := r then\n    e!.radius = 1.0\n  end\nend\n",
     "bootstrap:check-immutable"},

    /* A bound view dies with its origin, and is taken again each turn (ch3 7). */
    {FIRST_OF "fn f(xs: !List[i32]) -> i32\n  if v := front(xs) then\n    xs!.truncate(0)\n"
              "    return v[0]\n  end\n  0\nend\n",
     "bootstrap:check-dead-view"},
    {FIRST_OF "fn f(xs: !List[i32]) -> i32\n  return 0 unless v := front(xs)\n  xs!.truncate(0)\n"
              "  v[0]\nend\n",
     "bootstrap:check-dead-view"},
    {FIRST_OF "fn f(xs: !List[i32])\n  while v := front(xs) do\n    _ = v[0]\n    xs!.truncate(0)\n"
              "  end\nend\n",
     ""},
    /* The payload moves out of the optional (ch3 3.1.1). */
    {LISTS "fn f(l: ?List[i32]) -> usize\n  if x := l then\n    return eat(x)\n  end\n  0\nend\n",
     ""},
    {LISTS "fn f(l: ?List[i32]) -> usize\n  return 0 unless x := l\n  y := l\n  eat(x)\nend\n",
     "bootstrap:check-moved"},
};

static void check_binding_conditions(void) {
    for (size_t i = 0; i < sizeof binding_conditions / sizeof binding_conditions[0]; i++) {
        expect_verdict(binding_conditions[i].source, ONLY, binding_conditions[i].code);
        if (binding_conditions[i].code[0] == '\0') {
            expect_whole(binding_conditions[i].source, "");
        }
    }
}

#define PHASE "type Phase = enum\n  title\n  over\nend\n"

static const band3_case enum_comparisons[] = {
    {"", PHASE "fn f(p: Phase) -> bool\n  p == Phase.over or Phase.title != p\nend\n"},
    /* two values, neither written as a variant */
    {"", PHASE "fn f(a: Phase, b: Phase) -> bool\n  a == b\nend\n"},
    /* a facade's enum is an enum */
    {"", "fn f(b: $.graphics.Blend) -> bool\n  b == $.graphics.Blend.additive\nend\n"},
    {"bootstrap:check-operator",
     "fn f(b: $.graphics.Blend) -> bool\n  b < $.graphics.Blend.additive\nend\n"},
    /* a distinct type compares as its base does */
    {"", PHASE "type Mode = distinct Phase\nfn f(a: Mode, b: Mode) -> bool\n  a == b\nend\n"},
    {"bootstrap:check-operator",
     PHASE "type Mode = distinct Phase\nfn f(a: Mode, b: Mode) -> bool\n  a < b\nend\n"},
    {"bootstrap:check-operator", "type Figure = enum\n  dot\n  ring(f32)\nend\n"
                                 "type Mark = distinct Figure\n"
                                 "fn f(a: Mark, b: Mark) -> bool\n  a == b\nend\n"},
    /* no order, and no equality once any variant has a payload */
    {"bootstrap:check-operator", PHASE "fn f(p: Phase) -> bool\n  p >= Phase.over\nend\n"},
    {"bootstrap:check-operator", "type Figure = enum\n  dot\n  ring(f32)\nend\n"
                                 "fn f(a: Figure) -> bool\n  a != Figure.dot\nend\n"},
    /* ch2 9.9, 5.5: none of these moves */
    {"bootstrap:check-mismatch", PHASE "fn f(p: ?Phase) -> bool\n  p == Phase.over\nend\n"},
    {"bootstrap:check-mismatch", PHASE "type Side = enum\n  near\n  far\nend\n"
                                       "fn f(p: Phase, s: Side) -> bool\n  p == s\nend\n"},
    {"bootstrap:check-operator", "fn f[T](a: T, b: T) -> bool\n  a == b\nend\n"},
    /* ch4 12.2.3 (#295): two variants are constant, and so is a comparison of them */
    {"", PHASE "const SAME: bool = Phase.title == Phase.over\n"},
};

/* ch2 16.2.1 (#196) */
static void check_enum_comparisons(void) {
    for (size_t i = 0; i < sizeof enum_comparisons / sizeof enum_comparisons[0]; i++) {
        expect_whole(enum_comparisons[i].body, enum_comparisons[i].code);
    }
}

#define COMPARED "bootstrap:check-none-compared"
#define TWO "fn f(a: ?i32, b: ?i32)"

static const band3_case absences[] = {
    /* ch2 9.8: the right side decides what `or` gives */
    {"", TWO " -> ?i32\n  a or b\nend\n"},
    {"bootstrap:check-mismatch", TWO " -> i32\n  a or b\nend\n"},
    {"", TWO " -> i32\n  a or b or 4\nend\n"},
    {"", TWO " -> i32\n  a or (b or 4)\nend\n"},
    {"", TWO " -> ?i32\n  a or b or a\nend\n"},
    {"", TWO " -> i32\n  return v if v := a or b\n  0\nend\n"},
    {"bootstrap:check-condition", TWO " -> i32\n  return 1 if a or b\n  0\nend\n"},
    {"bootstrap:check-mismatch", "fn f(a: ?i32, b: ?u8) -> ?i32\n  a or b\nend\n"},
    {"bootstrap:check-mismatch", "fn f(a: ?i32, b: ??i32) -> ?i32\n  a or b\nend\n"},
    {"", "fn f[T](a: ?T, b: ?T) -> ?T\n  a or b\nend\n"},
    {"", "fn f[T](a: ?T, b: ?T, c: T) -> T\n  a or b or c\nend\n"},
    {"", "fn first[T](xs: []T) -> ?T\n  for x in xs do\n    return x\n  end\n  none\nend\n"
         "fn f(a: []i32, b: []i32) -> ?i32\n  first(a) or first(b)\nend\n"},
    /* a ?T on the right of a ??T is the type inside it, which comes first */
    {"", "fn f(a: ??i32, b: ?i32) -> i32\n  a or b or 4\nend\n"},
    {"", "fn f(a: ??i32, b: ??i32) -> ??i32\n  a or b\nend\n"},
    {"bootstrap:check-mismatch", "fn f(a: ??i32, b: ?i32) -> i32\n  a or b\nend\n"},
    /* what the prelude's constructors build is a ?T */
    {"", "fn f(a: ?i32) -> ?i32\n  a or some(4)\nend\n"},
    {"", "fn f(a: ?i32) -> ?i32\n  a or (none)\nend\n"},
    {"bootstrap:check-mismatch", "fn f(a: ?i32) -> i32\n  a or none\nend\n"},
    {"", "fn f(a: ??i32) -> i32\n  a or none or 4\nend\n"},
    /* a list moves out of either side */
    {"", "fn f(a: ?List[i32], b: ?List[i32]) -> ?List[i32]\n  a or b\nend\n"},
    {"bootstrap:check-moved", "fn f(a: ?List[i32], b: ?List[i32]) -> ?List[i32]\n"
                              "  c := a or b\n  _ = c\n  b\nend\n"},
    /* ch2 9.9.1: a condition, a return, a last expression and a binding */
    {COMPARED, "fn f(x: ?i32) -> i32\n  return 1 if x == none\n  0\nend\n"},
    {COMPARED, "fn f(x: ?i32) -> i32\n  if x != none then\n    return 1\n  end\n  0\nend\n"},
    {COMPARED, "fn f(x: ?i32) -> bool\n  return x == none\nend\n"},
    {COMPARED, "fn f(x: ?i32) -> bool\n  x != none\nend\n"},
    {COMPARED, "fn f(x: ?i32) -> bool\n  b := x == none\n  b\nend\n"},
    {COMPARED, "fn f(x: ?i32) -> bool\n  return none == x\nend\n"},
    {COMPARED, "fn f(x: ?i32) -> bool\n  none != x\nend\n"},
    {COMPARED, "fn f(x: ?i32) -> bool\n  x == (none)\nend\n"},
    {COMPARED, "fn f(x: ??i32) -> bool\n  x == none\nend\n"},
    {COMPARED, "fn f(x: ?i32) -> bool\n  x < none\nend\n"},
    {COMPARED, "fn f(x: i32) -> bool\n  x == none\nend\n"},
    {COMPARED, "fn f() -> bool\n  none == none\nend\n"},
    {COMPARED, "fn f[T](x: ?T) -> bool\n  x == none\nend\n"},
    {COMPARED, "const A: ?i32 = none\nconst B: bool = A == none\n"},
    /* a mistake in the other side is the one reported */
    {"bootstrap:check-unknown-name", "fn f() -> bool\n  zzz == none\nend\n"},
    /* what the message says to write */
    {"", "fn f(x: ?i32) -> bool\n  return true unless v := x\n  v == 0\nend\n"},
};

/* ch2 9.8, 9.9 (#343) */
static void check_absences(void) {
    for (size_t i = 0; i < sizeof absences / sizeof absences[0]; i++) {
        expect_only(absences[i].body, absences[i].code);
        expect_whole(absences[i].body, absences[i].code);
    }
}

#define JOINED "bootstrap:check-joined-lines"

static const band3_case joined_lines[] = {
    /* `{` after a value: a local, a constant, a part of one, a variant */
    {JOINED, "fn f(n: f32) -> Rock\n  m := n\n  { radius = m }\nend\n"},
    {JOINED,
     "const N: f32 = 1.0\nfn f() -> Rock\n  m := N -- a comment\n\n  { radius = m }\nend\n"},
    {JOINED, "fn f(r: Rock) -> Rock\n  m := r.radius\n  { radius = m }\nend\n"},
    {JOINED, "fn f(n: []f32) -> Rock\n  m := n[0]\r\n  { radius = m }\nend\n"},
    {JOINED, "fn f() -> Rock\n  s := Shape.point\n  { radius = 1.0 }\nend\n"},
    {JOINED, "fn f(n: f32) -> Rock\n  m: f32 = 0.0\n  m = n\n  { radius = m }\nend\n"},
    /* `(` after what is no function */
    {JOINED, "fn f(n: f32) -> f32\n  m := n\n  (m)\nend\n"},
    {JOINED, "fn f(r: Rock) -> f32\n  m := r.radius\n  (m)\nend\n"},
    {JOINED, "fn f(v: $.vec2) -> f32\n  m := v.x\n  (m)\nend\n"},
    {JOINED, "fn f(n: []f32) -> f32\n  m := n[0]\n  (m)\nend\n"},
    {JOINED, "fn f() -> f32\n  m: f32 = 1.0\n  (m)\nend\n"},
    {JOINED, "fn f(a: i32, b: i32) -> i32\n  return 0 if a < b\n  (a)\nend\n"},
    /* a name read inside its own initialiser, whatever joined the lines */
    {JOINED, "fn f(n: []f32) -> f32\n  m := n\n  -m[0]\nend\n"},
    {JOINED, "fn g(n: f32) -> f32\n  n\nend\nfn f(n: f32) -> f32\n  m := g\n  (m)\nend\n"},
    /* one line, or no line's end where the name is */
    {"bootstrap:check-not-callable", "fn f(n: f32)\n  m := n(n)\nend\n"},
    {"bootstrap:check-unknown-name", "fn f(n: f32)\n  m := m\n    - n\nend\n"},
    /* legal over two lines */
    {"", "fn f(n: f32) -> f32\n  m := n\n    - 1.0\n  m\nend\n"},
    {"", "fn f() -> Rock\n  Rock\n  { radius = 1.0 }\nend\n"},
    {"", "fn g(n: f32) -> f32\n  n\nend\nfn f(n: f32) -> f32\n  g\n  (n)\nend\n"},
};

/* The first diagnostic has this code, and its second place starts at this byte,
   or it has none where second is 0. */
static void expect_second(const char *body, const char *code, char second) {
    ludo_session *session = NULL;
    const ludo_parsed_file *file = NULL;
    const ludo_checked_program *checked = NULL;
    LUDO_CHECK(ludo_session_create(&session) == LUDO_FRONTEND_OK);
    LUDO_CHECK(ludo_parse_file(session, "case.ludo", body, strlen(body), &file) ==
               LUDO_FRONTEND_OK);
    LUDO_CHECK(ludo_check_program(session, file, &checked) == LUDO_FRONTEND_OK);
    LUDO_CHECK(checked->diagnostic_count != 0);
    if (checked->diagnostic_count != 0) {
        const ludo_diagnostic *it = &checked->diagnostics[0];
        LUDO_CHECK(strcmp(it->code, code) == 0);
        LUDO_CHECK(it->secondary_count == (second != 0 ? 1u : 0u));
        LUDO_CHECK(second == 0 || it->secondary_count == 0 ||
                   body[it->secondary[0].span.offset] == second);
    }
    ludo_session_destroy(session);
}

/* ch1 1.2: a newline ends no statement (#195). */
static void check_joined_lines(void) {
    for (size_t i = 0; i < sizeof joined_lines / sizeof joined_lines[0]; i++) {
        expect_only(joined_lines[i].body, joined_lines[i].code);
    }
    expect_second("fn f(n: i32) -> i32\n  m := n\n  (m)\nend\n", JOINED, '(');
    /* `-` between two numbers is a subtraction, so only the value is missing */
    expect_second("fn f(n: i32) -> i32\n  m := n\n  -n\nend\n", "bootstrap:check-missing-return",
                  '-');
    expect_second("fn f(n: i32) -> i32\n  m := n - n\nend\n", "bootstrap:check-missing-return", 0);
    expect_second("fn f(n: i32, b: bool) -> i32\n  m := b\n  -n\nend\n", "bootstrap:check-operator",
                  '-');
    /* a value that is missing all the same */
    expect_verdict("fn f(n: i32, b: bool) -> i32\n  if b then\n    m := n\n    (m)\n  end\nend\n",
                   ONLY, "more-errors");
}

#define EARLY "bootstrap:check-before-frame"
#define HELD "fn held() -> bool\n  $.input.key_down($.input.Key.a)\nend\n"
#define RANKS                                                                                      \
    "type Ranked[T] = interface\n  fn rank(v: T) -> f32\nend\n"                                    \
    "fn rank(v: Rock) -> f32\n  v.radius * $.video.render_scale()\nend\nimpl Rock: Ranked[Rock]\n" \
    "fn of[T: Ranked[T]](v: T) -> f32\n  rank(v)\nend\n"                                           \
    "fn far[T: Ranked[T]](v: T) -> f32\n  of(v)\nend\n"
#define FRAME_OF(body) "frame(screen: !Target, scratch: !Scratch)\n" body "end\n"

/* ch6 6.8.2.1, 7.9.1: neither the input nor the render scale is read before the first frame. */
static void check_reads_before_the_first_frame(void) {
    static const char *const reads[] = {"$.input.direction()",
                                        "$.input.button_down($.input.Button.one)",
                                        "$.input.button_pressed($.input.Button.one)",
                                        "$.input.button_released($.input.Button.one)",
                                        "$.input.connected()",
                                        "$.input.gamepad_present()",
                                        "$.input.key_down($.input.Key.a)",
                                        "$.input.key_pressed($.input.Key.a)",
                                        "$.input.key_released($.input.Key.a)",
                                        "$.input.text()",
                                        "$.input.pointer_position()",
                                        "$.input.pointer_over()",
                                        "$.input.pointer_down($.input.PointerButton.left)",
                                        "$.input.pointer_pressed($.input.PointerButton.left)",
                                        "$.input.pointer_released($.input.PointerButton.left)",
                                        "$.input.scroll()",
                                        "$.input.pointer_motion()",
                                        "$.input.cursor_visible()",
                                        "$.input.pointer_locked()",
                                        "$.input.last_source()",
                                        "$.input.any_pressed()",
                                        "$.video.render_scale()"};
    for (size_t i = 0; i < sizeof reads / sizeof reads[0]; i++) {
        char body[256];
        (void)snprintf(body, sizeof body, "_ = %s\n", reads[i]);
        expect_second(body, EARLY, 0);
        (void)snprintf(body, sizeof body, FRAME_OF("  _ = %s\n"), reads[i]);
        expect_only(body, "");
    }
    expect_second("persist on: !bool = $.input.key_down($.input.Key.a)\n", EARLY, 0);
    /* by way of functions, called or only named */
    expect_second(HELD "fn on() -> bool\n  held()\nend\nx := on()\n", EARLY, 'o');
    expect_second(HELD "act := held\n", EARLY, 'h');
    expect_only(HELD "fn on() -> bool\n  held()\nend\n" FRAME_OF("  _ = on()\n"), "");
    /* a field's default is evaluated where the literal leaves the field out */
    expect_second("type Keys = struct\n  a: bool = $.input.key_down($.input.Key.a)\nend\n"
                  "k: Keys = {}\n",
                  EARLY, '{');
    expect_only("type Keys = struct\n  a: bool = $.input.key_down($.input.Key.a)\nend\n"
                "k: Keys = { a = true }\n",
                "");
    /* a constraint's member is the function that its type argument names */
    expect_second("type Rock = struct\n  radius: f32\nend\n" RANKS
                  "r: Rock = { radius = 1.0 }\nx := far(r)\n",
                  EARLY, 'f');
    expect_only(RANKS "r: Rock = { radius = 1.0 }\n" FRAME_OF("  _ = far(r)\n"), "");
    /* what sets the scale reads nothing */
    expect_only("$.video.set_render_scale(0.5)\n", "");
    /* and so for the cursor and the lock */
    expect_only("$.input.set_cursor_visible(false)\n$.input.request_pointer_lock()\n"
                "$.input.release_pointer_lock()\n",
                "");
    /* and whose the keyboard is */
    expect_only("$.input.set_keyboard_player(none)\n", "");
}

/* Seconds to check `count` copies of a declaration, which holds each of its %d for the number
   of the copy. */
static double seconds_to_check(const char *declaration, int count) {
    ludo_arena arena = {0};
    const size_t room = (size_t)count * (strlen(declaration) + 32) + 1;
    char *source = ludo_arena_alloc(&arena, room);
    ludo_session *session = NULL;
    const ludo_parsed_file *file = NULL;
    const ludo_checked_program *checked = NULL;
    struct timespec start = {0};
    struct timespec end = {0};
    size_t length = 0;
    for (int i = 0; source != NULL && i < count; i++) {
        length += (size_t)snprintf(source + length, room - length, declaration, i, i);
    }
    if (source != NULL && ludo_session_create(&session) == LUDO_FRONTEND_OK &&
        ludo_parse_file(session, "case.ludo", source, length, &file) == LUDO_FRONTEND_OK) {
        (void)timespec_get(&start, TIME_UTC);
        (void)ludo_check_program(session, file, &checked);
        (void)timespec_get(&end, TIME_UTC);
    }
    LUDO_CHECK(checked != NULL && checked->diagnostic_count == 0);
    ludo_session_destroy(session);
    ludo_arena_destroy(&arena);
    return (double)(end.tv_sec - start.tv_sec) + (double)(end.tv_nsec - start.tv_nsec) / 1e9;
}

/* #253: one program takes about as long as ten that are a tenth of it. A search through all the
   declarations for each one makes it ten times as long, and the limit is between the two. A busy
   machine can slow one side alone, so this fails only when every attempt does. */
static void expect_linear(const char *what, const char *declaration) {
    double small = 0;
    double large = 1;
    for (int attempt = 0; attempt < 5 && large > small * 4; attempt++) {
        small = 0;
        for (int i = 0; i < 10; i++) {
            small += seconds_to_check(declaration, 1000);
        }
        large = seconds_to_check(declaration, 10000);
    }
    if (large > small * 4) {
        (void)fprintf(stderr, "%s: %.4f s for ten of 1000, %.4f s for one of 10000\n", what, small,
                      large);
    }
    LUDO_CHECK(large <= small * 4);
}

/* #296: `match` on an enum under `$.` is `match` on any other (ch2 4). */
#define MATCH_SOURCE(arms) FRAME("  match $.input.last_source() do\n" arms "  end\n")
#define MATCH_MAYBE(arms)                                                                          \
    FRAME("  s: ?$.input.Source = $.input.last_source()\n  match s do\n" arms "  end\n")

static void check_facade_matches(void) {
    expect_whole(MATCH_SOURCE("    keyboard then end\n    mouse then end\n    gamepad then end\n"),
                 "");
    expect_whole(MATCH_SOURCE("    keyboard then end\n    _ then end\n"), "");
    expect_whole(MATCH_SOURCE("    keyboard then end\n    gamepad then end\n"),
                 "bootstrap:check-non-exhaustive");
    expect_whole(MATCH_SOURCE("    keyboard then end\n    muose then end\n    _ then end\n"),
                 "bootstrap:check-unknown-variant");
    expect_whole(MATCH_SOURCE("    keyboard then end\n    mouse then end\n    gamepad then end\n"
                              "    _ then end\n"),
                 "bootstrap:check-unreachable-arm");
    expect_whole(MATCH_SOURCE("    mouse then end\n    mouse then end\n    _ then end\n"),
                 "bootstrap:check-unreachable-arm");
    expect_whole(MATCH_SOURCE("    $.input.Source.mouse then end\n    _ then end\n"),
                 "bootstrap:check-pattern-spelling");
    expect_whole(MATCH_SOURCE("    mouse(x) then end\n    _ then end\n"), "bootstrap:check-arity");
    expect_whole(MATCH_MAYBE("    some($.input.Source.mouse) then end\n    _ then end\n"), "");
    expect_whole(MATCH_MAYBE("    some(mouse) then end\n    _ then end\n"),
                 "bootstrap:check-pattern-spelling");
    expect_whole(MATCH_MAYBE("    some($.input.Source.muose) then end\n    _ then end\n"),
                 "bootstrap:check-unknown-variant");
    expect_whole(MATCH_MAYBE("    some($.input.Key.a) then end\n    _ then end\n"),
                 "bootstrap:check-mismatch");
    /* ch6 8.4.1: a match over the set names both. */
    expect_whole("fn f(e: $.storage.WriteError)\n  match e do\n    oversize then end\n"
                 "    OutOfMemory then end\n  end\nend\n",
                 "");
    /* ch3 9.6.3: the prelude's own has a value and no name for it. */
    expect_whole("fn f(e: OutOfMemory)\n  match e do\n    _ then end\n  end\nend\n", "pending");
}

/* The arms of a match on an enum of `count` variants, all but the one at `without`. */
static void check_many_variants(size_t count, size_t without, const char *code) {
    char source[3072];
    size_t used = 0;
    used += (size_t)snprintf(source + used, sizeof source - used, "type Many = enum\n");
    for (size_t i = 0; i < count; i++) {
        used += (size_t)snprintf(source + used, sizeof source - used, "  v%zu\n", i);
    }
    used +=
        (size_t)snprintf(source + used, sizeof source - used, "end\nfn f(m: Many)\n  match m do\n");
    for (size_t i = 0; i < count; i++) {
        if (i != without) {
            used += (size_t)snprintf(source + used, sizeof source - used, "    v%zu then end\n", i);
        }
    }
    (void)snprintf(source + used, sizeof source - used, "  end\nend\n");
    expect_whole(source, code);
}

/* ch3 12.4: `for i, x in xs.pairs()` is a loop over xs, with the index too. */
#define PAIRS(body) "fn f(xs: ![4]i32)\n" body "end\n"

static void check_pairs(void) {
    static const char *const good[] = {
        PAIRS("  for i, x in xs.pairs() do\n    xs![i] = x\n  end\n"),
        PAIRS("  for i, x in xs!.pairs() do\n    x! += i as i32\n  end\n"),
        PAIRS("  for _, _ in xs[1..<3].pairs() do\n  end\n"),
        "fn f(xs: []i32) -> usize\n  for i, x in xs.pairs() do\n    return i if x == 1\n  end\n"
        "  0\nend\n",
        "fn f(xs: !List[i32])\n  for i, x in xs.pairs() do\n    xs![i] = x\n  end\nend\n",
        /* a type's own `pairs` is its own */
        "fn pairs(r: Rock) -> [2]f32\n  { r.radius, 1.0 }\nend\n"
        "fn f(r: Rock)\n  for x in r.pairs() do\n    _ = x\n  end\nend\n",
    };
    for (size_t i = 0; i < sizeof good / sizeof good[0]; i++) {
        expect_whole(good[i], "");
    }
    expect_whole(PAIRS("  for i, x in xs.pairs() do\n    x! += 1\n  end\n"),
                 "bootstrap:check-immutable");
    expect_whole(PAIRS("  for i, x in xs!.pairs() do\n    i! += 1\n  end\n"),
                 "bootstrap:check-immutable");
    expect_whole(PAIRS("  for i, x in xs.pairs() do\n    n: i32 = i\n  end\n"),
                 "bootstrap:check-mismatch");
    expect_whole(PAIRS("  for x in xs.pairs() do\n  end\n"), "bootstrap:check-loop-names");
    expect_whole(PAIRS("  for a, b, c in xs.pairs() do\n  end\n"), "bootstrap:check-loop-names");
    expect_whole(PAIRS("  for i, x in xs.pairs(1) do\n  end\n"), "bootstrap:check-arity");
    expect_whole(PAIRS("  ps := xs.pairs()\n"), "pending");
    expect_whole(PAIRS("  v := xs[1..<3]\n  for i, x in v.pairs() do\n    xs![i] = x\n  end\n"),
                 "bootstrap:check-dead-view");
    expect_whole(
        "fn f(xs: !List[i32])\n  for i, x in xs.pairs() do\n    xs!.truncate(i)\n  end\nend\n",
        "bootstrap:check-structural-iteration");
}

/* ch2 17.6, under ch3 6 and 7: what `view()` lends derives from the buffer. */
#define BUFFER(body) "persist t: !TextBuf[8] = {}\n" FRAME(body)

static void check_text_views(void) {
    expect_whole(BUFFER("  $.print(t.view())\n  t!.append(\"a\")\n  v := t.view()\n  $.print(v)\n"),
                 "");
    expect_whole("type Entry = struct\n  name: TextBuf[8] = {}\nend\nfn f(e: Entry) -> []u8\n"
                 "  return \"none\" if e.name.len == 0\n  e.name.view()\nend\n",
                 "");
    expect_whole(BUFFER("  v := t.view()\n  t!.append(\"a\")\n  $.print(v)\n"),
                 "bootstrap:check-dead-view");
    expect_whole(BUFFER("  v := t.view()\n  t!.clear()\n  $.print(v)\n"),
                 "bootstrap:check-dead-view");
    expect_whole(BUFFER("  v := t.view()\n  t! = {}\n  $.print(v)\n"), "bootstrap:check-dead-view");
    expect_whole(BUFFER("  for b in t.view() do\n    t!.clear() if b == 1\n  end\n"),
                 "bootstrap:check-dead-view");
    expect_whole(BUFFER("  v := t.view()\n  v![0] = 1\n"), "bootstrap:check-immutable");
    expect_whole(BUFFER("  $.print(t.view(1))\n"), "bootstrap:check-arity");
    expect_whole("fn f() -> []u8\n  t: TextBuf[8] = {}\n  t.view()\nend\n",
                 "bootstrap:check-view-return");
    expect_whole("fn g() -> TextBuf[8]\n  {}\nend\nfn f()\n  v := g().view()\n  $.print(v)\nend\n",
                 "bootstrap:check-temporary-view");
}

static void check_growth(void) {
    expect_linear("names", "fn f_%d() -> i32\n  f_%d()\nend\n");
    expect_linear("types", "type T_%d = struct\n  next: List[?T_%d]\nend\n");
}

LUDO_TEST_MAIN({
    check_facade_matches();
    check_many_variants(70, 70, "");
    check_many_variants(70, 69, "bootstrap:check-non-exhaustive");
    check_pairs();
    check_text_views();
    /* ch1 5.6.1: an unannotated const takes its initialiser's type, and a
       bare literal has none. */
    expect("const MAX = 64\n", "bootstrap:check-ambiguous-literal");
    expect("const MAX: usize = 64\n", "");
    expect("const MAX: u8 = 300\n", "bootstrap:check-literal-range");
    expect("fn f() -> i32\n  1\nend\nconst MAX: i32 = f()\n", "bootstrap:check-not-constant");

    /* ch1 6.7.2: a function with a return type does not fall off its end. */
    expect("fn f(x: bool) -> i32\n  if x then\n    return 1\n  end\nend\n",
           "bootstrap:check-missing-return");
    expect("fn f(x: bool) -> i32\n  if x then\n    return 1\n  else\n    return 2\n  end\nend\n",
           "");
    expect("fn f(x: bool) -> i32\n  while x do\n    return 1\n  end\nend\n",
           "bootstrap:check-missing-return");

    /* ch2 4.3: exhaustive, naming the uncovered variant. */
    expect("fn f(s: Shape) -> f32\n  match s do\n    point then\n      return 0.0\n    end\n"
           "  end\nend\n",
           "bootstrap:check-non-exhaustive");
    expect("fn f(s: Shape) -> f32\n  match s do\n    point then\n      return 0.0\n    end\n"
           "    _ then\n      return 1.0\n    end\n  end\nend\n",
           "");

    /* ch2 4.5.1-4.5.3 (#162): an arm the earlier arms cover is an error. */
    expect("fn f(s: Shape) -> f32\n  match s do\n    _ then\n      return 0.0\n    end\n"
           "    point then\n      return 1.0\n    end\n  end\nend\n",
           "bootstrap:check-unreachable-arm");
    expect(
        "fn f(s: Shape) -> f32\n  match s do\n    point then\n      return 0.0\n    end\n"
        "    point then\n      return 1.0\n    end\n    circle(r) then\n      return r\n    end\n"
        "  end\nend\n",
        "bootstrap:check-unreachable-arm");
    expect("fn f(s: Shape) -> f32\n  match s do\n    point then\n      return 0.0\n    end\n"
           "    circle(r) then\n      return r\n    end\n    _ then\n      return 1.0\n    end\n"
           "  end\nend\n",
           "bootstrap:check-unreachable-arm");
    expect("fn f(x: ?i32) -> i32\n  match x do\n    none then\n      return 0\n    end\n"
           "    some(n) then\n      return n\n    end\n    _ then\n      return 1\n    end\n"
           "  end\nend\n",
           "bootstrap:check-unreachable-arm");
    check_pattern_names();
    check_binding_conditions();
    check_enum_comparisons();
    check_absences();
    check_joined_lines();
    check_reads_before_the_first_frame();

    /* ch2 9.10: ?T is never used where T is required. */
    expect("fn f(x: ?Rock) -> f32\n  x.radius\nend\n", "bootstrap:check-optional-as-value");
    expect("fn f(x: ?Rock) -> f32\n  x?.radius or 0.0\nend\n", "");

    /* ch2 16.4: conditions are bool only. */
    expect("fn f(n: i32) -> i32\n  return 1 if n\n  0\nend\n", "bootstrap:check-condition");

    /* ch2 5.8: a generic becomes a value only when instantiated. */
    expect("fn first[T](xs: []T) -> ?T\n  return none\nend\n"
           "fn f() -> i32\n  g := first\n  0\nend\n",
           "bootstrap:check-generic-value");

    /* ch2 12.2.1: a local is rebound whole; a parameter is never rebound;
       writing into a place needs the mark, and the mark needs a ! binding. */
    expect("fn f() -> i32\n  n: i32 = 0\n  n += 1\n  n\nend\n", "");
    expect("fn f(n: i32) -> i32\n  n = 1\n  n\nend\n", "bootstrap:check-immutable");
    expect("fn f(r: !Rock)\n  r.radius = 1.0\nend\n", "bootstrap:check-unmarked-mutation");
    expect("fn f(r: Rock)\n  r!.radius = 1.0\nend\n", "bootstrap:check-immutable");
    expect("fn f(r: !Rock)\n  r!.radius = 1.0\nend\n", "");
    expect("fn g(r: !Rock)\n  r!.radius = 1.0\nend\nfn f(r: !Rock)\n  g(r)\nend\n",
           "bootstrap:check-unmarked-mutation");

    /* ch1 3.2 and ch2 3.1: no silent pick, and distinct loses arithmetic. */
    expect("fn f() -> bool\n  1 < 2\nend\n", "bootstrap:check-ambiguous-literal");
    expect("fn f(a: Id, b: Id) -> Id\n  a + b\nend\n", "bootstrap:check-operator");
    expect("fn f(a: Id, b: Id) -> bool\n  a < b\nend\n", "");
    expect("fn f(a: i32, b: i64) -> i32\n  a + b\nend\n", "bootstrap:check-operator");

    /* ch2 4.6.1: a variant is constructed qualified, with its payload. */
    expect("fn f() -> Shape\n  Shape.circle(1.0)\nend\n", "");
    expect("fn f() -> Shape\n  Shape.circle\nend\n", "bootstrap:check-arity");
    expect("fn f() -> Shape\n  Shape.square\nend\n", "bootstrap:check-unknown-variant");

    expect("fn f() -> i32\n  nope\nend\n", "bootstrap:check-unknown-name");
    expect("fn f() -> i32\n  0\nend\nfn f() -> i32\n  1\nend\n", "bootstrap:check-duplicate");

    check_band2();
    check_band3();
    check_review();
    check_accepts();
    check_supply();
    check_modules();
    check_module_name();
    check_band5();
    check_band6();
    check_growth();
})
