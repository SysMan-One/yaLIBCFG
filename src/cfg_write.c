#define	__MODULE__	"CFG_WRITE"
#define	__IDENT__	"X.01-06"
#define	__REV__		"1.6.0"
#define	__FAC__		"CFG"

/*
**++
**
**  FACILITY:	yaLIBCFG - configuration trees in the libconfig syntax
**
**  MODULE:	cfg_write.c
**
**  ABSTRACT:	The lossless writer: a tree back into the text of its source files.
**
**  DESCRIPTION: The text of a source is rebuilt from the text of the file itself:
**
**		  - a node nothing has touched is copied as it stood, comments and all;
**		  - a changed scalar gets a new text of the value, its name, '=', terminator and
**		    comments stay;
**		  - a group with changes below is walked: the text between its children is
**		    copied, every child is written by these same rules;
**		  - a removed node leaves out its text with the comment lines above it;
**		  - a new node is made in the canonical form, with the indentation of its
**		    siblings, after the last of them;
**		  - in a list or an array the commas are fixed up - an element followed by a
**		    live one gets a ',', the last one loses the ',' it had for a removed one;
**		  - a list or an array on one line that lost or gained elements is rebuilt on
**		    one line (the elements nothing touched keep their text).
**
**		So a tree written without changes is its file byte for byte.
**
**		The settings an @include brought live in the group of the directive with the
**		number of their own source; writing a source takes only its own nodes.
**
**  AUTHOR:	StarLet Squad and Ruslan R. Laishev (AKA: BadAss SysMan)
**
**  CREATION DATE:  22-NOV-2026
**
**  MODIFICATION HISTORY:
**
**	X.01-01		22-NOV-2026	RRL
**		First edition.
**
**	X.01-02		22-NOV-2026	RRL
**		JUNK written raw; new settings go before an open JUNK; a source no node refers to is written as read.
**
**	X.01-03		22-NOV-2026	RRL
**		The new forms of integers written back.
**
**	X.01-03ECO01	22-NOV-2026	RRL
**		An integer set keeps the width of its digits.
**
**	X.01-06		07-DEC-2026	RRL
**		CFG$WRITE compares the text of the tree with what the file holds - the text it wrote
**		last (length and SHA-1), not the text read: a change written and then undone in the
**		same tree (a node added and deleted, a value set back) reaches the file (TheWorks
**		49-131); CFG$WRITE_FILE tells a changed included file the same way.
**		After the critic: CFG$WRITE_FILE into the file of a source of the tree (its main file by its
**		own name or a link) remembers the text written there too (S_WROTE).  CFG$$ESCAPE_CHAR -
**		the escape of one octet of a string, for a key of a path made without the heap.
**		CFG$$INT_TEXT, CFG$$FLOAT_TEXT - the text of an integer, of a double on the stack (were
**		S_GEN_INT, S_GEN_FLOAT); CFG$$TEXT_DOUBLE (no caller left) is gone.  CFG$K_INTTXT is
**		264 octets - 255 digits of NDIG and a prefix, a sign, the L - and the padding of the
**		width stops at the beginning of the buffer: an integer of 79 digits and more (leading
**		zeros) padded over its beginning (a stack overflow since X.01-03ECO01; the lexer now
**		refuses an integer over 255 digits).
**
**--
*/

#define	_GNU_SOURCE
#include	<stdlib.h>
#include	<math.h>
#include	<string.h>
#include	<errno.h>
#include	<fcntl.h>
#include	<unistd.h>
#include	<locale.h>
#include	<limits.h>
#include	<sys/stat.h>

#include	"cfg_int.h"

#define	CFG$K_MAXINDENT		256		/* longest indentation that is made		*/

typedef	struct cfg_out_t {
	char		*p;
	uint32_t	len,
			max;
	unsigned	sts;				/* CFG$_NOMEM once a growth failed		*/
	CFG$TREE	*tree;
	char		unit[16];			/* one step of indentation of the source	*/
	int		flat;				/* everything on one line (CFG$$TEXT_FLAT)	*/
	const	char	*nl;				/* line end of the source: "\n" or "\r\n"	*/
} CFG$OUT;

#define	$ISLIVE(n)	( !((n)->flags & CFG$M_DELETED) )
#define	$ISSCALAR(t)	( ((t) >= CFG$K_TYPE_INT) && ((t) <= CFG$K_TYPE_STRING) )
#define	$ISSEQ(t)	( ((t) == CFG$K_TYPE_LIST) || ((t) == CFG$K_TYPE_ARRAY) )

static void	s_gen_value	(CFG$OUT *a_o, CFG$NODE *a_n, const char *a_indent);
static void	s_children	(CFG$OUT *a_o, CFG$NODE *a_cont, uint32_t a_srcno, uint32_t a_cur, uint32_t a_end);



/*
**  DESCRIPTION: Append octets to the output; a failure is remembered in STS.
*/
static void	s_put	(
		CFG$OUT		*a_o,
	const	char		*a_ptr,
		uint32_t	a_len
			)
{
char	*l_new;

	if ( !(1 & a_o->sts) || !a_len )
		return;

	if ( a_o->len + a_len + 1 > a_o->max )
		{
		uint32_t	l_max = a_o->max ? a_o->max : 4096;

		while ( l_max < a_o->len + a_len + 1 )
			l_max *= 2;

		if ( !(l_new = realloc(a_o->p, l_max)) )
			{
			a_o->sts = CFG$_NOMEM;
			return;
			}

		a_o->p = l_new;
		a_o->max = l_max;
		}

	memcpy(a_o->p + a_o->len, a_ptr, a_len);
	a_o->len += a_len;
	a_o->p[a_o->len] = '\0';
}

static void	s_puts	(
		CFG$OUT		*a_o,
	const	char		*a_str
			)
{
	s_put(a_o, a_str, (uint32_t) strlen(a_str));
}

static char	s_lastc	(
		CFG$OUT		*a_o
			)
{
	return	a_o->len ? a_o->p[a_o->len - 1] : '\n';
}



/*
**  DESCRIPTION: One octet of a string as it is written between quotes: itself, or its escape.
**
**  INPUTS:
**	a_c:	the octet
**
**  OUTPUTS:
**	a_out:	the text, 4 octets of room
**
**  RETURNS:
**	its length, 1..4
*/
uint32_t	cfg$$escape_char	(
		unsigned char	a_c,
		char		*a_out
			)
{
static	const char	s_hex[] = "0123456789ABCDEF";

	switch ( a_c )
		{
		case '"':	a_out[0] = '\\';	a_out[1] = '"';		return	2;
		case '\\':	a_out[0] = '\\';	a_out[1] = '\\';	return	2;
		case '\n':	a_out[0] = '\\';	a_out[1] = 'n';		return	2;
		case '\r':	a_out[0] = '\\';	a_out[1] = 'r';		return	2;
		case '\t':	a_out[0] = '\\';	a_out[1] = 't';		return	2;
		case '\f':	a_out[0] = '\\';	a_out[1] = 'f';		return	2;
		}

	if ( (a_c < ' ') || (a_c == 0x7F) )
		{
		a_out[0] = '\\';
		a_out[1] = 'x';
		a_out[2] = s_hex[a_c >> 4];
		a_out[3] = s_hex[a_c & 0xF];
		return	4;
		}

	a_out[0] = (char) a_c;
	return	1;
}



