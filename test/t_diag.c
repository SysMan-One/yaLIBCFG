/*
**  yaLIBCFG test: the diagnostics to the program (CFG$DIAG_COUNT, CFG$DIAG_GET, CFG$DIAG_MESSAGE -
**  TheWorks 50-4) and no silent cut of a long one (50-11).
**
**  argv[1] - a work directory (made by CTest) for the log of CFG$PUTERRS.
*/
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "t_util.h"
#include "utility_routines.h"

#define	OK(x)		CHECK((x) & 1, "%s failed", #x)

static uint32_t		g_cklen;		/* the length of the text of LONG_CHECK		*/
static uint32_t		g_ckclaim;		/* 0 - tell the length written, else this one	*/

/* A check routine with a text of G_CKLEN octets: 'a'..'z' over and over, a 2-octet UTF-8 letter every 50 */
static unsigned	long_check (CFG$NODE *n, void *arg, char *msg, uint32_t msgsz, uint32_t *msglen)
{
	uint32_t	i = 0, w = (g_cklen < msgsz) ? g_cklen : msgsz;

	while ( i < w )
		{
		if ( (i % 50 == 49) && (i + 2 <= w) )
			{
			msg[i++] = (char) 0xD0;
			msg[i++] = (char) 0x96;		/* U+0416 */
			}
		else	{
			msg[i] = (char) ('a' + i % 26);
			i++;
			}
		}

	*msglen = g_ckclaim ? g_ckclaim : w;
	return CFG$_CHECK;
}

static const CFG$KEYWORD	kw[] = { { "one", 1 }, { "two", 2 }, { NULL, 0 } };

static const CFG$SCHEMA	port_s[] = {
	{ .name = "id",   .type = CFG$K_TYPE_INT, .flags = CFG$M_KEY | CFG$M_RANGE, .min = 1, .max = 64 },
	{ .name = "mtu",  .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 64, .max = 9216 },
	{ .name = "mode", .type = CFG$K_TYPE_KWD, .kwd = kw },
	{ .name = NULL }
};
static const CFG$SCHEMA	port_e = { .type = CFG$K_TYPE_GROUP, .sub = port_s };
static const CFG$SCHEMA	root_s[] = {
	{ .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &port_e },
	{ .name = "name",  .type = CFG$K_TYPE_STRING, .flags = CFG$M_REQUIRED | CFG$M_LENGTH, .min = 1, .max = 8 },
	{ .name = "v",     .type = CFG$K_TYPE_INT, .check = long_check },
	{ .name = "s",     .type = CFG$K_TYPE_INT, .flags = CFG$M_FALLBACK | CFG$M_RANGE, .min = 0, .max = 1, .check = long_check },
	{ .name = NULL }
};

/* The schema of a soft value whose text goes over the limit: a range with a long keyword list */
static CFG$KEYWORD	g_longkw[80];
static char		g_kwtext[80][24];
static CFG$SCHEMA	g_soft_s[] = {
	{ .name = "k", .type = CFG$K_TYPE_KWD, .flags = CFG$M_FALLBACK, .kwd = g_longkw },
	{ .name = NULL }
};

static CFG$TREE *	p (const char *txt)
{
	CFG$TREE	*t = NULL;

	cfg$parse_buf(txt, (uint32_t) strlen(txt), "main.cfg", 0, &t);
	return t;
}

/*
**  CFG$PUTERRS into a file; the lines from "%CFG-" on, in an array.  Returns their count.
*/
static int	puterrs_lines (CFG$TREE *t, const char *dir, char ***lines)
{
	char	path[600], *buf, *s, *e;
	size_t	len = 0;
	int	fd, n = 0;

	snprintf(path, sizeof(path), "%s/puterrs.log", dir);
	fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
	__util$setlogfd(fd);
	cfg$puterrs(t);
	__util$setlogfd(2);
	close(fd);

	buf = t_readfile(path, &len);
	*lines = calloc(64, sizeof(char *));

	for ( s = buf; s && *s && (n < 64); s = e + 1 )
		{
		char	*m;

		if ( !(e = strchr(s, '\n')) )
			e = s + strlen(s);

		if ( (m = strstr(s, "%CFG-")) && (m < e) )
			(*lines)[n++] = strndup(m, (size_t) (e - m));

		if ( !*e )
			break;
		}

	free(buf);
	return n;
}

