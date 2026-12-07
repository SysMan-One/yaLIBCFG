/*
**  yaLIBCFG test: no memory, and the exact count of every cut of a diagnostic.
**
**  Linked with -Wl,--wrap=malloc,--wrap=realloc (the library is static): malloc and realloc fail
**  when told to.  Every text is checked the same way: the octets it shows of the original (the text
**  without its marks) and the N of all its marks make the original whole, and the N of the marks
**  make CFG$DIAG.MORE.
**
**  argv[1] - a work directory (unused, for the same command line as the others).
*/
#define _GNU_SOURCE
#include "t_util.h"
#include "utility_routines.h"

void	*__real_malloc (size_t);
void	*__real_realloc (void *, size_t);

static size_t	g_msize;			/* malloc of this size fails			*/
static int	g_mnth, g_mcount;		/* the g_mnth-th malloc from now fails		*/
static int	g_mall;				/* every malloc fails				*/
static int	g_rnth, g_rcount;		/* the g_rnth-th realloc from now fails		*/

void	*__wrap_malloc (size_t n)
{
	if ( g_mall || (g_msize && (n == g_msize)) )
		return NULL;

	if ( g_mnth && (++g_mcount == g_mnth) )
		return NULL;

	return __real_malloc(n);
}

void	*__real_calloc (size_t, size_t);
char	*__real_strdup (const char *);

void	*__wrap_calloc (size_t n, size_t m)			/* counted with malloc			*/
{
	if ( g_mall || (g_mnth && (++g_mcount == g_mnth)) )
		return NULL;

	return __real_calloc(n, m);
}

char	*__wrap_strdup (const char *s)
{
	if ( g_mall || (g_mnth && (++g_mcount == g_mnth)) )
		return NULL;

	return __real_strdup(s);
}

void	*__wrap_realloc (void *p, size_t n)
{
	if ( g_rnth && (++g_rcount == g_rnth) )
		return NULL;

	return __real_realloc(p, n);
}

#define	OK(x)		CHECK((x) & 1, "%s failed", #x)

/*
**  The marks of a text: "... (N more octets)" and "... (N more octets) ...".  Gives the sum of N and
**  the octets of the original shown (the text without the marks).
*/
static void	marks (const char *t, uint32_t len, uint64_t *sum, uint32_t *shown, int *count)
{
	uint32_t	i = 0, mk = 0;

	*sum = 0;
	*count = 0;

	while ( i < len )
		{
		unsigned	n;
		int		e = 0;

		if ( (len - i > 5) && !memcmp(t + i, "... (", 5) && (1 == sscanf(t + i, "... (%u more octets)%n", &n, &e)) && e )
			{
			if ( (len - i - (uint32_t) e >= 4) && !memcmp(t + i + e, " ...", 4) )
				e += 4;

			*sum += n;
			mk += (uint32_t) e;
			(*count)++;
			i += (uint32_t) e;
			}
		else	i++;
		}

	*shown = len - mk;
}

static const CFG$SCHEMA	ps[] = {
	{ .name = "id",  .type = CFG$K_TYPE_STRING, .flags = CFG$M_KEY },
	{ .name = "mtu", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 64, .max = 9216 },
	{ .name = NULL } };
static const CFG$SCHEMA	pe = { .type = CFG$K_TYPE_GROUP, .sub = ps };
static const CFG$SCHEMA	rs[] = { { .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &pe }, { .name = NULL } };

static const CFG$SCHEMA	pss[] = {
	{ .name = "id",  .type = CFG$K_TYPE_STRING, .flags = CFG$M_KEY },
	{ .name = "mtu", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE | CFG$M_FALLBACK, .min = 64, .max = 9216 },
	{ .name = NULL } };
static const CFG$SCHEMA	pes = { .type = CFG$K_TYPE_GROUP, .sub = pss };
static const CFG$SCHEMA	rss[] = { { .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &pes }, { .name = NULL } };