/*
**  DESCRIPTION: The text of a string value: quoted, escaped.
**
**  OUTPUTS:
**	a_out,a_outlen:	the text, malloc()-ed, zero-terminated - free() it
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_NOMEM
*/
unsigned	cfg$$format_string	(
	const	char		*a_str,
		uint32_t	a_len,
		char		**a_out,
		uint32_t	*a_outlen
			)
{
char		*l_out;
uint32_t	l_o = 0;

	if ( !(l_out = malloc((size_t) a_len * 4 + 3)) )
		return	CFG$_NOMEM;

	l_out[l_o++] = '"';

	for ( uint32_t i = 0; i < a_len; i++ )
		l_o += cfg$$escape_char((unsigned char) a_str[i], l_out + l_o);

	l_out[l_o++] = '"';
	l_out[l_o] = '\0';

	*a_out = l_out;
	*a_outlen = l_o;

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: The text of an integer in the form it was written in, made on the stack - the writer
**		and a key of a path made without the heap (CFG_SCHEMA.C) give the same text.
**
**  INPUTS:
**	a_n:	the node, CFG$K_TYPE_INT or _INT64
**
**  OUTPUTS:
**	a_out:	the text, CFG$K_INTTXT octets of room, not zero-terminated
**
**  RETURNS:
**	its length
*/
uint32_t	cfg$$int_text	(
		CFG$NODE	*a_n,
		char		*a_out
			)
{
/* By CFG$K_FMT_*: the base and the prefix of the digits */
static const uint8_t	s_base[] = { 10, 16, 2, 8, 8, 16, 10, 2, 8 };
static const char	*s_pfx[] = { "", "0x", "0b", "0o", "0", "%X", "%D", "%B", "%O" };

char		l_tmp[CFG$K_INTTXT], *l_p = l_tmp + sizeof(l_tmp);
int		l_wide = (a_n->type == CFG$K_TYPE_INT64), l_signed;
uint32_t	l_fmt = (a_n->fmt < sizeof(s_base)) ? a_n->fmt : CFG$K_FMT_DEC;
unsigned	l_base = s_base[l_fmt];
uint64_t	l_u = l_wide ? (uint64_t) a_n->v.i : (uint64_t) (uint32_t) (int32_t) a_n->v.i;
size_t		l_plen;

	/* 64 bits in octal with a leading 0 only past 32: a smaller one would be read back as 32-bit */
	if ( l_wide && (l_fmt == CFG$K_FMT_OCTZ) && (a_n->v.i >= INT32_MIN) && (a_n->v.i <= INT32_MAX) )
		l_base = s_base[l_fmt = CFG$K_FMT_DEC];

	l_plen = strlen(s_pfx[l_fmt]);

	/*
	** Built from the right: suffix, digits, prefix, sign.  Decimal - %D too - and octal with a
	** leading 0 have a sign (the latter is read as a signed 64-bit number); the others show the
	** bits.  An octal 0027 that became 64-bit stays octal: the L would make it decimal.
	*/
	l_signed = (l_base == 10) || (l_fmt == CFG$K_FMT_OCTZ);

	if ( l_signed )
		l_u = (a_n->v.i < 0) ? 0 - (uint64_t) a_n->v.i : (uint64_t) a_n->v.i;

	if ( l_wide && (l_fmt != CFG$K_FMT_OCTZ) )
		*--l_p = 'L';

	do	{
		*--l_p = "0123456789ABCDEF"[l_u % l_base];
		l_u /= l_base;
		} while ( l_u );

	/*
	** The width as written: %X0001 set to 2 is %X0002.  Not in plain decimal - a leading 0 there
	** would make it octal.
	*/
	if ( l_fmt != CFG$K_FMT_DEC )
		while ( (((uint32_t) (l_tmp + sizeof(l_tmp) - l_p) - (uint32_t) (l_wide && (l_fmt != CFG$K_FMT_OCTZ))) < a_n->ndig)
			&& (l_p > l_tmp + 3) )				/* room for the prefix and the sign stays	*/
			*--l_p = '0';

	/* 0 in octal with a leading 0: "00", not "0" - that is decimal */
	l_p -= l_plen;
	memcpy(l_p, s_pfx[l_fmt], l_plen);

	if ( l_signed && (a_n->v.i < 0) )
		*--l_p = '-';

	memcpy(a_out, l_p, (size_t) (l_tmp + sizeof(l_tmp) - l_p));

	return	(uint32_t) (l_tmp + sizeof(l_tmp) - l_p);
}

/*
**  DESCRIPTION: The text of an integer into the output (CFG$$INT_TEXT).
*/
static void	s_gen_int	(
		CFG$OUT		*a_o,
		CFG$NODE	*a_n
			)
{
char	l_txt[CFG$K_INTTXT];

	s_put(a_o, l_txt, cfg$$int_text(a_n, l_txt));
}



/*
**  DESCRIPTION: The exact decimal digits of a positive finite double.
**
**		A double is M * 2^E with an integer M of 53 bits.  For E >= 0 the value is the
**		integer M * 2^E; for E < 0 it is M * 5^-E * 10^E - the integer M * 5^-E with the
**		decimal point moved.  The integer is built in limbs of base 10^9, so its decimal
**		digits fall out directly.  At most 1126 halvings: some 800 digits, 90 limbs.
**
**  OUTPUTS:
**	a_dig:		the digits, no leading zeros, not terminated; room for CFG$K_MAXDIG
**	a_ndig:		how many
**	a_dec:		position of the decimal point: value = 0.DIGITS * 10^A_DEC
*/
#define	CFG$K_LIMBS		100
#define	CFG$K_MAXDIG		(CFG$K_LIMBS * 9)
#define	CFG$K_BASE		1000000000U

static void	s_exact	(
		double		a_val,
		char		*a_dig,
		int		*a_ndig,
		int		*a_dec
			)
{
uint32_t	l_limb[CFG$K_LIMBS];			/* little-endian, base 10^9			*/
int		l_n = 0, l_ex, l_e, l_o = 0;
uint64_t	l_m, l_carry;
double		l_f = frexp(a_val, &l_ex);

	l_m = (uint64_t) ldexp(l_f, 53);
	l_e = l_ex - 53;

	while ( l_m && !(l_m & 1) )			/* fewer factors to multiply by			*/
		{
		l_m >>= 1;
		l_e++;
		}

	l_limb[l_n++] = (uint32_t) (l_m % CFG$K_BASE);

	if ( (l_m /= CFG$K_BASE) )
		l_limb[l_n++] = (uint32_t) (l_m % CFG$K_BASE);

	if ( (l_m /= CFG$K_BASE) )
		l_limb[l_n++] = (uint32_t) l_m;

	/* Multiply by 2^E or 5^-E, in steps that keep a product of a limb within 64 bits */
	for ( int l_left = (l_e >= 0) ? l_e : -l_e; l_left > 0; )
		{
		int		l_step = (l_e >= 0) ? ((l_left > 29) ? 29 : l_left) : ((l_left > 13) ? 13 : l_left);
		uint64_t	l_mul = 1;

		for ( int i = 0; i < l_step; i++ )
			l_mul *= (l_e >= 0) ? 2 : 5;

		l_carry = 0;

		for ( int i = 0; i < l_n; i++ )
			{
			uint64_t	l_p = (uint64_t) l_limb[i] * l_mul + l_carry;

			l_limb[i] = (uint32_t) (l_p % CFG$K_BASE);
			l_carry = l_p / CFG$K_BASE;
			}

		while ( l_carry && (l_n < CFG$K_LIMBS) )
			{
			l_limb[l_n++] = (uint32_t) (l_carry % CFG$K_BASE);
			l_carry /= CFG$K_BASE;
			}

		l_left -= l_step;
		}

	/* The digits, the most significant limb without its leading zeros */
	for ( int i = l_n - 1; i >= 0; i-- )
		{
		char	l_nine[9];
		int	l_k = 9;

		for ( uint32_t l_v = l_limb[i]; l_k; l_v /= 10 )
			l_nine[--l_k] = (char) ('0' + l_v % 10);

		for ( l_k = 0; (i == l_n - 1) && (l_k < 8) && (l_nine[l_k] == '0'); l_k++ )
			;

		memcpy(a_dig + l_o, l_nine + l_k, (size_t) (9 - l_k));
		l_o += 9 - l_k;
		}

	*a_ndig = l_o;
	*a_dec = l_o + ((l_e < 0) ? l_e : 0);
}



/*
**  DESCRIPTION: Round exact digits to A_PREC significant ones, half to even.
**
**  INPUTS:
**	a_dig,a_ndig,a_dec:	the exact digits (S_EXACT)
**	a_prec:			significant digits wanted
**
**  OUTPUTS:
**	a_out:			A_PREC digits (or fewer when the exact ones are fewer)
**	a_nout,a_odec:		their count and the position of the decimal point
*/
static void	s_round	(
	const	char		*a_dig,
		int		a_ndig,
		int		a_dec,
		int		a_prec,
		char		*a_out,
		int		*a_nout,
		int		*a_odec
			)
{
int	l_up = 0, i;

	*a_odec = a_dec;

	if ( a_ndig <= a_prec )
		{
		memcpy(a_out, a_dig, (size_t) a_ndig);
		*a_nout = a_ndig;
		return;
		}

	memcpy(a_out, a_dig, (size_t) a_prec);
	*a_nout = a_prec;

	if ( a_dig[a_prec] > '5' )
		l_up = 1;
	else if ( a_dig[a_prec] == '5' )
		{
		for ( i = a_prec + 1; (i < a_ndig) && (a_dig[i] == '0'); i++ )
			;

		l_up = (i < a_ndig) || ((a_dig[a_prec - 1] - '0') & 1);
		}

	if ( !l_up )
		return;

	for ( i = a_prec - 1; i >= 0; i-- )
		{
		if ( a_out[i] != '9' )
			{
			a_out[i]++;
			return;
			}

		a_out[i] = '0';
		}

	/* 999 -> 1000: one digit more in front */
	a_out[0] = '1';
	(*a_odec)++;
}



/*
**  DESCRIPTION: The text of a floating number: the fewest significant digits that read back as
**		the same double, always with a '.' or an exponent.  No format strings, no locale:
**		the digits are those of the exact value (S_EXACT) rounded (S_ROUND); positional
**		notation for exponents -5..15, else d.ddde+XX - the look of %g that libconfig
**		writes.  Made on the stack, no heap.
**
**  OUTPUTS:
**	a_out:	the text, CFG$K_FLTTXT octets of room, not zero-terminated
**
**  RETURNS:
**	its length
*/
uint32_t	cfg$$float_text	(
		double		a_val,
		char		*a_out
			)
{
char		l_exact[CFG$K_MAXDIG], l_dig[24], l_tmp[CFG$K_FLTTXT], l_exp[8];
int		l_nex = 0, l_dex = 0, l_dec = 0, l_nd = 0, l_x, l_o = 0, l_e = 0, l_neg = signbit(a_val) ? 1 : 0;
locale_t	l_cloc = (locale_t) cfg$$cloc();
double		l_abs = fabs(a_val);

	if ( a_val == 0.0 )
		{
		memcpy(a_out, l_neg ? "-0.0" : "0.0", 4 - (uint32_t) !l_neg);
		return	4 - (uint32_t) !l_neg;
		}

	s_exact(l_abs, l_exact, &l_nex, &l_dex);

	for ( int l_prec = 1; l_prec <= 17; l_prec++ )
		{
		s_round(l_exact, l_nex, l_dex, l_prec, l_dig, &l_nd, &l_dec);

		/* 0.DIGITSe<dec> - what STRTOD_L() makes of it */
		l_o = 0;
		l_tmp[l_o++] = '0';
		l_tmp[l_o++] = '.';
		memcpy(l_tmp + l_o, l_dig, (size_t) l_nd);
		l_o += l_nd;
		l_tmp[l_o++] = 'e';

		if ( (l_x = l_dec) < 0 )
			{
			l_tmp[l_o++] = '-';
			l_x = -l_x;
			}

		for ( l_e = 0; l_x || !l_e; l_x /= 10 )
			l_exp[l_e++] = (char) ('0' + l_x % 10);

		while ( l_e )
			l_tmp[l_o++] = l_exp[--l_e];

		l_tmp[l_o] = '\0';

		if ( strtod_l(l_tmp, NULL, l_cloc) == l_abs )
			break;
		}

	while ( (l_nd > 1) && (l_dig[l_nd - 1] == '0') )
		l_nd--;

	l_o = 0;

	if ( l_neg )
		l_tmp[l_o++] = '-';

	l_x = l_dec - 1;				/* the exponent of d.ddd			*/

	if ( (l_x >= -5) && (l_x < 16) )
		{
		if ( l_dec <= 0 )
			{
			l_tmp[l_o++] = '0';
			l_tmp[l_o++] = '.';

			for ( int i = 0; i < -l_dec; i++ )
				l_tmp[l_o++] = '0';

			memcpy(l_tmp + l_o, l_dig, (size_t) l_nd);
			l_o += l_nd;
			}
		else if ( l_dec >= l_nd )
			{
			memcpy(l_tmp + l_o, l_dig, (size_t) l_nd);
			l_o += l_nd;

			for ( int i = l_nd; i < l_dec; i++ )
				l_tmp[l_o++] = '0';

			l_tmp[l_o++] = '.';
			l_tmp[l_o++] = '0';
			}
		else	{
			memcpy(l_tmp + l_o, l_dig, (size_t) l_dec);
			l_o += l_dec;
			l_tmp[l_o++] = '.';
			memcpy(l_tmp + l_o, l_dig + l_dec, (size_t) (l_nd - l_dec));
			l_o += l_nd - l_dec;
			}
		}
	else	{
		l_tmp[l_o++] = l_dig[0];

		if ( l_nd > 1 )
			{
			l_tmp[l_o++] = '.';
			memcpy(l_tmp + l_o, l_dig + 1, (size_t) (l_nd - 1));
			l_o += l_nd - 1;
			}

		l_tmp[l_o++] = 'e';
		l_tmp[l_o++] = (l_x < 0) ? '-' : '+';
		l_x = (l_x < 0) ? -l_x : l_x;

		for ( l_e = 0; l_x || (l_e < 2); l_x /= 10 )
			l_exp[l_e++] = (char) ('0' + l_x % 10);

		while ( l_e )
			l_tmp[l_o++] = l_exp[--l_e];
		}

	memcpy(a_out, l_tmp, (size_t) l_o);

	return	(uint32_t) l_o;
}

/*
**  DESCRIPTION: The text of a floating number into the output (CFG$$FLOAT_TEXT).
*/
static void	s_gen_float	(
		CFG$OUT		*a_o,
		double		a_val
			)
{
char	l_txt[CFG$K_FLTTXT];

	s_put(a_o, l_txt, cfg$$float_text(a_val, l_txt));
}



/*
**  DESCRIPTION: The text of a scalar value.
*/
static void	s_gen_scalar	(
		CFG$OUT		*a_o,
		CFG$NODE	*a_n
			)
{
char		*l_str;
uint32_t	l_len;

	switch ( a_n->type )
		{
		case CFG$K_TYPE_INT:
		case CFG$K_TYPE_INT64:
			s_gen_int(a_o, a_n);
			break;

		case CFG$K_TYPE_FLOAT:
			s_gen_float(a_o, a_n->v.f);
			break;

		case CFG$K_TYPE_BOOL:
			s_puts(a_o, a_n->v.b ? "true" : "false");
			break;

		case CFG$K_TYPE_STRING:
			if ( !(1 & cfg$$format_string(a_n->v.s.ptr, a_n->v.s.len, &l_str, &l_len)) )
				{
				a_o->sts = CFG$_NOMEM;
				break;
				}

			s_put(a_o, l_str, l_len);
			free(l_str);
			break;
		}
}



/*
**  DESCRIPTION: Indentation one step deeper than A_INDENT, into A_OUT.
*/
static void	s_deeper	(
		CFG$OUT		*a_o,
	const	char		*a_indent,
		char		*a_out
			)
{
size_t	l_len = strlen(a_indent), l_ulen = strlen(a_o->unit);

	if ( l_len + l_ulen >= CFG$K_MAXINDENT )
		l_ulen = 0;

	memcpy(a_out, a_indent, l_len);
	memcpy(a_out + l_len, a_o->unit, l_ulen);
	a_out[l_len + l_ulen] = '\0';
}



/*
**  DESCRIPTION: The canonical text of a node made by the program: "name = value;" for a setting,
**		the value for an element.
*/
static void	s_gen_node	(
		CFG$OUT		*a_o,
		CFG$NODE	*a_n,
	const	char		*a_indent
			)
{
	if ( a_n->name )
		{
		s_put(a_o, a_n->name, a_n->namelen);
		s_puts(a_o, " = ");
		}

	s_gen_value(a_o, a_n, a_indent);

	if ( a_n->name )
		s_puts(a_o, ";");
}



/*
**  DESCRIPTION: The canonical text of a value made by the program.
*/
static void	s_gen_value	(
		CFG$OUT		*a_o,
		CFG$NODE	*a_n,
	const	char		*a_indent
			)
{
char		l_in[CFG$K_MAXINDENT];
CFG$NODE	*l_c;
int		l_flat, l_first = 1;

	if ( $ISSCALAR(a_n->type) )
		{
		s_gen_scalar(a_o, a_n);
		return;
		}

	s_deeper(a_o, a_indent, l_in);

	if ( a_n->type == CFG$K_TYPE_GROUP )
		{
		if ( !a_n->count )
			{
			s_puts(a_o, "{ }");
			return;
			}

		if ( a_o->flat )
			{
			s_puts(a_o, "{");

			for ( l_c = a_n->child; l_c; l_c = l_c->next )
				if ( $ISLIVE(l_c) && (l_c->type != CFG$K_TYPE_INCLUDE) && (l_c->type != CFG$K_TYPE_JUNK) )
					{
					s_puts(a_o, " ");
					s_gen_node(a_o, l_c, a_indent);
					}

			s_puts(a_o, " }");
			return;
			}

		s_puts(a_o, "{");
		s_puts(a_o, a_o->nl);

		for ( l_c = a_n->child; l_c; l_c = l_c->next )
			if ( $ISLIVE(l_c) && (l_c->type != CFG$K_TYPE_INCLUDE) && (l_c->type != CFG$K_TYPE_JUNK) )
				{
				s_puts(a_o, l_in);
				s_gen_node(a_o, l_c, l_in);
				s_puts(a_o, a_o->nl);
				}

		s_puts(a_o, a_indent);
		s_puts(a_o, "}");
		return;
		}

	/* A list or an array: on one line when it holds only scalars */
	l_flat = a_o->flat;

	for ( l_c = a_n->child; l_c && !l_flat; l_c = l_c->next )
		if ( $ISLIVE(l_c) && !$ISSCALAR(l_c->type) )
			break;

	if ( !l_c )
		l_flat = 1;

	s_puts(a_o, (a_n->type == CFG$K_TYPE_ARRAY) ? "[" : "(");

	for ( l_c = a_n->child; l_c; l_c = l_c->next )
		{
		if ( !$ISLIVE(l_c) )
			continue;

		if ( l_flat )
			s_puts(a_o, l_first ? " " : ", ");
		else	{
			s_puts(a_o, l_first ? "" : ",");
			s_puts(a_o, a_o->nl);
			s_puts(a_o, l_in);
			}

		s_gen_value(a_o, l_c, l_in);
		l_first = 0;
		}

	if ( !l_flat )
		{
		s_puts(a_o, a_o->nl);
		s_puts(a_o, a_indent);
		}
	else	s_puts(a_o, " ");

	s_puts(a_o, (a_n->type == CFG$K_TYPE_ARRAY) ? "]" : ")");
}



/*
**  DESCRIPTION: The canonical text of a node on one line - "name = value;" (A_NAME and a
**		setting) or the value alone - whatever its origin, for listings.
**
**  OUTPUTS:
**	a_buf,a_len:	the text, malloc()-ed, zero-terminated - free() it
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_NOMEM
*/
unsigned	cfg$$text_flat	(
		CFG$NODE	*a_node,
		int		a_name,
		char		**a_buf,
		uint32_t	*a_len
			)
{
CFG$OUT	l_o;

	memset(&l_o, 0, sizeof(l_o));
	l_o.sts = STS$K_SUCCESS;
	l_o.tree = a_node->tree;
	l_o.flat = 1;
	l_o.nl = "\n";

	if ( a_name )
		s_gen_node(&l_o, a_node, "");
	else	s_gen_value(&l_o, a_node, "");

	if ( !(1 & l_o.sts) )
		{
		free(l_o.p);
		return	l_o.sts;
		}

	if ( !l_o.p && !(l_o.p = calloc(1, 1)) )
		return	CFG$_NOMEM;

	*a_buf = l_o.p;
	*a_len = l_o.len;

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: The canonical text of a node, for a program: "name = value;" or the value alone,
**		on one line or spread over lines with a tab of indentation.
**
**  INPUTS:
**	a_node:	the node
**	a_opts:	CFG$M_TEXT_NAME - with the name (a setting); CFG$M_TEXT_FLAT - on one line
**
**  OUTPUTS:
**	a_buf,a_len:	the text, malloc()-ed, zero-terminated - free() it
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_NOMEM, CFG$_BADARG
*/
unsigned	cfg$node_text	(
		CFG$NODE	*a_node,
		uint32_t	a_opts,
		char		**a_buf,
		uint32_t	*a_len
			)
{
CFG$OUT	l_o;

	if ( !a_node || !a_buf || !a_len || (a_node->type == CFG$K_TYPE_INCLUDE) || (a_node->type == CFG$K_TYPE_JUNK) || (a_node->flags & CFG$M_DELETED) )
		return	CFG$_BADARG;

	memset(&l_o, 0, sizeof(l_o));
	l_o.sts = STS$K_SUCCESS;
	l_o.tree = a_node->tree;
	l_o.flat = (a_opts & CFG$M_TEXT_FLAT) != 0;
	l_o.nl = "\n";
	strcpy(l_o.unit, "\t");

	if ( (a_opts & CFG$M_TEXT_NAME) && a_node->name )
		s_gen_node(&l_o, a_node, "");
	else	s_gen_value(&l_o, a_node, "");

	if ( !(1 & l_o.sts) )
		{
		free(l_o.p);
		return	l_o.sts;
		}

	if ( !l_o.p && !(l_o.p = calloc(1, 1)) )
		return	CFG$_NOMEM;

	*a_buf = l_o.p;
	*a_len = l_o.len;

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: The whole tree in the canonical form: every setting on its own line, groups spread
**		over lines with a tab of indentation, the settings of included files in place of
**		the @include directives.  Comments and the layout of the files are NOT kept - this
**		is the text of the settings alone, for a program or for a comparison of texts.
**
**  OUTPUTS:
**	a_buf,a_len:	the text, malloc()-ed, zero-terminated - free() it
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_BROKEN, CFG$_NOMEM, CFG$_BADARG
*/
unsigned	cfg$write_canonical	(
		CFG$TREE	*a_tree,
		char		**a_buf,
		uint32_t	*a_len
			)
{
CFG$OUT	l_o;

	if ( !a_tree || !a_buf || !a_len )
		return	CFG$_BADARG;

	if ( a_tree->broken )
		return	CFG$_BROKEN;

	memset(&l_o, 0, sizeof(l_o));
	l_o.sts = STS$K_SUCCESS;
	l_o.tree = a_tree;
	l_o.nl = "\n";
	strcpy(l_o.unit, "\t");

	for ( CFG$NODE *l_c = a_tree->root->child; l_c; l_c = l_c->next )
		if ( $ISLIVE(l_c) && (l_c->type != CFG$K_TYPE_INCLUDE) && (l_c->type != CFG$K_TYPE_JUNK) )
			{
			s_gen_node(&l_o, l_c, "");
			s_puts(&l_o, "\n");
			}

	if ( !(1 & l_o.sts) )
		{
		free(l_o.p);
		return	l_o.sts;
		}

	if ( !l_o.p && !(l_o.p = calloc(1, 1)) )
		return	CFG$_NOMEM;

	*a_buf = l_o.p;
	*a_len = l_o.len;

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: The whitespace at the beginning of the line that holds an offset, into A_OUT.
*/
static void	s_indent_of	(
		CFG$SRC		*a_src,
		uint32_t	a_pos,
		char		*a_out
			)
{
uint32_t	l_ls = a_pos, l_n = 0;

	while ( l_ls && (a_src->buf[l_ls - 1] != '\n') )
		l_ls--;

	while ( (l_ls + l_n < a_src->len) && (l_n < CFG$K_MAXINDENT - 1) && ((a_src->buf[l_ls + l_n] == ' ') || (a_src->buf[l_ls + l_n] == '\t')) )
		l_n++;

	memcpy(a_out, a_src->buf + l_ls, l_n);
	a_out[l_n] = '\0';
}



/*
**  DESCRIPTION: Is there a live element after this one?
*/
static int	s_livenext	(
		CFG$NODE	*a_n
			)
{
	for ( CFG$NODE *l_n = a_n->next; l_n; l_n = l_n->next )
		if ( $ISLIVE(l_n) )
			return	1;

	return	0;
}



/*
**  DESCRIPTION: Has a list or an array lost or gained an element?
*/
static int	s_reshaped	(
		CFG$NODE	*a_n
			)
{
	for ( CFG$NODE *l_c = a_n->child; l_c; l_c = l_c->next )
		if ( l_c->flags & (CFG$M_DELETED | CFG$M_NEW) )
			return	1;

	return	0;
}



static void	s_node	(CFG$OUT *a_o, CFG$NODE *a_n);

/*
**  DESCRIPTION: The value of a node that came from a file.
*/
static void	s_value	(
		CFG$OUT		*a_o,
		CFG$NODE	*a_n
			)
{
CFG$SRC		*l_src = a_o->tree->src[a_n->srcno];
const	char	*l_buf = l_src->buf;
char		l_in[CFG$K_MAXINDENT];
int		l_first = 1, l_pad;

	if ( a_n->flags & CFG$M_MODIFIED )
		{
		s_gen_scalar(a_o, a_n);
		return;
		}

	if ( !(a_n->flags & CFG$M_DIRTY) || $ISSCALAR(a_n->type) || (a_n->type == CFG$K_TYPE_INCLUDE) || (a_n->type == CFG$K_TYPE_JUNK) )
		{
		s_put(a_o, l_buf + a_n->vbeg, a_n->vend - a_n->vbeg);
		return;
		}

	/* A list or an array on one line that lost or gained elements: rebuilt on one line */
	if ( $ISSEQ(a_n->type) && !memchr(l_buf + a_n->vbeg, '\n', a_n->vend - a_n->vbeg) && s_reshaped(a_n) )
		{
		l_pad = (a_n->vend - a_n->vbeg > 2) && (l_buf[a_n->vbeg + 1] == ' ');
		s_indent_of(l_src, a_n->vbeg, l_in);

		s_put(a_o, l_buf + a_n->vbeg, 1);

		for ( CFG$NODE *l_c = a_n->child; l_c; l_c = l_c->next )
			{
			if ( !$ISLIVE(l_c) )
				continue;

			s_puts(a_o, l_first ? (l_pad ? " " : "") : ", ");
			l_first = 0;

			if ( l_c->flags & CFG$M_NEW )
				s_gen_value(a_o, l_c, l_in);
			else	s_value(a_o, l_c);
			}

		if ( l_pad && !l_first )
			s_puts(a_o, " ");

		s_put(a_o, l_buf + a_n->vend - 1, 1);
		return;
		}

	/* A container with changes below: its brackets, the inside walked */
	s_put(a_o, l_buf + a_n->vbeg, 1);
	s_children(a_o, a_n, a_n->srcno, a_n->vbeg + 1, a_n->vend - 1);
	s_put(a_o, l_buf + a_n->vend - 1, 1);
}



/*
**  DESCRIPTION: A node that came from a file: leading comments and head as they stood, the value,
**		the tail with the ',' of an element fixed up.
*/
static void	s_node	(
		CFG$OUT		*a_o,
		CFG$NODE	*a_n
			)
{
const	char	*l_buf = a_o->tree->src[a_n->srcno]->buf;
int		l_need;

	s_put(a_o, l_buf + a_n->lead, a_n->vbeg - a_n->lead);
	s_value(a_o, a_n);

	if ( !a_n->parent || !$ISSEQ(a_n->parent->type) )
		{
		s_put(a_o, l_buf + a_n->vend, a_n->end - a_n->vend);
		return;
		}

	/* An element: a ',' when a live one follows, none after the last */
	l_need = s_livenext(a_n);

	if ( (a_n->sep != CFG$K_NOSEP) && !l_need )
		{
		s_put(a_o, l_buf + a_n->vend, a_n->sep - a_n->vend);
		s_put(a_o, l_buf + a_n->sep + 1, a_n->end - a_n->sep - 1);
		}
	else if ( (a_n->sep == CFG$K_NOSEP) && l_need )
		{
		s_puts(a_o, ",");
		s_put(a_o, l_buf + a_n->vend, a_n->end - a_n->vend);
		}
	else	s_put(a_o, l_buf + a_n->vend, a_n->end - a_n->vend);
}



/*
**  DESCRIPTION: A node made by the program, among nodes from a file.
**
**  INPUTS:
**	a_o:		the output
**	a_n:		the node
**	a_ml:		the container spreads over lines - the node gets a line of its own
**	a_indent:	indentation for it
*/
static void	s_newnode	(
		CFG$OUT		*a_o,
		CFG$NODE	*a_n,
		int		a_ml,
	const	char		*a_indent
			)
{
int	l_nl = 0;
char	l_c = s_lastc(a_o);

	if ( a_ml )
		{
		if ( l_c != '\n' )
			{
			s_puts(a_o, a_o->nl);
			l_nl = 1;
			}

		s_puts(a_o, a_indent);
		}
	else if ( (l_c != ' ') && (l_c != '\t') && (l_c != '{') && (l_c != '(') && (l_c != '[') )
		s_puts(a_o, " ");

	s_gen_node(a_o, a_n, a_indent);

	if ( a_n->parent && $ISSEQ(a_n->parent->type) && s_livenext(a_n) )
		s_puts(a_o, ",");

	if ( a_ml && !l_nl )
		s_puts(a_o, a_o->nl);
}



/*
**  DESCRIPTION: The children of a container that belong to a source, with the text between them.
**
**  INPUTS:
**	a_o:		the output
**	a_cont:		the container
**	a_srcno:	the source being written
**	a_cur,a_end:	the inside of the container in that source (the whole file for a root)
*/
static void	s_children	(
		CFG$OUT		*a_o,
		CFG$NODE	*a_cont,
		uint32_t	a_srcno,
		uint32_t	a_cur,
		uint32_t	a_end
			)
{
CFG$SRC		*l_src = a_o->tree->src[a_srcno];
const	char	*l_buf = l_src->buf;
char		l_indent[CFG$K_MAXINDENT], l_base[CFG$K_MAXINDENT];
int		l_ml, l_have = 0;
CFG$NODE	*l_open = NULL;

	/* Spread over lines: a file, or brackets with a newline between them */
	l_ml = !a_cont->parent || (a_cont->srcno != a_srcno) || (a_end > a_cur && memchr(l_buf + a_cur, '\n', a_end - a_cur));

	/*
	** A skipped setting that leaves a bracket, a string or a comment open to the end of the
	** file: a new setting written after it would be read as a part of it - the new ones go
	** before it.
	*/
	for ( CFG$NODE *l_c = a_cont->child; l_c && !l_open; l_c = l_c->next )
		if ( (l_c->srcno == a_srcno) && (l_c->type == CFG$K_TYPE_JUNK) && (l_c->flags & CFG$M_OPENJUNK) )
			l_open = l_c;

	for ( CFG$NODE *l_c = a_cont->child; l_c; l_c = l_c->next )
		{
		if ( l_c->srcno != a_srcno )
			continue;

		if ( l_c == l_open )
			{
			s_put(a_o, l_buf + a_cur, l_c->lead - a_cur);
			a_cur = l_c->lead;

			for ( CFG$NODE *l_n = l_c->next; l_n; l_n = l_n->next )
				if ( (l_n->srcno == a_srcno) && (l_n->flags & CFG$M_NEW) )
					{
					if ( !l_have )
						{
						l_indent[0] = '\0';
						l_have = 1;
						}

					s_newnode(a_o, l_n, 1, l_indent);
					}
			}

		if ( l_c->flags & CFG$M_NEW )
			{
			if ( l_open )
				continue;			/* written before the open JUNK		*/

			if ( !l_have )
				{
				/* No sibling from the file to copy the indentation from */
				if ( a_cont->parent && (a_cont->srcno == a_srcno) )
					{
					s_indent_of(l_src, a_cont->name ? a_cont->beg : a_cont->vbeg, l_base);
					s_deeper(a_o, l_base, l_indent);
					}
				else	l_indent[0] = '\0';

				l_have = 1;
				}

			s_newnode(a_o, l_c, l_ml, l_indent);
			continue;
			}

		if ( (l_c->flags & CFG$M_DELETED) && l_c->lead && (l_buf[l_c->lead - 1] != '\n') && (l_c->end > l_c->lead) && (l_buf[l_c->end - 1] == '\n') )
			{
			/*
			** Removed from the end of a line it shared with the one before: the blanks
			** before it go, the line end it took stays
			*/
			uint32_t	l_g = l_c->lead;

			while ( (l_g > a_cur) && ((l_buf[l_g - 1] == ' ') || (l_buf[l_g - 1] == '\t')) )
				l_g--;

			s_put(a_o, l_buf + a_cur, l_g - a_cur);

			/* Blanks left by a sibling removed before it on the same line go too */
			while ( a_o->len && ((a_o->p[a_o->len - 1] == ' ') || (a_o->p[a_o->len - 1] == '\t')) )
				a_o->p[--a_o->len] = '\0';

			s_puts(a_o, ((l_c->end >= 2) && (l_buf[l_c->end - 2] == '\r')) ? "\r\n" : "\n");
			a_cur = l_c->end;
			continue;
			}

		s_put(a_o, l_buf + a_cur, l_c->lead - a_cur);
		a_cur = l_c->end;

		if ( l_c->flags & CFG$M_DELETED )
			{
			/* Out of a line it shared: the blanks after it go too */
			if ( (a_cur > 0) && (l_buf[a_cur - 1] != '\n') )
				while ( (a_cur < a_end) && ((l_buf[a_cur] == ' ') || (l_buf[a_cur] == '\t')) )
					a_cur++;

			continue;
			}

		s_node(a_o, l_c);

		s_indent_of(l_src, l_c->beg, l_indent);
		l_have = 1;
		}

	s_put(a_o, l_buf + a_cur, a_end - a_cur);
}



/*
**  DESCRIPTION: One step of indentation as the source uses it: a tab, or the spaces of the
**		first indented line.
*/
static void	s_unit	(
		CFG$OUT		*a_o,
		CFG$SRC		*a_src
			)
{
const	char	*l_buf = a_src->buf;

	strcpy(a_o->unit, "\t");

	for ( uint32_t l_p = 0; l_p < a_src->len; l_p++ )
		{
		if ( (l_p && (l_buf[l_p - 1] != '\n')) || ((l_buf[l_p] != ' ') && (l_buf[l_p] != '\t')) )
			continue;

		if ( l_buf[l_p] == '\t' )
			return;

		{
		uint32_t	l_n = 0;

		while ( (l_p + l_n < a_src->len) && (l_buf[l_p + l_n] == ' ') && (l_n < 8) )
			l_n++;

		if ( (l_p + l_n < a_src->len) && (l_buf[l_p + l_n] != '\n') && (l_buf[l_p + l_n] != '\r') )
			{
			memset(a_o->unit, ' ', l_n);
			a_o->unit[l_n] = '\0';
			return;
			}
		}
		}
}



/*
**  DESCRIPTION: The line end a source uses: that of its first line.
*/
static const char *	s_lineend	(
		CFG$SRC		*a_src
			)
{
const	char	*l_nl = memchr(a_src->buf, '\n', a_src->len);

	return	(l_nl && (l_nl > a_src->buf) && (l_nl[-1] == '\r')) ? "\r\n" : "\n";
}



/*
**  DESCRIPTION: Find the @include node that brought a source.
*/
static CFG$NODE *	s_find_include	(
		CFG$NODE	*a_n,
		uint32_t	a_srcno
			)
{
CFG$NODE	*l_r;

	for ( CFG$NODE *l_c = a_n->child; l_c; l_c = l_c->next )
		{
		if ( (l_c->type == CFG$K_TYPE_INCLUDE) && (l_c->incsrc == a_srcno) )
			return	l_c;

		if ( ((l_c->type == CFG$K_TYPE_GROUP) || (l_c->type == CFG$K_TYPE_LIST)) && (l_r = s_find_include(l_c, a_srcno)) )
			return	l_r;
		}

	return	NULL;
}



/*
**  DESCRIPTION: The text of one source of a tree.
**
**  INPUTS:
**	a_tree:		the tree
**	a_srcno:	the source: 0 - the main file, then the included ones in the order met
**
**  OUTPUTS:
**	a_buf,a_len:	the text, malloc()-ed, zero-terminated - free() it
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_BADARG, CFG$_NOMEM
*/
unsigned	cfg$write_buf	(
		CFG$TREE	*a_tree,
		uint32_t	a_srcno,
		char		**a_buf,
		uint32_t	*a_len
			)
{
CFG$OUT		l_o;
CFG$NODE	*l_cont = NULL, *l_inc;

	if ( !a_tree || !a_buf || !a_len || (a_srcno >= a_tree->nsrc) )
		return	CFG$_BADARG;

	/* The offsets of a failed parse are not to be trusted */
	if ( a_tree->broken )
		return	CFG$_BROKEN;

	memset(&l_o, 0, sizeof(l_o));
	l_o.sts = STS$K_SUCCESS;
	l_o.tree = a_tree;

	s_unit(&l_o, a_tree->src[a_srcno]);
	l_o.nl = s_lineend(a_tree->src[a_srcno]);

	if ( !a_srcno )
		l_cont = a_tree->root;
	else if ( (l_inc = s_find_include(a_tree->root, a_srcno)) )
		l_cont = l_inc->parent;

	/*
	** No node refers to it: its @include is a part of a bad setting skipped by CFG$M_SKIPERRS -
	** nothing in it can have changed, it is written as it was read
	*/
	if ( !l_cont )
		s_put(&l_o, a_tree->src[a_srcno]->buf, a_tree->src[a_srcno]->len);
	else	s_children(&l_o, l_cont, a_srcno, 0, a_tree->src[a_srcno]->len);

	if ( !(1 & l_o.sts) )
		{
		free(l_o.p);
		return	l_o.sts;
		}

	/* An empty source - an empty, but valid, string */
	if ( !l_o.p && !(l_o.p = calloc(1, 1)) )
		return	CFG$_NOMEM;

	*a_buf = l_o.p;
	*a_len = l_o.len;

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: Write a text into a file in its place: a temporary file in the same directory,
**		synced, then renamed over the old one; the mode and the owner of the old file are
**		kept, a symbolic link is followed (the link stays, its target is replaced).
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_WRITERR (recorded in the tree), CFG$_NOMEM
*/
static unsigned	s_save	(
		CFG$TREE	*a_tree,
	const	char		*a_path,
	const	char		*a_buf,
		uint32_t	a_len
			)
{
char		l_tmp[PATH_MAX];
int		l_fd, l_err;
ssize_t		l_rc;
uint32_t	l_done = 0;
struct stat	l_st;

static	const char	s_sfx[] = ".yalibcfg-XXXXXX";
char			l_real[PATH_MAX];
size_t			l_plen;

	/*
	** A symbolic link is followed: the file it points to is the one replaced, the link stays.
	** A file that is not there yet is written under its own name.
	*/
	if ( realpath(a_path, l_real) )
		a_path = l_real;

	l_plen = strlen(a_path);

	if ( l_plen + sizeof(s_sfx) > sizeof(l_tmp) )
		return	cfg$$syserr(a_tree, CFG$_WRITERR, a_path, ENAMETOOLONG);

	memcpy(l_tmp, a_path, l_plen);
	memcpy(l_tmp + l_plen, s_sfx, sizeof(s_sfx));

	if ( 0 > (l_fd = mkostemp(l_tmp, O_CLOEXEC)) )
		return	cfg$$syserr(a_tree, CFG$_WRITERR, a_path, errno);

	/* The mode and the owner of the old file are kept (the owner as far as the process may) */
	if ( !stat(a_path, &l_st) )
		{
		if ( fchown(l_fd, l_st.st_uid, l_st.st_gid) )
			{ /* not the owner and not privileged: the file becomes the writer's */ }

		fchmod(l_fd, l_st.st_mode & 07777);
		}
	else	fchmod(l_fd, 0644);

	while ( l_done < a_len )
		{
		if ( 0 > (l_rc = write(l_fd, a_buf + l_done, a_len - l_done)) )
			{
			if ( errno == EINTR )
				continue;

			goto	l_fail;
			}

		l_done += (uint32_t) l_rc;
		}

	if ( fsync(l_fd) )
		goto	l_fail;

	if ( close(l_fd) )
		{
		l_fd = -1;
		goto	l_fail;
		}

	l_fd = -1;

	if ( rename(l_tmp, a_path) )
		goto	l_fail;

	return	STS$K_SUCCESS;

l_fail:
	l_err = errno;

	if ( l_fd >= 0 )
		close(l_fd);

	unlink(l_tmp);

	return	cfg$$syserr(a_tree, CFG$_WRITERR, a_path, l_err);
}



/*
**  DESCRIPTION: Is the text of a source made from the tree not what its file holds?  The file holds
**		the text read (BUF) until CFG$WRITE puts a new one there; from then on it is that one
**		(its length and SHA-1 are kept): a change written and then undone in the tree - a node
**		added and deleted, a value set and set back - is a change of the file again.
**
**  INPUTS:
**	a_src:		the source
**	a_buf,a_len:	the text made from the tree (CFG$WRITE_BUF)
**
**  RETURNS:
**	1 - the file must be written; 0 - it holds this text
*/
static int	s_differs	(
	const	CFG$SRC		*a_src,
	const	char		*a_buf,
		uint32_t	a_len
			)
{
CFG$SHA1	l_ctx;
uint8_t		l_sha[20];

	if ( !a_src->written )
		return	(a_len != a_src->len) || memcmp(a_buf, a_src->buf, a_len);

	if ( a_len != a_src->wlen )
		return	1;

	cfg$$sha1_init(&l_ctx);
	cfg$$sha1_update(&l_ctx, a_buf, a_len);
	cfg$$sha1_final(&l_ctx, l_sha);

	return	memcmp(l_sha, a_src->wsha, sizeof(l_sha)) != 0;
}



/*
**  DESCRIPTION: A text has been put into the file of a source: remember its length and SHA-1 (S_DIFFERS).
*/
static void	s_wrote	(
		CFG$SRC		*a_src,
	const	char		*a_buf,
		uint32_t	a_len
			)
{
CFG$SHA1	l_ctx;

	cfg$$sha1_init(&l_ctx);
	cfg$$sha1_update(&l_ctx, a_buf, a_len);
	cfg$$sha1_final(&l_ctx, a_src->wsha);
	a_src->wlen = a_len;
	a_src->written = 1;
}



/*
**  DESCRIPTION: Write back every source of the tree whose text differs from what its file holds
**		(the text read, or the one this routine wrote last - S_DIFFERS), each into its own
**		file.
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_WRITERR, CFG$_NOMEM, CFG$_BADARG
*/
unsigned	cfg$write	(
		CFG$TREE	*a_tree
			)
{
char		*l_buf;
uint32_t	l_len;
unsigned	l_sts;
CFG$SRC		*l_src;

	if ( !a_tree )
		return	CFG$_BADARG;

	for ( uint32_t i = 0; i < a_tree->nsrc; i++ )
		{
		l_src = a_tree->src[i];

		if ( !(1 & (l_sts = cfg$write_buf(a_tree, i, &l_buf, &l_len))) )
			return	l_sts;

		/* The file holds this text now: the next CFG$WRITE compares with it */
		if ( s_differs(l_src, l_buf, l_len) && (1 & (l_sts = s_save(a_tree, l_src->path, l_buf, l_len))) )
			s_wrote(l_src, l_buf, l_len);

		free(l_buf);

		if ( !(1 & l_sts) )
			return	l_sts;
		}

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: Write the main source of the tree into another file; @include directives stay
**		as they are.  Refused when an included file has changed: that change would be lost.
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_INCMODIFIED, CFG$_WRITERR, CFG$_NOMEM, CFG$_BADARG
*/
unsigned	cfg$write_file	(
		CFG$TREE	*a_tree,
	const	char		*a_path
			)
{
char		*l_buf, l_real[PATH_MAX];
uint32_t	l_len;
unsigned	l_sts;

	if ( !a_tree || !a_path )
		return	CFG$_BADARG;

	/* A change in an included file would be lost: only the main file goes elsewhere */
	for ( uint32_t i = 1; i < a_tree->nsrc; i++ )
		{
		if ( !(1 & (l_sts = cfg$write_buf(a_tree, i, &l_buf, &l_len))) )
			return	l_sts;

		l_sts = s_differs(a_tree->src[i], l_buf, l_len) ? CFG$_INCMODIFIED : STS$K_SUCCESS;
		free(l_buf);

		if ( !(1 & l_sts) )
			return	l_sts;
		}

	if ( !(1 & (l_sts = cfg$write_buf(a_tree, 0, &l_buf, &l_len))) )
		return	l_sts;

	/*
	** The file written may be a source of the tree itself - its main file under another name, a
	** link to it: it holds this text now, and the next CFG$WRITE must compare with it (S_DIFFERS)
	*/
	if ( (1 & (l_sts = s_save(a_tree, a_path, l_buf, l_len))) && realpath(a_path, l_real) )
		for ( uint32_t i = 0; i < a_tree->nsrc; i++ )
			if ( a_tree->src[i]->real && !strcmp(a_tree->src[i]->real, l_real) )
				s_wrote(a_tree->src[i], l_buf, l_len);

	free(l_buf);

	return	l_sts;
}
