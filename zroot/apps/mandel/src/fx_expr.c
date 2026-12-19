/*
 * Formula compiler and evaluator, Q16.16 fixed point (the v66 core has no
 * double precision and the app is built without floating point).
 *
 * Grammar, JavaScript precedence (tixy.land formulas paste as they are):
 *   expr    := binary [ '?' expr ':' expr ]
 *   binary  := unary { op unary }	|| && | ^ & == != < <= > >= + - * / %
 *   unary   := ( '-' | '+' | '!' | '~' ) unary | primary
 *   primary := number | t | i | x | y | PI | fn '(' args ')' | '(' expr ')'
 * "Math." before a name is accepted and ignored. Arithmetic saturates;
 * division and remainder by zero give 0. Nesting is limited so the parser
 * cannot overflow the shell thread's stack.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "fx_expr.h"

enum {
	OP_NUM, OP_T, OP_I, OP_X, OP_Y, OP_RAND,
	OP_NEG, OP_NOT, OP_BNOT,
	OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
	OP_LT, OP_LE, OP_GT, OP_GE, OP_EQ, OP_NE,
	OP_BAND, OP_BOR, OP_BXOR, OP_LAND, OP_LOR,
	OP_FN1, OP_FN2,
	OP_JZ, OP_JMP,
};

enum { F_SIN, F_COS, F_TAN, F_ABS, F_SQRT, F_FLOOR, F_CEIL, F_ROUND, F_SIGN };
enum { F_MIN, F_MAX, F_ATAN2, F_HYPOT, F_POW };

#define PI_Q16		205887		/* pi * 65536 */
#define TWO_PI_Q16	411775
#define HALF_PI_Q16	102944
#define MAX_DEPTH	16
#define MAX_INT		32767

static const struct {
	const char *name;
	uint8_t op, arg, nargs;
} fns[] = {
	{ "sin", OP_FN1, F_SIN, 1 }, { "cos", OP_FN1, F_COS, 1 }, { "tan", OP_FN1, F_TAN, 1 },
	{ "abs", OP_FN1, F_ABS, 1 }, { "sqrt", OP_FN1, F_SQRT, 1 },
	{ "floor", OP_FN1, F_FLOOR, 1 }, { "ceil", OP_FN1, F_CEIL, 1 },
	{ "round", OP_FN1, F_ROUND, 1 }, { "sign", OP_FN1, F_SIGN, 1 },
	{ "min", OP_FN2, F_MIN, 2 }, { "max", OP_FN2, F_MAX, 2 },
	{ "atan2", OP_FN2, F_ATAN2, 2 }, { "hypot", OP_FN2, F_HYPOT, 2 },
	{ "pow", OP_FN2, F_POW, 2 }, { "random", OP_RAND, 0, 0 },
};

/* binary operators, longest spelling first; prec higher binds tighter */
static const struct {
	const char *s;
	uint8_t op, prec;
} bops[] = {
	{ "===", OP_EQ, 6 }, { "!==", OP_NE, 6 },
	{ "||", OP_LOR, 1 }, { "&&", OP_LAND, 2 }, { "==", OP_EQ, 6 }, { "!=", OP_NE, 6 },
	{ "<=", OP_LE, 7 }, { ">=", OP_GE, 7 },
	{ "|", OP_BOR, 3 }, { "^", OP_BXOR, 4 }, { "&", OP_BAND, 5 },
	{ "<", OP_LT, 7 }, { ">", OP_GT, 7 },
	{ "+", OP_ADD, 8 }, { "-", OP_SUB, 8 },
	{ "*", OP_MUL, 9 }, { "/", OP_DIV, 9 }, { "%", OP_MOD, 9 },
};

struct parser {
	const char *s, *p;
	struct fx_prog *prog;
	int depth, sp, maxsp;
};

static int fail(struct parser *ps, const char *msg)
{
	if (ps->prog->err == NULL) {
		ps->prog->err = msg;
		ps->prog->err_pos = (int)(ps->p - ps->s);
	}
	return -1;
}

static void skip(struct parser *ps)
{
	while (*ps->p == ' ' || *ps->p == '\t') {
		ps->p++;
	}
}

static int emit(struct parser *ps, uint8_t op, uint8_t arg, int32_t v, int push)
{
	if (ps->prog->n >= FX_PROG_OPS) {
		return fail(ps, "formula too long");
	}
	ps->prog->ops[ps->prog->n++] = (struct fx_op){ op, arg, v };
	ps->sp += push;
	if (ps->sp > ps->maxsp) {
		ps->maxsp = ps->sp;
	}
	if (ps->sp > FX_STACK) {
		return fail(ps, "formula too deep");
	}
	return 0;
}