/*
**  Every diagnostic: CFG$DIAG_MESSAGE with the prefix is the line of CFG$PUTERRS; the parts agree
*/
static void	same_as_puterrs (CFG$TREE *t, const char *dir, const char *what)
{
	char		**lines, msg[CFG$K_MAXDIAGMSG];
	uint32_t	cnt = 0, drop = 0, len = 0;
	int		n = puterrs_lines(t, dir, &lines);
	CFG$DIAG	d;

	OK(cfg$diag_count(t, &cnt, &drop));
	CHECK((uint32_t) n == cnt + (drop ? 1 : 0), "%s: %d lines of CFG$PUTERRS, %u diagnostics + %u dropped", what, n, cnt, drop);

	for ( uint32_t i = 0; i < cnt; i++ )
		{
		unsigned	sts = cfg$diag_message(t, i, CFG$M_DIAG_PREFIX, msg, sizeof(msg), &len);

		CHECK(sts == STS$K_SUCCESS, "%s: message %u: sts %08X", what, i, sts);
		OK(cfg$diag_get(t, i, &d));

		/* A long file name is shortened in the line of the log only (test 13) */
		if ( !d.file || (strlen(d.file) < 500) )
			CHECK((len == strlen(msg)) && ((int) i < n) && !strcmp(msg, lines[i]), "%s: message %u\n  api: %s\n  log: %s", what, i, msg,
				(int) i < n ? lines[i] : "(none)");

		CHECK(strstr(msg, "%CFG-") == msg, "%s: prefix", what);

		/* The detail is in the line; the file and the position too */
		{
		char	*det = strndup(d.text, d.textlen);
		CHECK(strstr(msg, det) != NULL, "%s: detail %u [%s] not in [%s]", what, i, det, msg);
		free(det);
		}

		if ( d.file )
			{
			char	pos[700];

			snprintf(pos, sizeof(pos), ", %s line %u column %u", d.file, d.line, d.col);
			CHECK((strlen(msg) > strlen(pos)) && !strcmp(msg + strlen(msg) - strlen(pos), pos), "%s: position %u: %s", what, i, msg);
			}

		if ( d.path )
			CHECK((d.pathlen <= d.textlen) && (d.path == d.text), "%s: path %u", what, i);

		if ( d.value )
			CHECK((d.value >= d.text) && (d.value + d.valuelen <= d.text + d.textlen), "%s: value %u inside the detail", what, i);
		}

	for ( int i = 0; i < n; i++ )
		free(lines[i]);

	free(lines);
}

/* The marks of a text: the sum of their N, the octets of the original shown (the text without them) */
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

/* Valid UTF-8 */
static int	utf8ok (const char *s, uint32_t n)
{
	for ( uint32_t i = 0; i < n; )
		{
		unsigned char	c = (unsigned char) s[i];
		int		k = (c < 0x80) ? 1 : ((c >> 5) == 6) ? 2 : ((c >> 4) == 14) ? 3 : ((c >> 3) == 30) ? 4 : 0;

		if ( !k )
			return 0;

		for ( int j = 1; j < k; j++ )
			if ( (i + j >= n) || ((s[i + j] & 0xC0) != 0x80) )
				return 0;

		i += (uint32_t) k;
		}

	return 1;
}

static CFG$KEYWORD	g_ukw[200];
static char		g_ukwn[200][64];
static CFG$SCHEMA	g_uks[] = { { .name = "k", .type = CFG$K_TYPE_KWD, .kwd = g_ukw }, { .name = NULL } };
static CFG$SCHEMA	g_ukss[] = { { .name = "k", .type = CFG$K_TYPE_KWD, .kwd = g_ukw, .flags = CFG$M_FALLBACK }, { .name = NULL } };