static const CFG$SCHEMA	ls[] = { { .name = "s", .type = CFG$K_TYPE_STRING, .flags = CFG$M_LENGTH, .min = 0, .max = 4 }, { .name = NULL } };

static CFG$TREE *	p (const char *txt)
{
	CFG$TREE	*t = NULL;

	cfg$parse_buf(txt, (uint32_t) strlen(txt), "main.cfg", 0, &t);
	return t;
}

/* A list element with a key of KLEN octets ('a'..'z' or the euro sign) and a bad MTU */
static char *	keytext (uint32_t klen, int utf, char **key)
{
	char	*txt, *k;

	if ( utf )
		klen -= klen % 3;				/* whole euro signs: valid UTF-8	*/

	txt = malloc(klen + 200);
	k = malloc(klen + 1);

	for ( uint32_t i = 0; i < klen; i++ )
		k[i] = utf ? "\xE2\x82\xAC"[i % 3] : (char) ('a' + i % 26);

	k[klen] = 0;
	sprintf(txt, "ports = ( { id = \"%s\"; mtu = 99999; } );\n", k);
	*key = k;
	return txt;
}

#define	NOVALUE		"(value not shown: no memory)"
static int	g_novalue;			/* runs where a value could not be made		*/

/*
** The diagnostic 0 against the original: "ports.[id="KEY"].mtu = 99999, allowed 64..9216"[ - the default is
** taken]; a value that could not be made is NOVALUE in place of 99999 (and not counted in MORE)
*/
static void	exact (CFG$TREE *t, const char *key, int soft, const char *what)
{
	CFG$DIAG	d;
	uint64_t	sum;
	uint32_t	shown;
	int		cnt;
	size_t		orig = strlen("ports.[id=\"\"].mtu = 99999, allowed 64..9216") + strlen(key) + (soft ? 23 : 0);

	if ( !(1 & cfg$diag_get(t, 0, &d)) )
		{
		CHECK(0, "%s: no diagnostic", what);
		return;
		}

	if ( memmem(d.text, d.textlen, NOVALUE, strlen(NOVALUE)) )
		{
		orig = orig - 5 + strlen(NOVALUE);
		CHECK(!d.value, "%s: no value given for a value not made", what);
		g_novalue++;
		}

	marks(d.text, d.textlen, &sum, &shown, &cnt);
	CHECK(sum == d.more, "%s: the N of the marks %llu, MORE %u", what, (unsigned long long) sum, d.more);
	CHECK(shown + sum == orig, "%s: shown %u + N %llu != %zu [%.*s]", what, shown, (unsigned long long) sum, orig, (int) d.textlen, d.text);
	CHECK(d.textlen <= CFG$K_MAXDIAGTXT, "%s: %u octets", what, d.textlen);

	if ( soft )
		CHECK((d.textlen > 23) && !memcmp(d.text + d.textlen - 23, " - the default is taken", 23), "%s: the tail stays", what);
}