static int is_alpha(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int is_digit(char c)
{
	return c >= '0' && c <= '9';
}

static int parse_expr(struct parser *ps);

static int parse_number(struct parser *ps)
{
	int32_t ip = 0, frac = 0, scale = 1;

	while (is_digit(*ps->p)) {
		ip = ip * 10 + (*ps->p++ - '0');
		if (ip > MAX_INT) {
			return fail(ps, "number too large");
		}
	}
	if (*ps->p == '.') {
		ps->p++;
		while (is_digit(*ps->p)) {
			if (scale < 100000) {
				frac = frac * 10 + (*ps->p - '0');
				scale *= 10;
			}
			ps->p++;
		}
	}
	if (is_alpha(*ps->p) || *ps->p == '.') {
		return fail(ps, "bad number");
	}
	return emit(ps, OP_NUM, 0, ip * FX_ONE + (int32_t)(((int64_t)frac * FX_ONE) / scale), 1);
}

static int parse_name(struct parser *ps)
{
	char name[12];
	int n = 0;
	const char *at = ps->p;

	if (strncmp(ps->p, "Math.", 5) == 0) {
		ps->p += 5;
	}
	while (is_alpha(*ps->p) || is_digit(*ps->p)) {
		if (n >= (int)sizeof(name) - 1) {
			return fail(ps, "unknown name");
		}
		name[n++] = *ps->p++;
	}
	name[n] = '\0';
	if (n == 1 && strchr("tixy", name[0]) != NULL) {
		static const uint8_t var[] = { OP_T, OP_I, OP_X, OP_Y };

		return emit(ps, var[strchr("tixy", name[0]) - "tixy"], 0, 0, 1);
	}
	if (strcmp(name, "PI") == 0) {
		return emit(ps, OP_NUM, 0, PI_Q16, 1);
	}
	for (unsigned int k = 0; k < sizeof(fns) / sizeof(fns[0]); k++) {
		if (strcmp(name, fns[k].name) != 0) {
			continue;
		}
		skip(ps);
		if (*ps->p != '(') {
			return fail(ps, "expected (");
		}
		ps->p++;
		for (int a = 0; a < fns[k].nargs; a++) {
			if (a > 0) {
				skip(ps);
				if (*ps->p != ',') {
					return fail(ps, "expected ,");
				}
				ps->p++;
			}
			if (parse_expr(ps)) {
				return -1;
			}
		}
		skip(ps);
		if (*ps->p != ')') {
			return fail(ps, "expected )");
		}
		ps->p++;
		/* FN1 pops 1 pushes 1, FN2 pops 2 pushes 1, RAND pushes 1 */
		return emit(ps, fns[k].op, fns[k].arg, 0, 1 - fns[k].nargs);
	}
	ps->p = at;
	return fail(ps, "unknown name");
}

static int parse_unary(struct parser *ps)
{
	skip(ps);
	char c = *ps->p;

	if (c == '-' || c == '+' || c == '!' || c == '~') {
		ps->p++;
		if (++ps->depth > MAX_DEPTH) {
			return fail(ps, "formula too deep");
		}
		if (parse_unary(ps)) {
			return -1;
		}
		ps->depth--;
		if (c == '-') {
			return emit(ps, OP_NEG, 0, 0, 0);
		}
		if (c == '!') {
			return emit(ps, OP_NOT, 0, 0, 0);
		}
		if (c == '~') {
			return emit(ps, OP_BNOT, 0, 0, 0);
		}
		return 0;
	}
	if (is_digit(c) || (c == '.' && is_digit(ps->p[1]))) {
		return parse_number(ps);
	}
	if (is_alpha(c)) {
		return parse_name(ps);
	}
	if (c == '(') {
		ps->p++;
		if (parse_expr(ps)) {
			return -1;
		}
		skip(ps);
		if (*ps->p != ')') {
			return fail(ps, "expected )");
		}
		ps->p++;
		return 0;
	}
	return fail(ps, c ? "unexpected character" : "unexpected end");
}

static int peek_bop(struct parser *ps, int *k)
{
	skip(ps);
	for (unsigned int j = 0; j < sizeof(bops) / sizeof(bops[0]); j++) {
		size_t l = strlen(bops[j].s);

		if (strncmp(ps->p, bops[j].s, l) == 0) {
			/* "**" is not supported; do not read it as two '*' */
			if (bops[j].op == OP_MUL && ps->p[1] == '*') {
				return 0;
			}
			*k = (int)j;
			return 1;
		}
	}
	return 0;
}

/* precedence climbing: operands bound tighter than min_prec */
static int parse_binary(struct parser *ps, int min_prec)
{
	int k;

	if (parse_unary(ps)) {
		return -1;
	}
	while (peek_bop(ps, &k) && bops[k].prec >= min_prec) {
		ps->p += strlen(bops[k].s);
		if (++ps->depth > MAX_DEPTH) {
			return fail(ps, "formula too deep");
		}
		if (parse_binary(ps, bops[k].prec + 1)) {
			return -1;
		}
		ps->depth--;
		if (emit(ps, bops[k].op, 0, 0, -1)) {
			return -1;
		}
	}
	return 0;
}

static int parse_expr(struct parser *ps)
{
	if (++ps->depth > MAX_DEPTH) {
		return fail(ps, "formula too deep");
	}
	if (parse_binary(ps, 1)) {
		return -1;
	}
	skip(ps);
	if (*ps->p == '?') {
		uint32_t jz, jmp;

		ps->p++;
		jz = ps->prog->n;
		if (emit(ps, OP_JZ, 0, 0, -1) || parse_expr(ps)) {
			return -1;
		}
		skip(ps);
		if (*ps->p != ':') {
			return fail(ps, "expected :");
		}
		ps->p++;
		jmp = ps->prog->n;
		/* the else branch pushes onto the same slot as the then branch */
		if (emit(ps, OP_JMP, 0, 0, -1)) {
			return -1;
		}
		ps->prog->ops[jz].v = (int32_t)ps->prog->n;
		if (parse_expr(ps)) {
			return -1;
		}
		ps->prog->ops[jmp].v = (int32_t)ps->prog->n;
	}
	ps->depth--;
	return 0;
}

int fx_compile(const char *src, struct fx_prog *p)
{
	struct parser ps = { .s = src, .p = src, .prog = p };

	memset(p, 0, sizeof(*p));
	if (parse_expr(&ps) == 0) {
		skip(&ps);
		if (*ps.p != '\0') {
			fail(&ps, *ps.p == '*' ? "** is not supported, use pow()" : "unexpected character");
		}
	}
	if (p->err != NULL) {
		p->n = 0;
		return -1;
	}
	return 0;
}

static int32_t sat(int64_t v)
{
	return v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : (int32_t)v;
}

static int32_t qmul(int32_t a, int32_t b)
{
	return sat(((int64_t)a * b) >> 16);
}

static int32_t qdiv(int32_t a, int32_t b)
{
	return b == 0 ? 0 : sat(((int64_t)a * FX_ONE) / b);
}

int32_t fx_sin(int32_t a)
{
	int32_t x = (int32_t)(a % TWO_PI_Q16), r, x2;

	if (x > PI_Q16) {
		x -= TWO_PI_Q16;
	} else if (x < -PI_Q16) {
		x += TWO_PI_Q16;
	}
	if (x > HALF_PI_Q16) {
		x = PI_Q16 - x;
	} else if (x < -HALF_PI_Q16) {
		x = -PI_Q16 - x;
	}
	/* Taylor to x^7 on [-pi/2, pi/2], error below 2e-4 */
	x2 = qmul(x, x);
	r = FX_ONE - x2 / 42;
	r = FX_ONE - qmul(x2, r) / 20;
	r = FX_ONE - qmul(x2, r) / 6;
	return qmul(x, r);
}

static uint32_t isqrt64(uint64_t v)
{
	uint64_t r = 0, bit = 1ULL << 62;

	while (bit > v) {
		bit >>= 2;
	}
	while (bit) {
		if (v >= r + bit) {
			v -= r + bit;
			r = (r >> 1) + bit;
		} else {
			r >>= 1;
		}
		bit >>= 2;
	}
	return (uint32_t)r;
}

static int32_t atan01(int32_t z)
{
	/* pi/4 z + 0.273 z (1 - z), z in [0, 1], error below 0.005 rad */
	return qmul(PI_Q16 / 4, z) + qmul(qmul(17891, z), FX_ONE - z);
}

static int32_t qatan2(int32_t y, int32_t x)
{
	int64_t ax = x < 0 ? -(int64_t)x : x, ay = y < 0 ? -(int64_t)y : y;
	int32_t a;

	if (ax == 0 && ay == 0) {
		return 0;
	}
	if (ax >= ay) {
		a = atan01((int32_t)((ay * FX_ONE) / ax));
	} else {
		a = HALF_PI_Q16 - atan01((int32_t)((ax * FX_ONE) / ay));
	}
	if (x < 0) {
		a = PI_Q16 - a;
	}
	return y < 0 ? -a : a;
}

static int32_t qpow(int32_t b, int32_t e)
{
	int32_t n = e / FX_ONE, r = FX_ONE;
	int neg = n < 0;

	if (neg) {
		n = -n;
	}
	if (n > 32) {
		n = 32;
	}
	while (n--) {
		r = qmul(r, b);
	}
	return neg ? qdiv(FX_ONE, r) : r;
}

static int32_t fn1(uint8_t f, int32_t a)
{
	switch (f) {
	case F_SIN:
		return fx_sin(a);
	case F_COS:
		return fx_sin(sat((int64_t)a + HALF_PI_Q16));
	case F_TAN:
		return qdiv(fx_sin(a), fx_sin(sat((int64_t)a + HALF_PI_Q16)));
	case F_ABS:
		return a < 0 ? sat(-(int64_t)a) : a;
	case F_SQRT:
		return a <= 0 ? 0 : (int32_t)isqrt64((uint64_t)a << 16);
	case F_FLOOR:
		return a & ~(FX_ONE - 1);
	case F_CEIL:
		return sat(-(int64_t)(sat(-(int64_t)a) & ~(FX_ONE - 1)));
	case F_ROUND:
		return sat(((int64_t)a + FX_ONE / 2) & ~(int64_t)(FX_ONE - 1));
	case F_SIGN:
		return a > 0 ? FX_ONE : a < 0 ? -FX_ONE : 0;
	}
	return 0;
}

static int32_t fn2(uint8_t f, int32_t a, int32_t b)
{
	switch (f) {
	case F_MIN:
		return a < b ? a : b;
	case F_MAX:
		return a > b ? a : b;
	case F_ATAN2:
		return qatan2(a, b);
	case F_HYPOT:
		return sat(isqrt64((uint64_t)((int64_t)a * a) + (uint64_t)((int64_t)b * b)));
	case F_POW:
		return qpow(a, b);
	}
	return 0;
}

/* JavaScript ToInt32 of the integer part, back to Q16 after the bit op */
static int32_t ival(int32_t a)
{
	return a / FX_ONE;
}

int32_t fx_eval(const struct fx_prog *p, int32_t t, int32_t i, int32_t x, int32_t y,
		uint32_t *rng)
{
	int32_t st[FX_STACK + 1];
	int sp = 0;

	for (uint32_t pc = 0; pc < p->n; pc++) {
		const struct fx_op *o = &p->ops[pc];
		int32_t a, b;

		switch (o->op) {
		case OP_NUM:
			st[sp++] = o->v;
			continue;
		case OP_T:
			st[sp++] = t;
			continue;
		case OP_I:
			st[sp++] = i * FX_ONE;
			continue;
		case OP_X:
			st[sp++] = x * FX_ONE;
			continue;
		case OP_Y:
			st[sp++] = y * FX_ONE;
			continue;
		case OP_RAND:
			*rng ^= *rng << 13;
			*rng ^= *rng >> 17;
			*rng ^= *rng << 5;
			st[sp++] = (int32_t)(*rng >> 16);
			continue;
		case OP_NEG:
			st[sp - 1] = sat(-(int64_t)st[sp - 1]);
			continue;
		case OP_NOT:
			st[sp - 1] = st[sp - 1] ? 0 : FX_ONE;
			continue;
		case OP_BNOT:
			st[sp - 1] = sat((int64_t)~ival(st[sp - 1]) * FX_ONE);
			continue;
		case OP_FN1:
			st[sp - 1] = fn1(o->arg, st[sp - 1]);
			continue;
		case OP_JZ:
			if (st[--sp] == 0) {
				pc = (uint32_t)o->v - 1;
			}
			continue;
		case OP_JMP:
			pc = (uint32_t)o->v - 1;
			continue;
		}
		b = st[--sp];
		a = st[sp - 1];
		switch (o->op) {
		case OP_ADD:
			a = sat((int64_t)a + b);
			break;
		case OP_SUB:
			a = sat((int64_t)a - b);
			break;
		case OP_MUL:
			a = qmul(a, b);
			break;
		case OP_DIV:
			a = qdiv(a, b);
			break;
		case OP_MOD:
			a = b == 0 ? 0 : (int32_t)((int64_t)a % b);
			break;
		case OP_LT:
			a = a < b ? FX_ONE : 0;
			break;
		case OP_LE:
			a = a <= b ? FX_ONE : 0;
			break;
		case OP_GT:
			a = a > b ? FX_ONE : 0;
			break;
		case OP_GE:
			a = a >= b ? FX_ONE : 0;
			break;
		case OP_EQ:
			a = a == b ? FX_ONE : 0;
			break;
		case OP_NE:
			a = a != b ? FX_ONE : 0;
			break;
		case OP_BAND:
			a = sat((int64_t)(ival(a) & ival(b)) * FX_ONE);
			break;
		case OP_BOR:
			a = sat((int64_t)(ival(a) | ival(b)) * FX_ONE);
			break;
		case OP_BXOR:
			a = sat((int64_t)(ival(a) ^ ival(b)) * FX_ONE);
			break;
		case OP_LAND:
			a = a ? b : a;
			break;
		case OP_LOR:
			a = a ? a : b;
			break;
		case OP_FN2:
			a = fn2(o->arg, a, b);
			break;
		}
		st[sp - 1] = a;
	}
	return sp == 1 ? st[0] : 0;
}