int	main (int argc, char **argv)
{
	CFG$TREE	*t;
	CFG$DIAG	d;
	uint32_t	cnt, drop, len, nerr;
	char		msg[CFG$K_MAXDIAGMSG], small[64];
	const char	*dir = argc > 1 ? argv[1] : ".";

	mkdir(dir, 0755);
	cfg$inimsg();

	/* 1. Empty: a good tree has none */
	t = p("name = \"x\";\n");
	OK(cfg$validate(t, root_s, NULL, &nerr));
	OK(cfg$diag_count(t, &cnt, &drop));
	CHECK(!cnt && !drop && !nerr, "empty: %u %u", cnt, drop);
	CHECK(cfg$diag_get(t, 0, &d) == CFG$_NOMORE, "empty: get 0 - NOMORE");
	CHECK(cfg$diag_message(t, 0, 0, msg, sizeof(msg), &len) == CFG$_NOMORE, "empty: message 0 - NOMORE");
	CHECK(cfg$diag_count(NULL, &cnt, &drop) == CFG$_BADARG, "count of NULL - BADARG");
	CHECK(cfg$diag_get(t, 0, NULL) == CFG$_BADARG, "get to NULL - BADARG");
	CHECK(cfg$diag_message(t, 0, 0, msg, 0, &len) == CFG$_BADARG, "message into 0 octets - BADARG");
	same_as_puterrs(t, dir, "empty");
	cfg$free(t);

	/* 2. A validation: the parts - path, value, position, severity */
	t = p("ports = ( { id = 9; mtu = 99999; mode = \"three\"; } );\nname = \"much-too-long-name\";\n");
	CHECK(cfg$validate(t, root_s, NULL, &nerr) == CFG$_INVALID, "validation: INVALID");
	OK(cfg$diag_count(t, &cnt, &drop));
	CHECK((cnt == 3) && !drop && (nerr == 3), "validation: %u diagnostics, %u dropped, nerr %u", cnt, drop, nerr);

	OK(cfg$diag_get(t, 0, &d));
	CHECK(d.sts == CFG$_RANGE, "range: sts %08X", d.sts);
	CHECK(d.path && (d.pathlen == 16) && !memcmp(d.path, "ports.[id=9].mtu", 16), "range: path [%.*s]", (int) d.pathlen, d.path);
	CHECK(d.value && (d.valuelen == 5) && !memcmp(d.value, "99999", 5), "range: value [%.*s]", (int) d.valuelen, d.value);
	CHECK(d.file && !strcmp(d.file, "main.cfg") && (d.line == 1) && (d.col == 21), "range: at %s %u:%u", d.file, d.line, d.col);
	CHECK(d.node != NULL && !d.err && !d.more, "range: node, err, more");
	{
	CFG$INFO	in;
	OK(cfg$node_info(d.node, &in));
	CHECK(in.name && (in.namelen == 3) && !memcmp(in.name, "mtu", 3), "range: the node is mtu");
	}

	OK(cfg$diag_message(t, 0, 0, msg, sizeof(msg), &len));
	CHECK(!strcmp(msg, "out of range: ports.[id=9].mtu = 99999, allowed 64..9216, main.cfg line 1 column 21"), "message: [%s]", msg);
	OK(cfg$diag_message(t, 0, CFG$M_DIAG_NOPOS, msg, sizeof(msg), &len));
	CHECK(!strcmp(msg, "out of range: ports.[id=9].mtu = 99999, allowed 64..9216") && (len == strlen(msg)), "nopos: [%s]", msg);
	OK(cfg$diag_message(t, 0, CFG$M_DIAG_PREFIX | CFG$M_DIAG_NOPOS, msg, sizeof(msg), &len));
	CHECK(!strcmp(msg, "%CFG-E-RANGE, out of range: ports.[id=9].mtu = 99999, allowed 64..9216"), "prefix nopos: [%s]", msg);

	OK(cfg$diag_get(t, 1, &d));
	CHECK((d.sts == CFG$_BADKWD) && d.value && (d.valuelen == 7) && !memcmp(d.value, "\"three\"", 7), "kwd: value [%.*s]", (int) d.valuelen, d.value);
	OK(cfg$diag_get(t, 2, &d));
	CHECK((d.sts == CFG$_LENGTH) && d.path && (d.pathlen == 4) && !memcmp(d.path, "name", 4), "length: path");
	CHECK(cfg$diag_get(t, 3, &d) == CFG$_NOMORE, "validation: get 3 - NOMORE");
	same_as_puterrs(t, dir, "validation");
	cfg$free(t);

	/* 3. A missing setting: the path names it, the node is its group (here the root), no value */
	t = p("ports = ();\n");
	CHECK(cfg$validate(t, root_s, NULL, NULL) == CFG$_INVALID, "required: INVALID");
	OK(cfg$diag_get(t, 0, &d));
	{
	CFG$NODE	*r;

	cfg$root(t, &r);
	CHECK((d.sts == CFG$_REQUIRED) && d.path && (d.pathlen == 4) && !memcmp(d.path, "name", 4) && !d.value && (d.node == r),
		"required: path [%.*s], no value, the root", (int) d.pathlen, d.path);
	}
	same_as_puterrs(t, dir, "required");
	cfg$free(t);

	/* 4. A parse error: position, no path, no value */
	t = p("a = 1;\nb = ;\n");
	CHECK(t != NULL, "syntax: a tree");
	OK(cfg$diag_count(t, &cnt, &drop));
	CHECK(cnt == 1, "syntax: one");
	OK(cfg$diag_get(t, 0, &d));
	CHECK((d.sts == CFG$_SYNTAX) && !d.path && !d.value && !d.node && d.file && (d.line == 2) && (d.col == 5), "syntax: %u:%u", d.line, d.col);
	same_as_puterrs(t, dir, "syntax");
	cfg$free(t);

	/* 5. A file that cannot be opened: no position, errno, the name in the detail; a long name is marked, not cut silently */
	{
	char	name[1600];

	t = NULL;
	CHECK(!(1 & cfg$parse_file("/nonexistent/x.cfg", 0, &t)) && t, "openin: refused");
	OK(cfg$diag_get(t, 0, &d));
	CHECK((d.sts == CFG$_OPENIN) && !d.file && !d.line && (d.err == 2) && (d.textlen == 18) && !memcmp(d.text, "/nonexistent/x.cfg", 18),
		"openin: %08X err %d [%.*s]", d.sts, d.err, (int) d.textlen, d.text);
	OK(cfg$diag_message(t, 0, 0, msg, sizeof(msg), &len));
	CHECK(!strcmp(msg, "cannot open /nonexistent/x.cfg, errno=2"), "openin: [%s]", msg);
	same_as_puterrs(t, dir, "openin");
	cfg$free(t);

	memset(name, 'n', sizeof(name) - 1); name[0] = '/'; name[sizeof(name) - 1] = 0;
	t = NULL;
	cfg$parse_file(name, 0, &t);
	OK(cfg$diag_get(t, 0, &d));
	CHECK((d.textlen <= CFG$K_MAXDIAGTXT) && (d.more == sizeof(name) - 1 - (d.textlen - (uint32_t) strlen(strstr(d.text, "... ("))))
		&& strstr(d.text, " more octets)"), "long name: %u more %u [%.40s...]", d.textlen, d.more, d.text);
	same_as_puterrs(t, dir, "long name");
	cfg$free(t);
	}

	/* 6. A check routine: 600 octets (over the 160 of X.01-05) - whole */
	g_cklen = 600; g_ckclaim = 0;
	t = p("name = \"x\";\nv = 1;\n");
	CHECK(cfg$validate(t, root_s, NULL, NULL) == CFG$_INVALID, "check 600: INVALID");
	OK(cfg$diag_get(t, 0, &d));
	CHECK((d.sts == CFG$_CHECK) && (d.textlen == 1 + 2 + 600) && !d.more && !memcmp(d.text, "v: abc", 6), "check 600: %u more %u", d.textlen, d.more);
	same_as_puterrs(t, dir, "check 600");
	cfg$free(t);

	/* 7. A check routine: 1500 octets - over CFG$K_MAXDIAGTXT: cut where a character begins, marked, N exact */
	g_cklen = 1500;
	t = p("name = \"x\";\nv = 1;\n");
	CHECK(cfg$validate(t, root_s, NULL, NULL) == CFG$_INVALID, "check 1500: INVALID");
	OK(cfg$diag_get(t, 0, &d));
	{
	const char	*mk = strstr(d.text, "... (");
	uint32_t	kept = mk ? (uint32_t) (mk - d.text) : 0, n = 0;

	CHECK(mk && (d.textlen <= CFG$K_MAXDIAGTXT), "check 1500: marked, %u <= limit", d.textlen);
	CHECK(mk && (1 == sscanf(mk, "... (%u more octets)", &n)) && (n == d.more) && (d.more == 3 + 1500 - kept), "check 1500: N %u more %u kept %u",
		n, d.more, kept);
	CHECK(mk && ((mk[-1] & 0xC0) != 0xC0), "check 1500: not in the middle of a UTF-8 character");
	CHECK(mk && !strcmp(mk + strlen(mk) - 13, " more octets)"), "check 1500: the mark ends the text");
	}
	same_as_puterrs(t, dir, "check 1500");
	cfg$free(t);

	/* 8. A check routine whose text did not fit its buffer tells its whole length: counted */
	g_cklen = 5000; g_ckclaim = 5000;
	t = p("name = \"x\";\nv = 1;\n");
	CHECK(cfg$validate(t, root_s, NULL, NULL) == CFG$_INVALID, "check 5000: INVALID");
	OK(cfg$diag_get(t, 0, &d));
	{
	const char	*mk = strstr(d.text, "... (");
	uint32_t	kept = mk ? (uint32_t) (mk - d.text) : 0;

	CHECK(mk && (d.more == 3 + 5000 - kept), "check 5000: more %u kept %u", d.more, kept);
	}
	cfg$free(t);
	g_ckclaim = 0;

	/* 9. A soft value (CFG$M_FALLBACK) over the limit: the mark, then " - the default is taken" */
	for ( int i = 0; i < 79; i++ )
		{
		snprintf(g_kwtext[i], sizeof(g_kwtext[i]), "keyword-number-%02d", i);
		g_longkw[i].name = g_kwtext[i];
		g_longkw[i].value = i;
		}
	t = p("k = \"zulu\";\n");
	CHECK(cfg$validate(t, g_soft_s, NULL, NULL) == STS$K_SUCCESS, "soft long: SUCCESS");
	OK(cfg$diag_get(t, 0, &d));
	{
	static const char	sfx[] = " more octets) - the default is taken";

	CHECK(($SEV(d.sts) == STS$K_WARN) && (d.textlen <= CFG$K_MAXDIAGTXT) && d.more
		&& !memcmp(d.text + d.textlen - (sizeof(sfx) - 1), sfx, sizeof(sfx) - 1), "soft long: [%.*s]", (int) d.textlen, d.text);
	CHECK(d.value && (d.valuelen == 6) && !memcmp(d.value, "\"zulu\"", 6), "soft long: value");
	}
	same_as_puterrs(t, dir, "soft long");
	cfg$free(t);

	/* 10. A soft value with a check routine: the check is not called (the value is bad) */
	g_cklen = 10;
	t = p("name = \"x\";\ns = 5;\n");
	CHECK(cfg$validate(t, root_s, NULL, NULL) == STS$K_SUCCESS, "soft: SUCCESS");
	OK(cfg$diag_count(t, &cnt, &drop));
	CHECK(cnt == 1, "soft: one diagnostic (%u)", cnt);
	OK(cfg$diag_message(t, 0, CFG$M_DIAG_PREFIX | CFG$M_DIAG_NOPOS, msg, sizeof(msg), &len));
	CHECK(!strcmp(msg, "%CFG-W-RANGE, out of range: s = 5, allowed 0..1 - the default is taken"), "soft: [%s]", msg);
	same_as_puterrs(t, dir, "soft");
	cfg$free(t);

	/* 11. More than CFG$K_MAXERRS: the kept ones and the count of the dropped */
	{
	char	big[8192];
	int	o = 0;

	o += snprintf(big + o, sizeof(big) - o, "name = \"x\";\nports = (");
	for ( int i = 0; i < 40; i++ )
		o += snprintf(big + o, sizeof(big) - o, "%s{ id = %d; mtu = 1; }", i ? ", " : "", i + 1);
	o += snprintf(big + o, sizeof(big) - o, ");\n");

	t = p(big);
	CHECK(cfg$validate(t, root_s, NULL, &nerr) == CFG$_INVALID, "many: INVALID");
	OK(cfg$diag_count(t, &cnt, &drop));
	CHECK((cnt == CFG$K_MAXERRS) && (drop == 40 - CFG$K_MAXERRS) && (nerr == 40), "many: %u kept, %u dropped, nerr %u", cnt, drop, nerr);
	CHECK(cfg$diag_get(t, CFG$K_MAXERRS, &d) == CFG$_NOMORE, "many: get past the kept - NOMORE");
	OK(cfg$diag_get(t, CFG$K_MAXERRS - 1, &d));
	CHECK(d.path && (d.pathlen == 17) && !memcmp(d.path, "ports.[id=32].mtu", 17), "many: last kept [%.*s]", (int) d.pathlen, d.path);
	same_as_puterrs(t, dir, "many");
	cfg$free(t);
	}

	/* 12. A buffer of the caller too small: TRUNCATED (the low bit set), the mark, the zero, no overrun */
	g_cklen = 300;
	t = p("name = \"x\";\nv = 1;\n");
	cfg$validate(t, root_s, NULL, NULL);
	memset(small, 'X', sizeof(small));
	{
	unsigned	sts = cfg$diag_message(t, 0, 0, small, 60, &len);
	uint32_t	n = 0;
	const char	*mk = strstr(small, "... (");

	CHECK((sts == CFG$_TRUNCATED) && (sts & 1), "small: TRUNCATED %08X", sts);
	CHECK((len == strlen(small)) && (len <= 59) && (small[60] == 'X'), "small: %u, no overrun", len);
	CHECK(mk && (1 == sscanf(mk, "... (%u more octets)", &n)), "small: marked [%s]", small);
	OK(cfg$diag_message(t, 0, 0, msg, sizeof(msg), &cnt));
	CHECK(mk && (n == cnt - (uint32_t) (mk - small)) && !memcmp(small, msg, (size_t) (mk - small)), "small: N %u of %u", n, cnt);

	/* Under CFG$K_MINDIAGBUF: BADARG, an empty text, nothing written past the zero */
	for ( uint32_t bs = 1; bs < CFG$K_MINDIAGBUF; bs++ )
		{
		memset(small, 'X', sizeof(small));
		sts = cfg$diag_message(t, 0, 0, small, bs, &len);
		CHECK((sts == CFG$_BADARG) && !small[0] && (small[1] == 'X') && !len, "tiny %u: %08X [%s]", bs, sts, small);
		}

	/* From CFG$K_MINDIAGBUF on: some text and the mark, the buffer used up to its last octet but one
	** (the mark is reserved by its real length) */
	for ( uint32_t bs = CFG$K_MINDIAGBUF; bs <= sizeof(small); bs++ )
		{
		const char	*m2;
		uint32_t	n2 = 0;

		memset(small, 'X', sizeof(small));
		sts = cfg$diag_message(t, 0, 0, small, bs, &len);
		m2 = strstr(small, "... (");
		CHECK((sts == CFG$_TRUNCATED) && (len == strlen(small)) && (len >= bs - 2) && (len <= bs - 1) && m2 && (m2 - small >= 3)
			&& (1 == sscanf(m2, "... (%u more octets)", &n2)) && (n2 == cnt - (uint32_t) (m2 - small)) && !memcmp(small, msg, (size_t) (m2 - small))
			&& ((bs == sizeof(small)) || (small[bs] == 'X')), "buffer %u: %08X %u [%s]", bs, sts, len, small);
		}
	}
	cfg$free(t);

	/* 13. A long key of a list (1500 octets): the path is shortened in the middle - its end, the remark
	**     and the value stay, N is exact and counted in MORE */
	{
	static char	txt[4000];
	char		full[1700];
	int		o;
	static const CFG$SCHEMA	ks[] = { { .name = "id", .type = CFG$K_TYPE_STRING, .flags = CFG$M_KEY },
					 { .name = "mtu", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 64, .max = 9216 }, { .name = NULL } };
	static const CFG$SCHEMA	ke = { .type = CFG$K_TYPE_GROUP, .sub = ks };
	static const CFG$SCHEMA	kr[] = { { .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &ke }, { .name = NULL } };
	const char	*mk;
	uint32_t	n = 0, fl;

	o = snprintf(txt, sizeof(txt), "ports = ( { id = \"");
	memset(txt + o, 'k', 1500); o += 1500;
	o += snprintf(txt + o, sizeof(txt) - o, "\"; mtu = 99999; } );\n");
	fl = (uint32_t) snprintf(full, sizeof(full), "ports.[id=\"%.*s\"].mtu", 1500, txt + 18);

	t = p(txt);
	CHECK(cfg$validate(t, kr, NULL, NULL) == CFG$_INVALID, "long key: INVALID");
	OK(cfg$diag_get(t, 0, &d));
	mk = strstr(d.text, "... (");
	CHECK((d.sts == CFG$_RANGE) && mk && (1 == sscanf(mk, "... (%u more octets) ...", &n)), "long key: marked [%.80s]", d.text);
	CHECK(d.path && (d.pathlen <= 512) && (d.pathlen > 400) && !memcmp(d.path + d.pathlen - 6, "\"].mtu", 6), "long key: path %u, its end", d.pathlen);
	CHECK(mk && (d.more == n), "long key: MORE %u == N %u", d.more, n);
	{
	/* What is shown of the path + N == the path whole */
	const char	*me = strstr(mk ? mk : d.text, " more octets) ...");
	uint32_t	shown = me ? d.pathlen - (uint32_t) (me + 17 - mk) : 0;

	CHECK(me && (shown + n == fl) && !memcmp(d.path, full, (size_t) (mk - d.path))
		&& !memcmp(me + 17, full + fl - (d.pathlen - (uint32_t) (me + 17 - d.path)), d.pathlen - (size_t) (me + 17 - d.path)),
		"long key: shown %u + N %u != %u", shown, n, fl);
	}
	CHECK(d.value && (d.valuelen == 5) && !memcmp(d.value, "99999", 5), "long key: value [%.*s]", (int) d.valuelen, d.value);
	CHECK((d.textlen <= CFG$K_MAXDIAGTXT) && !strcmp(d.text + d.textlen - 30, ".mtu = 99999, allowed 64..9216") , "long key: the end [%s]",
		d.text + d.textlen - 30);
	same_as_puterrs(t, dir, "long key");
	cfg$free(t);
	}

	/* 14. A long file name and a long detail: CFG$PUTERRS keeps the position at the end of the line
	**     (the name shortened in the middle, marked), CFG$DIAG_MESSAGE gives the name whole */
	{
	static char	name[3001];
	char		**lines, tail[64];
	int		n;
	const char	*mk;
	uint32_t	nn = 0;

	memset(name, 'f', 3000); name[0] = '/'; name[3000] = 0;
	g_cklen = 1000;
	t = NULL;
	cfg$parse_buf("name = \"x\";\nv = 1;\n", 19, name, 0, &t);
	CHECK(cfg$validate(t, root_s, NULL, NULL) == CFG$_INVALID, "long name: INVALID");
	n = puterrs_lines(t, dir, &lines);
	snprintf(tail, sizeof(tail), " line 2 column 1");
	CHECK((n == 1) && (strlen(lines[0]) > 1000) && !strcmp(lines[0] + strlen(lines[0]) - strlen(tail), tail) && !strstr(lines[0], "[FAO"),
		"long name: the position stays [...%s]", n ? lines[0] + strlen(lines[0]) - 40 : "");
	mk = n ? strstr(lines[0], "fff... (") : NULL;
	CHECK(mk && (1 == sscanf(mk + 3, "... (%u more octets) ...", &nn)) && (nn > 2000), "long name: marked, %u", nn);
	{
	/* The name in the line: what is shown + N == 3000 */
	const char	*fb = strstr(lines[0], ", /fff");
	const char	*fe = strstr(lines[0], tail);
	const char	*me = mk ? strstr(mk, " more octets) ...") : NULL;

	CHECK(fb && fe && me && ((uint32_t) ((fe - fb - 2) - (me + 17 - (mk + 3))) + nn == 3000), "long name: shown + N == 3000");
	}
	OK(cfg$diag_message(t, 0, CFG$M_DIAG_PREFIX, msg, sizeof(msg), &len));
	CHECK(strstr(msg, name) && !strstr(msg, "more octets"), "long name: CFG$DIAG_MESSAGE gives the name whole");
	for ( int i = 0; i < n; i++ )
		free(lines[i]);
	free(lines);
	cfg$free(t);
	}

	/* 15. The words allowed of a KWD fill the text after the path (CFG$TEXT, 1024 octets): words of 2-octet
	**     letters, the first word longer by 0..11 octets - the cut where a character begins, plain and
	**     CFG$M_FALLBACK; the message at every buffer size: the original shown + N the same, valid UTF-8 */
	for ( int soft = 0; soft < 2; soft++ )
		for ( int shift = 0; shift < 12; shift++ )
			for ( int nk = 20; nk <= 120; nk += 25 )
				{
				static char	orig[20000];
				int		o, bad = 0;
				uint64_t	sum, s0, s1;
				uint32_t	shown, sh0, sh1;
				int		cnt, c0, c1;

				for ( int i = 0; i < nk; i++ )
					{
					int	l = 0;

					for ( int x = 0; !i && (x < shift); x++ )
						g_ukwn[i][l++] = 'x';

					for ( int j = 0; j < 6; j++, l += 2 )
						memcpy(g_ukwn[i] + l, "\xD0\x96", 2);

					g_ukwn[i][l] = 0;
					g_ukw[i].name = g_ukwn[i];
					}
				g_ukw[nk].name = NULL;

				o = snprintf(orig, sizeof(orig), "k = \"zz\", allowed:");
				for ( int i = 0; i < nk; i++ )
					o += snprintf(orig + o, sizeof(orig) - (size_t) o, "%s%s", i ? ", " : " ", g_ukwn[i]);
				if ( soft )
					o += snprintf(orig + o, sizeof(orig) - (size_t) o, " - the default is taken");

				t = p("k = \"zz\";\n");
				cfg$validate(t, soft ? g_ukss : g_uks, NULL, NULL);
				OK(cfg$diag_get(t, 0, &d));
				marks(d.text, d.textlen, &sum, &shown, &cnt);
				CHECK((shown + sum == (uint64_t) o) && (sum == d.more) && utf8ok(d.text, d.textlen) && (d.textlen <= CFG$K_MAXDIAGTXT),
					"kwd soft %d shift %d nk %d: shown %u + N %llu != %d, utf8 %d", soft, shift, nk, shown, (unsigned long long) sum, o,
					utf8ok(d.text, d.textlen));

				OK(cfg$diag_message(t, 0, CFG$M_DIAG_NOPOS, msg, sizeof(msg), &len));
				marks(msg, len, &s0, &sh0, &c0);

				for ( uint32_t bs = CFG$K_MINDIAGBUF; (bs < 1200) && !bad; bs++ )
					{
					static char	sm[1300];

					cfg$diag_message(t, 0, CFG$M_DIAG_NOPOS, sm, bs, &len);
					marks(sm, len, &s1, &sh1, &c1);

					if ( (sh1 + s1 != sh0 + s0) || (len >= bs) || !utf8ok(sm, len) )
						bad = 1;
					}

				CHECK(!bad, "kwd soft %d shift %d nk %d: a buffer size gives another count or bad UTF-8", soft, shift, nk);
				cfg$free(t);
				}

	/* 16. A value a little over CFG$K_MAXVALTXT is shown whole (the mark would not make it shorter); a
	**     longer one is shortened and the text is shorter than the value */
	{
	static const CFG$SCHEMA	vs[] = { { .name = "s", .type = CFG$K_TYPE_STRING, .flags = CFG$M_LENGTH, .min = 0, .max = 4 }, { .name = NULL } };

	for ( int vl = 44; vl <= 90; vl++ )
		{
		char		b[200];
		int		o = sprintf(b, "s = \"");
		uint64_t	sum;
		uint32_t	shown;
		int		cnt;

		for ( int i = 0; i < vl; i++ )
			b[o++] = 'v';
		sprintf(b + o, "\";\n");

		t = p(b);
		cfg$validate(t, vs, NULL, NULL);
		OK(cfg$diag_get(t, 0, &d));
		marks(d.value, d.valuelen, &sum, &shown, &cnt);
		CHECK(d.value && (d.valuelen <= (uint32_t) vl + 2) && (shown + sum == (uint64_t) vl + 2) && (sum == d.more)
			&& ((cnt == 0) == (d.valuelen == (uint32_t) vl + 2)), "value %d: shown %u of %d [%.*s]", vl, d.valuelen, vl + 2, (int) d.valuelen,
			d.value);
		cfg$free(t);
		}
	}

	/* 17. A long key of euro signs, shifted by 0..2 octets: the path cut in the middle where characters
	**     begin, its marks counted, the text and the path valid UTF-8 */
	for ( int shift = 0; shift < 3; shift++ )
		for ( int nch = 150; nch <= 500; nch += 13 )
			{
			static const CFG$SCHEMA	ks[] = { { .name = "id", .type = CFG$K_TYPE_STRING, .flags = CFG$M_KEY },
							 { .name = "mtu", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 64, .max = 9216 }, { .name = NULL } };
			static const CFG$SCHEMA	ke = { .type = CFG$K_TYPE_GROUP, .sub = ks };
			static const CFG$SCHEMA	kr[] = { { .name = "ports", .type = CFG$K_TYPE_LIST, .sub = &ke }, { .name = NULL } };
			static char	k[2000], txt[2200];
			int		kl = 0;
			uint64_t	sum;
			uint32_t	shown;
			int		cnt;

			for ( int x = 0; x < shift; x++ )
				k[kl++] = 'x';
			for ( int i = 0; i < nch; i++, kl += 3 )
				memcpy(k + kl, "\xE2\x82\xAC", 3);
			k[kl] = 0;
			sprintf(txt, "ports = ( { id = \"%s\"; mtu = 99999; } );\n", k);

			t = p(txt);
			cfg$validate(t, kr, NULL, NULL);
			OK(cfg$diag_get(t, 0, &d));
			marks(d.text, d.textlen, &sum, &shown, &cnt);
			CHECK(utf8ok(d.text, d.textlen) && d.path && utf8ok(d.path, d.pathlen) && (sum == d.more)
				&& (shown + sum == strlen("ports.[id=\"\"].mtu = 99999, allowed 64..9216") + (uint64_t) kl),
				"euro key shift %d n %d: shown %u + N %llu [%.*s]", shift, nch, shown, (unsigned long long) sum, (int) d.textlen, d.text);
			cfg$free(t);
			}

	printf("t_diag: %d check(s), %d failed\n", g_total, g_fail);
	return g_fail ? 1 : 0;
}
