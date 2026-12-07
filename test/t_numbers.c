/*
**  yaLIBCFG test: the forms of integers - octal with a leading 0 as libconfig reads it, the radix
**  of DCL (%X %D %B %O), the form kept when a value is set; '!' comments.
*/
#include "t_util.h"
#include "../src/cfg_int.h"

/* One setting "a = <txt>;": the status, the type, the value */
static void	num (const char *txt, unsigned wsts, uint32_t wtype, int64_t wval, int line)
{
	char		buf[128];
	CFG$TREE	*t;
	CFG$NODE	*r, *n;
	unsigned	sts;

	snprintf(buf, sizeof(buf), "a = %s;\n", txt);
	sts = cfg$parse_buf(buf, (uint32_t) strlen(buf), "<n>", 0, &t);
	g_total++;

	if ( sts != wsts )
		{
		g_fail++;
		fprintf(stderr, "FAIL line %d: %s: sts %08X want %08X\n", line, txt, sts, wsts);
		}
	else if ( 1 & sts )
		{
		cfg$root(t, &r);
		cfg$lookup(r, "a", &n);
		g_total++;

		if ( (n->type != wtype) || ((wtype != CFG$K_TYPE_FLOAT) && (n->v.i != wval)) || ((wtype == CFG$K_TYPE_FLOAT) && (n->v.f != (double) wval / 10)) )
			{
			g_fail++;
			fprintf(stderr, "FAIL line %d: %s: type %u value %lld\n", line, txt, n->type, (long long) n->v.i);
			}
		}

	cfg$free(t);
}

/* "a = <txt>;" set to a value: the text written */
static void	set (const char *txt, int wide, int64_t val, const char *want, int line)
{
	char		buf[128], *out;
	uint32_t	len;
	CFG$TREE	*t;
	CFG$NODE	*r;

	snprintf(buf, sizeof(buf), "a = %s;\n", txt);
	cfg$parse_buf(buf, (uint32_t) strlen(buf), "<s>", 0, &t);
	cfg$root(t, &r);

	if ( wide )
		cfg$set_int64(r, "a", val);
	else	cfg$set_int(r, "a", (int32_t) val);

	cfg$write_buf(t, 0, &out, &len);
	snprintf(buf, sizeof(buf), "a = %s;\n", want);
	g_total++;

	if ( strcmp(out, buf) )
		{
		g_fail++;
		fprintf(stderr, "FAIL line %d: %s set to %lld: got [%s] want [%s]\n", line, txt, (long long) val, out, buf);
		}

	free(out);
	cfg$free(t);

	/* And it reads back as the value set */
	cfg$parse_buf(buf, (uint32_t) strlen(buf), "<s>", 0, &t);
	{
		int64_t	v = 0;

		cfg$root(t, &r);
		g_total++;

		if ( !(1 & cfg$get_int64(r, "a", &v)) || (v != val) )
			{
			g_fail++;
			fprintf(stderr, "FAIL line %d: %s read back as %lld, want %lld\n", line, buf, (long long) v, (long long) val);
			}
	}
	cfg$free(t);
}

#define	NUM(t, s, ty, v)	num(t, s, ty, v, __LINE__)
#define	SET(t, w, v, r)		set(t, w, v, r, __LINE__)
#define	I32			CFG$K_TYPE_INT
#define	I64			CFG$K_TYPE_INT64
#define	FLT			CFG$K_TYPE_FLOAT