int	main (int argc, char **argv)
{
	CFG$TREE	*t;
	CFG$DIAG	d;
	char		*txt, *key, msg[CFG$K_MAXDIAGMSG];
	uint32_t	len;
	unsigned	sts;

	cfg$inimsg();

	/* 1. The record falls back to its 160 octets (malloc of the detail fails): a path cut in the
	**    middle, the end cut too - the marks swallowed by the end cut counted by what they stood for */
	for ( int utf = 0; utf < 2; utf++ )
		for ( int soft = 0; soft < 2; soft++ )
			for ( uint32_t klen = 100; klen <= 1500; klen += 200 )
				{
				char	what[64];

				snprintf(what, sizeof(what), "fallback klen %u utf %d soft %d", klen, utf, soft);
				txt = keytext(klen, utf, &key);

				t = p(txt);
				sts = cfg$validate(t, soft ? rss : rs, NULL, NULL);
				CHECK(sts == (soft ? STS$K_SUCCESS : CFG$_INVALID), "%s: %08X", what, sts);
				exact(t, key, soft, what);
				OK(cfg$diag_get(t, 0, &d));
				len = d.textlen;
				cfg$free(t);

				t = p(txt);
				g_msize = len + 1;
				sts = cfg$validate(t, soft ? rss : rs, NULL, NULL);
				g_msize = 0;
				OK(cfg$diag_get(t, 0, &d));
				CHECK((len <= 160) || (d.textlen <= 160), "%s: in the record itself, %u", what, d.textlen);
				exact(t, key, soft, what);
				cfg$free(t);
				free(txt);
				free(key);
				}

	/* 2. Every malloc in turn fails once during a validation: NOMEM or a result, never a silent loss.
	**    The key of the path is made without the heap when CFG$$TEXT_FLAT fails (its full text), a value
	**    that cannot be made is "(value not shown: no memory)" and the status is CFG$_NOMEM */
	txt = keytext(300, 0, &key);
	for ( int n = 1; n <= 60; n++ )
		{
		char	what[64];

		snprintf(what, sizeof(what), "malloc %d fails", n);
		t = p(txt);
		g_mcount = 0; g_mnth = n;
		sts = cfg$validate(t, rs, NULL, NULL);
		g_mnth = 0;
		CHECK((sts == CFG$_INVALID) || (sts == CFG$_NOMEM), "%s: %08X", what, sts);

		if ( 1 & cfg$diag_get(t, 0, &d) )
			{
			if ( memmem(d.text, d.textlen, NOVALUE, strlen(NOVALUE)) )
				CHECK(sts == CFG$_NOMEM, "%s: a value not made, NOMEM", what);

			exact(t, key, 0, what);

			/* Not cut (the record had its memory): the key whole, made with the heap or without */
			if ( !d.more )
				CHECK((d.textlen > 11 + 300) && !memcmp(d.text, "ports.[id=\"", 11) && !memcmp(d.text + 11, key, 300),
					"%s: the key whole [%.*s]", what, (int) d.textlen, d.text);
			}
		cfg$free(t);
		}
	free(txt);
	free(key);

	/* 3. The path cannot grow (realloc fails): CFG$_NOMEM, the lost part marked where it is - at the
	**    end of the path - and counted */
	txt = keytext(400, 0, &key);
	{
	int	seen = 0;

	for ( int n = 1; n <= 8; n++ )
		{
		char		what[64];
		uint64_t	sum;
		uint32_t	shown;
		int		cnt;

		snprintf(what, sizeof(what), "realloc %d fails", n);
		t = p(txt);
		g_rcount = 0; g_rnth = n;
		sts = cfg$validate(t, rs, NULL, NULL);
		g_rnth = 0;
		CHECK((sts == CFG$_INVALID) || (sts == CFG$_NOMEM), "%s: %08X", what, sts);

		if ( (sts == CFG$_NOMEM) && (1 & cfg$diag_get(t, 0, &d)) )
			{
			/* Another realloc than that of the path (CFG$$TEXT_FLAT of the key - made without the heap -
			** or of the value - "(value not shown: no memory)") or the path's own: its lost part marked at its end */
			marks(d.text, d.textlen, &sum, &shown, &cnt);

			if ( cnt )
				{
				CHECK((cnt == 1) && (sum == d.more) && strstr(d.text, " more octets) = 99999"), "%s: one mark at the end of the path [%.*s]",
					what, (int) d.textlen, d.text);
				CHECK(d.path && (d.pathlen + 26 == d.textlen), "%s: the path ends at the mark", what);
				seen++;
				}

			exact(t, key, 0, what);
			}

		cfg$free(t);
		}

	CHECK(seen, "realloc: no run lost a part of the path");
	CHECK(g_novalue, "no run met a value that could not be made");
	}
	free(txt);
	free(key);

	/* 4. A long value: "... (N more octets)", N exact, in MORE */
	{
	char	big[300];
	int	o = snprintf(big, sizeof(big), "s = \"");

	for ( int i = 0; i < 200; i++ )
		big[o++] = 'v';
	o += snprintf(big + o, sizeof(big) - o, "\";\n");
	t = p(big);
	CHECK(cfg$validate(t, ls, NULL, NULL) == CFG$_INVALID, "value: INVALID");
	OK(cfg$diag_get(t, 0, &d));
	{
	uint64_t	sum;
	uint32_t	shown;
	int		cnt;
	size_t		orig = strlen("s = \"\" is 200 long, allowed 0..4") + 200;

	marks(d.text, d.textlen, &sum, &shown, &cnt);
	CHECK((cnt == 1) && (sum == d.more) && (shown + sum == orig), "value: shown %u + N %llu != %zu [%.*s]", shown, (unsigned long long) sum, orig,
		(int) d.textlen, d.text);
	CHECK(d.value && (d.valuelen < 80) && (d.value[d.valuelen - 1] == '"') && strstr(d.value, "... ("), "value: [%.*s]", (int) d.valuelen, d.value);
	}
	cfg$free(t);
	}

	/* 5. CFG$DIAG_MESSAGE with no memory: CFG$_NOMEM, an empty text */
	txt = keytext(10, 0, &key);
	t = p(txt);
	cfg$validate(t, rs, NULL, NULL);
	g_mall = 1;
	sts = cfg$diag_message(t, 0, 0, msg, sizeof(msg), &len);
	g_mall = 0;
	CHECK((sts == CFG$_NOMEM) && !msg[0] && !len, "message: NOMEM %08X", sts);
	cfg$free(t);
	free(txt);
	free(key);

	/* 6. CFG$DIAG_MESSAGE cut to a buffer: the marks of the detail it takes counted by what they stood
	**    for - the original shown + all N == the original of the whole message */
	txt = keytext(1500, 0, &key);
	t = p(txt);
	cfg$validate(t, rs, NULL, NULL);
	{
	uint64_t	sum0, sum;
	uint32_t	shown0, shown;
	int		cnt;

	OK(cfg$diag_message(t, 0, CFG$M_DIAG_PREFIX, msg, sizeof(msg), &len));
	marks(msg, len, &sum0, &shown0, &cnt);

	for ( uint32_t bs = CFG$K_MINDIAGBUF; bs < len + 2; bs += 7 )
		{
		char	sm[2048];

		sts = cfg$diag_message(t, 0, CFG$M_DIAG_PREFIX, sm, bs, &len);
		marks(sm, len, &sum, &shown, &cnt);
		CHECK((len < bs) && (shown + sum == shown0 + sum0), "buffer %u: shown %u + N %llu != %llu [%s]", bs, shown, (unsigned long long) sum,
			(unsigned long long) (shown0 + sum0), sm);
		OK(cfg$diag_message(t, 0, CFG$M_DIAG_PREFIX, msg, sizeof(msg), &len));
		}
	}
	cfg$free(t);
	free(txt);
	free(key);

	/* 7. A file name of 70000 octets: CFG$DIAG_MESSAGE shortens it in the middle, the position stays */
	{
	char		*name = malloc(70001);
	uint64_t	sum;
	uint32_t	shown;
	int		cnt;
	const char	*want = " line 2 column 5";

	for ( int i = 0; i < 70000; i++ )
		name[i] = (char) ('A' + i % 26);
	name[70000] = 0;
	t = NULL;
	cfg$parse_buf("a = 1;\nb = ;\n", 13, name, 0, &t);
	sts = cfg$diag_message(t, 0, CFG$M_DIAG_PREFIX, msg, sizeof(msg), &len);
	marks(msg, len, &sum, &shown, &cnt);
	CHECK((sts == STS$K_SUCCESS) && (len < sizeof(msg)) && !strcmp(msg + len - strlen(want), want), "long name: %08X [...%s]", sts,
		len > 40 ? msg + len - 40 : msg);
	OK(cfg$diag_get(t, 0, &d));
	CHECK((cnt == 1) && (shown + sum == strlen("%CFG-E-SYNTAX, syntax error: , ") + d.textlen + 70000 + strlen(want)), "long name: shown %u + N %llu",
		shown, (unsigned long long) sum);
	cfg$free(t);
	free(name);
	}

	/* 8. A name of the file 65400..65560 octets (by CFG$PARSE_BUF) and a message without the position or
	**    with it: the text whole, never cut by $FAO (TheWorks 50-4, the third critic) */
	{
	char	*name = malloc(70000);

	for ( uint32_t fl = 65400; fl < 65560; fl += 3 )
		{
		char		want[2000];
		int		wl;
		uint64_t	sum;
		uint32_t	shown;
		int		cnt;

		memset(name, 'A', fl);
		name[fl] = 0;
		t = NULL;
		cfg$parse_buf("a = 1;\nb = ;\n", 13, name, 0, &t);
		OK(cfg$diag_get(t, 0, &d));
		wl = snprintf(want, sizeof(want), "syntax error: %.*s", (int) d.textlen, d.text);
		sts = cfg$diag_message(t, 0, CFG$M_DIAG_NOPOS, msg, sizeof(msg), &len);
		CHECK((sts == STS$K_SUCCESS) && ((int) len == wl) && !memcmp(msg, want, wl), "nopos, name %u: %08X %u [%s]", fl, sts, len, msg);

		sts = cfg$diag_message(t, 0, 0, msg, sizeof(msg), &len);
		marks(msg, len, &sum, &shown, &cnt);
		CHECK((sts == STS$K_SUCCESS) && (cnt == 1) && (shown + sum == (uint64_t) wl + 2 + fl + strlen(" line 2 column 5"))
			&& !strcmp(msg + len - 16, " line 2 column 5"), "pos, name %u: %08X %u", fl, sts, len);
		cfg$free(t);
		}

	free(name);
	}

	/* 9. Keys of every form, with the heap and without (malloc or realloc failing in turn): the path is
	**    the same - the form of an integer, a float, the escapes of a string - and a float of a range is
	**    always told (no heap needed for numbers) */
	{
	static const CFG$SCHEMA	ks64[] = { { .name = "id", .type = CFG$K_TYPE_INT64, .flags = CFG$M_KEY },
					   { .name = "mtu", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 64, .max = 9216 }, { .name = NULL } };
	static const CFG$SCHEMA	ks32[] = { { .name = "id", .type = CFG$K_TYPE_INT, .flags = CFG$M_KEY },
					   { .name = "mtu", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 64, .max = 9216 }, { .name = NULL } };
	static const CFG$SCHEMA	ksf[] = { { .name = "id", .type = CFG$K_TYPE_FLOAT, .flags = CFG$M_KEY },
					  { .name = "mtu", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 64, .max = 9216 }, { .name = NULL } };
	static const CFG$SCHEMA	kss[] = { { .name = "id", .type = CFG$K_TYPE_STRING, .flags = CFG$M_KEY },
					  { .name = "mtu", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 64, .max = 9216 }, { .name = NULL } };
	static const CFG$SCHEMA	e64 = { .type = CFG$K_TYPE_GROUP, .sub = ks64 }, e32 = { .type = CFG$K_TYPE_GROUP, .sub = ks32 },
				ef = { .type = CFG$K_TYPE_GROUP, .sub = ksf }, es = { .type = CFG$K_TYPE_GROUP, .sub = kss };
	static const CFG$SCHEMA	r64[] = { { .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &e64 }, { .name = NULL } },
				r32[] = { { .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &e32 }, { .name = NULL } },
				rf[] = { { .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &ef }, { .name = NULL } },
				rst[] = { { .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &es }, { .name = NULL } };
	static const struct { const char *key; const CFG$SCHEMA *sch; const char *path; } kc[] = {
		{ "0x1FL",		r64,	"ports.[id=0x1FL].mtu" },
		{ "0b101L",		r64,	"ports.[id=0b101L].mtu" },
		{ "0o17",		r32,	"ports.[id=0o17].mtu" },
		{ "%X001F",		r32,	"ports.[id=%X001F].mtu" },
		{ "027",		r32,	"ports.[id=027].mtu" },
		{ "-5",			r32,	"ports.[id=-5].mtu" },
		{ "1.5",		rf,	"ports.[id=1.5].mtu" },
		{ "2.5e-30",		rf,	"ports.[id=2.5e-30].mtu" },
		{ "\"a\\\"b\\nc\"",	rst,	"ports.[id=\"a\\\"b\\nc\"].mtu" } };
	static const CFG$SCHEMA	fs[] = { { .name = "f", .type = CFG$K_TYPE_FLOAT, .flags = CFG$M_RANGE, .fmin = 1.5, .fmax = 2.5 }, { .name = NULL } };

	for ( uint32_t c = 0; c < sizeof(kc) / sizeof(kc[0]); c++ )
		for ( int mode = 0; mode < 2; mode++ )
			for ( int n = 0; n <= 40; n++ )
				{
				char	b[256];

				snprintf(b, sizeof(b), "ports = ( { id = %s; mtu = 99999; } );\n", kc[c].key);
				t = p(b);
				g_mcount = g_rcount = 0;

				if ( mode )
					g_rnth = n;
				else	g_mnth = n;

				sts = cfg$validate(t, kc[c].sch, NULL, NULL);
				g_mnth = g_rnth = 0;

				/* The path whole - unless the path itself could not grow: then it is marked, NOMEM */
				if ( (1 & cfg$diag_get(t, 0, &d)) && (sts == CFG$_NOMEM) && d.path && memmem(d.path, d.pathlen, " more octets)", 13) )
					;
				else if ( 1 & cfg$diag_get(t, 0, &d) )
					CHECK(d.path && (d.pathlen == strlen(kc[c].path)) && !memcmp(d.path, kc[c].path, d.pathlen),
						"key %s, %s %d fails: %08X path [%.*s]", kc[c].key, mode ? "realloc" : "malloc", n, sts, d.path ? (int) d.pathlen : 0,
						d.path ? d.path : "");
				else	CHECK(sts == CFG$_NOMEM, "key %s: no diagnostic but %08X", kc[c].key, sts);

				cfg$free(t);
				}

	for ( int mode = 0; mode < 2; mode++ )
		for ( int n = 0; n <= 20; n++ )
			{
			t = p("f = 9.25;\n");
			g_mcount = g_rcount = 0;

			if ( mode )
				g_rnth = n;
			else	g_mnth = n;

			sts = cfg$validate(t, fs, NULL, NULL);
			g_mnth = g_rnth = 0;

			/* The range always told; the path or the value may be lost to no memory - marked, NOMEM */
			if ( (1 & cfg$diag_get(t, 0, &d)) && (sts == CFG$_NOMEM) )
				CHECK((d.textlen >= 18) && !memcmp(d.text + d.textlen - 18, ", allowed 1.5..2.5", 18), "float range, %s %d fails: [%.*s]", mode ? "realloc" : "malloc", n,
					(int) d.textlen, d.text);
			else if ( 1 & cfg$diag_get(t, 0, &d) )
				CHECK((d.textlen == strlen("f = 9.25, allowed 1.5..2.5")) && !memcmp(d.text, "f = 9.25, allowed 1.5..2.5", d.textlen),
					"float range, %s %d fails: %08X [%.*s]", mode ? "realloc" : "malloc", n, sts, (int) d.textlen, d.text);
			else	CHECK(sts == CFG$_NOMEM, "float range: no diagnostic but %08X", sts);

			cfg$free(t);
			}
	}

	printf("t_nomem: %d check(s), %d failed\n", g_total, g_fail);
	return g_fail ? 1 : 0;
}