int	main (void)
{
	cfg$inimsg();

	/* A leading 0: octal, as libconfig 1.6 and later reads it */
	NUM("0027", CFG$_NORMAL, I32, 23);
	NUM("-027", CFG$_NORMAL, I32, -23);
	NUM("+027", CFG$_NORMAL, I32, 23);
	NUM("00", CFG$_NORMAL, I32, 0);
	NUM("0", CFG$_NORMAL, I32, 0);
	NUM("09", CFG$_BADNUM, 0, 0);
	NUM("0027L", CFG$_NORMAL, I64, 27);		/* libconfig: decimal with the L	*/
	NUM("08L", CFG$_NORMAL, I64, 8);
	NUM("037777777777", CFG$_NORMAL, I64, 4294967295LL);	/* past 32 bits: 64-bit, no sign bit	*/
	NUM("012.5", CFG$_NORMAL, FLT, 125);		/* a float stays decimal		*/
	NUM("01e1", CFG$_NORMAL, FLT, 100);

	/* The radix of DCL */
	NUM("%X1F", CFG$_NORMAL, I32, 31);
	NUM("%x1f", CFG$_NORMAL, I32, 31);
	NUM("%D27", CFG$_NORMAL, I32, 27);
	NUM("%d0027", CFG$_NORMAL, I32, 27);		/* %D: decimal, leading 0s or not	*/
	NUM("%B101", CFG$_NORMAL, I32, 5);
	NUM("%O27", CFG$_NORMAL, I32, 23);
	NUM("-%X10", CFG$_NORMAL, I32, -16);
	NUM("%XFFFFFFFF", CFG$_NORMAL, I32, -1);	/* as 0xFFFFFFFF			*/
	NUM("%X1FL", CFG$_NORMAL, I64, 31);
	NUM("%D5000000000", CFG$_NORMAL, I64, 5000000000LL);
	NUM("%Q1", CFG$_BADNUM, 0, 0);
	NUM("%X", CFG$_BADNUM, 0, 0);
	NUM("%D1.5", CFG$_BADNUM, 0, 0);
	NUM("%B102", CFG$_BADNUM, 0, 0);
	NUM("%O8", CFG$_BADNUM, 0, 0);
	NUM("%", CFG$_BADNUM, 0, 0);
	NUM("0x%X1F", CFG$_BADNUM, 0, 0);		/* one radix only			*/
	NUM("0b%D99", CFG$_BADNUM, 0, 0);

	/* A bad number is told whole */
	{
		const char	*txt = "c = 0x%X1F;\n";
		CFG$TREE	*t;

		cfg$parse_buf(txt, (uint32_t) strlen(txt), "<b>", 0, &t);
		CHECK((t->nerr == 1) && (t->err[0].len == 6) && !memcmp($CFG_ERRTEXT(&t->err[0]), "0x%X1F", 6), "the whole bad number: [%.*s]", (int) t->err[0].len, $CFG_ERRTEXT(&t->err[0]));
		cfg$free(t);
	}

	/* The other forms, as before */
	NUM("0x1F", CFG$_NORMAL, I32, 31);
	NUM("0b101", CFG$_NORMAL, I32, 5);
	NUM("0o27", CFG$_NORMAL, I32, 23);
	NUM("27", CFG$_NORMAL, I32, 27);

	/* A value set keeps the form of the text */
	SET("0027", 0, 8, "0010");			/* the width of the text is kept	*/
	SET("0027", 0, 0, "0000");
	SET("-027", 0, -8, "-010");
	SET("07", 0, 0, "00");				/* 0 in octal: "00", not "0" - decimal	*/
	SET("0027", 1, 5, "0005");			/* fits 32 bits: stays a 32-bit octal	*/
	SET("0027L", 1, 5, "5L");			/* 64-bit: the L, decimal as read	*/
	SET("037777777777", 1, 68719476735LL, "0777777777777");
	SET("%X1F", 0, 255, "%XFF");
	SET("%x1f", 0, 255, "%XFF");
	SET("%D27", 0, -3, "-%D03");
	SET("%B101", 0, 6, "%B110");
	SET("%O27", 0, 8, "%O10");
	SET("%X1F", 1, 4294967296LL, "%X100000000L");
	SET("0x1F", 0, 255, "0xFF");
	SET("27", 0, -4, "-4");

	/* The width of the digits is kept; a wider value takes the room it needs */
	SET("%X0001", 0, 2, "%X0002");
	SET("%X0001", 0, 0x12345, "%X12345");
	SET("0x00FF", 0, 1, "0x0001");
	SET("%B0001", 0, 4, "%B0100");
	SET("%D0129", 0, 7, "%D0007");
	SET("%D0129", 0, -7, "-%D0007");
	SET("%O0777", 0, 8, "%O0010");
	SET("00777", 0, 8, "00010");			/* the leading 0 is the prefix		*/
	SET("0b0000L", 1, 3, "0b0011L");
	SET("129", 0, 5, "5");				/* decimal: never a leading 0		*/

	/* '!' comments to the end of the line, as in DCL; not inside a string */
	{
		const char	*txt = "! the head\na = 1; ! after\nb = \"x!y\";\n!c = 3;\n";
		CFG$TREE	*t;
		CFG$NODE	*r;
		const char	*s;
		uint32_t	sl;
		char		*out;
		uint32_t	len;

		CHECK(cfg$parse_buf(txt, (uint32_t) strlen(txt), "<c>", 0, &t) == CFG$_NORMAL, "! comments");
		cfg$root(t, &r);
		CHECK((cfg$get_string(r, "b", &s, &sl) & 1) && (sl == 3) && !memcmp(s, "x!y", 3), "! inside a string");
		CHECK(!(cfg$lookup(r, "c", &r) & 1), "!c = 3 is a comment");
		cfg$root(t, &r);
		CHECK((cfg$lookup(r, "a", &r) & 1) && (cfg$delete(r) & 1), "delete a");
		CHECK((cfg$write_buf(t, 0, &out, &len) & 1) && !strcmp(out, "b = \"x!y\";\n!c = 3;\n"), "the comments of a go with it: [%s]", out);
		free(out);
		cfg$free(t);
	}

	/* Wide integers (the fifth critic): 79..255 digits with leading zeros in every form are written back
	** byte for byte, through the writer, the canonical text, a node text, a validation and a key of a path;
	** 256 digits are BADNUM "- an integer of 256 digits, at most 255" (no stack overflow: ASan) */
	{
		static const struct { const char *pfx; const char *sfx; } fm[] = {
			{ "%B", "" }, { "%O", "" }, { "%X", "" }, { "%D", "" }, { "0b", "" }, { "0o", "" }, { "0x", "" }, { "0", "" },
			{ "%B", "L" }, { "0b", "L" }, { "0x", "L" }, { "%X", "L" }, { "%O", "L" }, { "0o", "L" } };
		static const int	wd[] = { 79, 80, 90, 255, 256 };
		static const CFG$SCHEMA	rs[] = { { .name = "a", .type = CFG$K_TYPE_INT64, .flags = CFG$M_RANGE, .min = 5, .max = 6 }, { .name = NULL } };
		static const CFG$SCHEMA	ks[] = { { .name = "id", .type = CFG$K_TYPE_INT64, .flags = CFG$M_KEY },
						 { .name = "m", .type = CFG$K_TYPE_INT, .flags = CFG$M_RANGE, .min = 0, .max = 1 }, { .name = NULL } };
		static const CFG$SCHEMA	ke = { .type = CFG$K_TYPE_GROUP, .sub = ks };
		static const CFG$SCHEMA	kr[] = { { .name = "l", .type = CFG$K_TYPE_LIST, .sub = &ke }, { .name = NULL } };

		for ( size_t f = 0; f < sizeof(fm) / sizeof(fm[0]); f++ )
			for ( size_t w = 0; w < sizeof(wd) / sizeof(wd[0]); w++ )
				{
				char		num[300], txt[400], key[400], *out = NULL;
				int		o = 0, width = wd[w];
				uint32_t	len;
				unsigned	sts;
				CFG$TREE	*t = NULL;
				CFG$NODE	*r, *n;

				o = snprintf(num, sizeof(num), "%s", fm[f].pfx);
				for ( int i = 0; i < width - 1; i++ )
					num[o++] = '0';
				num[o++] = '1';
				o += snprintf(num + o, sizeof(num) - (size_t) o, "%s", fm[f].sfx);
				snprintf(txt, sizeof(txt), "a = %s;\n", num);

				sts = cfg$parse_buf(txt, (uint32_t) strlen(txt), "<w>", 0, &t);

				/* The leading 0 of an octal with a leading 0 is its prefix, as 0x is: WIDTH digits after it */
				if ( width > 255 )
					{
					char	want[64];

					snprintf(want, sizeof(want), " - an integer of %d digits, at most 255", width);
					CHECK((sts == CFG$_BADNUM) && (t->nerr == 1) && strstr($CFG_ERRTEXT(&t->err[0]), want)
						&& (t->err[0].line == 1) && (t->err[0].col == 5), "%s%d%s: BADNUM %08X [%s]", fm[f].pfx, width, fm[f].sfx, sts,
						t->nerr ? $CFG_ERRTEXT(&t->err[0]) : "");
					cfg$free(t);
					continue;
					}

				CHECK(sts == CFG$_NORMAL, "%s%d%s: parse %08X", fm[f].pfx, width, fm[f].sfx, sts);

				if ( !(sts & 1) )
					{
					cfg$free(t);
					continue;
					}

				cfg$root(t, &r);
				CHECK((cfg$write_buf(t, 0, &out, &len) & 1) && (len == strlen(txt)) && !memcmp(out, txt, len), "%s%d%s: written back",
					fm[f].pfx, width, fm[f].sfx);
				free(out);

				/* Set to another value: the width stays (the padding up to 255) */
				CHECK(cfg$set_int64(r, "a", 3) & 1, "set");
				{
				CFG$TREE	*t2 = NULL;
				CFG$NODE	*r2;
				int64_t		v = 0;

				CHECK((cfg$write_buf(t, 0, &out, &len) & 1) && (len == strlen(txt)) && (cfg$parse_buf(out, len, "<2>", 0, &t2) == CFG$_NORMAL)
					&& (cfg$root(t2, &r2) & 1) && (cfg$get_int64(r2, "a", &v) & 1) && (v == 3),
					"%s%d%s: set keeps the width, reads back 3 [%.*s]", fm[f].pfx, width, fm[f].sfx, (int) len, out);
				free(out);
				cfg$free(t2);
				}

				CHECK((cfg$write_canonical(t, &out, &len) & 1) && strstr(out, fm[f].pfx), "canonical");
				free(out);
				CHECK((cfg$lookup(r, "a", &n) & 1) && (cfg$node_text(n, CFG$M_TEXT_FLAT, &out, &len) & 1) && (len == strlen(num)),
					"%s%d%s: node text %u", fm[f].pfx, width, fm[f].sfx, len);
				free(out);
				CHECK(cfg$validate(t, rs, NULL, NULL) == CFG$_INVALID, "validate");
				cfg$free(t);

				/* A key of a list: the path has the number as written */
				snprintf(key, sizeof(key), "l = ( { id = %s; m = 9; } );\n", num);
				t = NULL;
				CHECK(cfg$parse_buf(key, (uint32_t) strlen(key), "<k>", 0, &t) == CFG$_NORMAL, "key parse");
				CHECK((cfg$validate(t, kr, NULL, NULL) == CFG$_INVALID) && t->nerr && strstr($CFG_ERRTEXT(&t->err[0]), num), "%s%d%s: key path [%.60s]",
					fm[f].pfx, width, fm[f].sfx, t->nerr ? $CFG_ERRTEXT(&t->err[0]) : "");
				cfg$free(t);
				}

		/* A schema with a float bound that is not finite is the programmer's error */
		{
			CFG$SCHEMA	fs[] = { { .name = "f", .type = CFG$K_TYPE_FLOAT, .flags = CFG$M_RANGE, .fmin = 0.0, .fmax = 1.0 }, { .name = NULL } };
			const double	bad[] = { 1.0 / 0.0, -1.0 / 0.0, 0.0 / 0.0 };
			CFG$TREE	*t = NULL;

			cfg$parse_buf("f = 2.0;\n", 9, "<f>", 0, &t);

			for ( int i = 0; i < 3; i++ )
				for ( int b = 0; b < 2; b++ )
					{
					fs[0].fmin = b ? 0.0 : bad[i];
					fs[0].fmax = b ? bad[i] : 1.0;
					CHECK(cfg$validate(t, fs, NULL, NULL) == CFG$_BADSCHEMA, "a bound %g (%s): BADSCHEMA", bad[i], b ? "max" : "min");
					}

			fs[0].fmin = 0.0; fs[0].fmax = 1.0;
			CHECK(cfg$validate(t, fs, NULL, NULL) == CFG$_INVALID, "finite bounds: INVALID");
			cfg$free(t);
		}
	}

	return t_report("t_numbers");
}
