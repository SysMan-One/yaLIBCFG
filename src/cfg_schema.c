#define	__MODULE__	"CFG_SCHEMA"
#define	__IDENT__	"X.01-07"
#define	__REV__		"1.7.0"
#define	__FAC__		"CFG"

/*
**++
**
**  FACILITY:	yaLIBCFG - configuration trees in the libconfig syntax
**
**  MODULE:	cfg_schema.c
**
**  ABSTRACT:	Validation of a tree by a schema: types, ranges, lengths, keywords,
**		addresses, required and unknown settings, keys of lists, the program's own
**		checks.
**
**  DESCRIPTION: A schema is a table of the program (CFG$SCHEMA, see YALIBCFG.H), in the spirit
**		of the verb tables of CLI_ROUTINES: one entry per setting of a group, the
**		entries of a group's settings in SUB, one entry for the elements of a list or an
**		array in SUB[0].
**
**		The validation does not stop at the first error: every diagnostic is recorded in
**		the tree with its position (up to CFG$K_MAXERRS, the rest counted), so that one
**		run of CFG$PUTERRS tells the user everything that is wrong with the file.  A
**		node of a wrong type is reported once and not looked into.
**
**		Diagnostics name the setting by its path - with the key of a list where the
**		schema has one: "ports.[id=9].mtu = 99999, allowed 64..9216".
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
**		JUNK nodes are not checked.
**
**	X.01-04		23-NOV-2026	RRL
**		CFG$M_FALLBACK: a bad value of the setting is told as a warning ("- the default is
**		taken"), the node is marked CFG$M_FALLEN, the check routine is not called for it; a
**		check routine that refuses it with severity FATAL refuses the file.
**
**	X.01-05ECO01	24-NOV-2026	RRL
**		A long value in a diagnostic is shortened (S_ADDVALUE): the end of the text - "is 114
**		long, allowed 0..64" - is no longer cut off by the size of the record; the key in a
**		step of the path stays whole.
**
**	X.01-05ECO02	1-DEC-2026	RRL
**		The address checks are done by $SCAN_FAO of StarLet 1.9.0 (!%M, !%I, !%6) and not by the
**		hand-made loop over the MAC digits and by inet_pton(); the language is the same (no leading
**		zero in an IPv4 octet, one separator in a MAC), the copy into a temporary buffer of 64 octets
**		and its limit on the length of an address are gone.
**
**	X.01-06		07-DEC-2026	RRL
**		No silent cut of a diagnostic (TheWorks 50-11): the record keeps up to CFG$K_MAXDIAGTXT
**		octets (was 160), the check routine gets CFG$K_CHECKSZ octets (and may tell the whole
**		length of a longer text), what does not fit anywhere on the way (S_ADD) is counted and
**		the record ends in "... (N more octets)" before " - the default is taken" (CFG$$RECORD).
**		The path, the value shown and the node go into the record for CFG$DIAG_GET (50-4).
**		The path is no longer cut at 1024 octets (S_PUSH): it grows as needed (S_PATHADD), the
**		key of a list goes into it whole, and a path over CFG$K_MAXDIAGPATH is shortened in the
**		middle when shown, "... (N more octets) ...", N in the MORE of the record (CFG$$CUTMID).
**		After the second critic: a long value is shortened with "... (N more octets)" (was a bare
**		"...") and the mark goes into CFG$CUT; a path lost to a failed realloc is marked at its
**		end, where the loss is (S_PATHADD, S_DIAGX); the key of a list element is made without
**		the heap when CFG$$TEXT_FLAT has no memory (S_PATHKEY); a value that cannot be made is
**		"?" and CFG$VALIDATE returns CFG$_NOMEM; CFG$TEXT stops at its first overflow (FULL).
**		After the third critic: "(value not shown: no memory)" in place of "?"; a value is
**		shortened only when the mark makes it shorter; S_PATHKEY escapes a string key as
**		CFG$$FORMAT_STRING does (CFG$$ESCAPE_CHAR).  After the fourth critic: S_PATHKEY and
**		S_ADDFLOAT make a number on the stack as the writer makes it (CFG$$INT_TEXT,
**		CFG$$FLOAT_TEXT) - the form of an integer kept, nothing to fail, no "?".
**		After the fifth critic: the bounds FMIN, FMAX of a float range must be finite - an
**		infinity or a NaN is CFG$_BADSCHEMA (the diagnostic text was garbage).
**
**	X.01-07		20-DEC-2026	RRL
**		A wrong schema is told (TheWorks 50-18): S_SOUND keeps the path in the schema and every
**		reason it refuses an entry for is recorded as CFG$_SCHEMAENT by S_BADENT - "ports.[].speed:
**		MIN 5 is greater than MAX 1 (CFG$M_RANGE)" - before CFG$_BADSCHEMA; the record is started
**		afresh before the schema is checked (was after), so it holds that one diagnostic (the
**		diagnostics of the parse are gone, as on any validation), A_NERR counts it.
**
**--
*/

#define	_GNU_SOURCE
#include	<stdlib.h>
#include	<string.h>
#include	<strings.h>
#include	<math.h>
#include	<stdio.h>
#include	<stdarg.h>

#include	"cfg_int.h"

#define	$ISLIVE(n)	( !((n)->flags & CFG$M_DELETED) && ((n)->type != CFG$K_TYPE_INCLUDE) && ((n)->type != CFG$K_TYPE_JUNK) )
#define	$ISINTEGER(t)	( ((t) == CFG$K_TYPE_INT) || ((t) == CFG$K_TYPE_INT64) )
#define	$ISSTRTYPE(t)	( ((t) == CFG$K_TYPE_STRING) || (((t) >= CFG$K_TYPE_KWD) && ((t) <= CFG$K_TYPE_MAC)) )
#define	$ISSCALARTYPE(t) ( (((t) >= CFG$K_TYPE_INT) && ((t) <= CFG$K_TYPE_STRING)) || $ISSTRTYPE(t) )

#define	CFG$K_MAXPATH		1024		/* a text after the path in a diagnostic (CFG$TEXT) */
#define	CFG$K_MAXDIAGPATH	512		/* longest path shown in a diagnostic, a longer one is	*/
#define	CFG$K_PATHHEAD		128		/* cut in the middle: its first octets kept, its end	*/
#define	CFG$K_PATHINI		256		/* the first size of the path, it grows as needed	*/
#define	CFG$K_MAXSDEPTH		64		/* deepest schema (an entry seen before ends a path) */
#define	CFG$K_MAXVALTXT		48		/* a value is shortened to its first 48 - 3 octets (44 and	*/
						/* the closing quote for a string) and the mark "... (N more	*/
						/* octets)" - when that is shorter: from 66 octets (S_ADDVALUE) */
#define	CFG$K_NOVALUE		"(value not shown: no memory)"

typedef	struct cfg_val_t {
	CFG$TREE	*tree;
	void		*arg;
	uint32_t	nerrors,			/* severity ERROR or worse			*/
			ndiag;				/* all, kept or not				*/
	uint32_t	base;				/* NERRORS before the key of an element was	*/
	int		hasbase;			/* checked (S_SEQ) - see S_NODE			*/
	int		soft;				/* the node is of a CFG$M_FALLBACK entry: an	*/
	uint32_t	nsoft;				/* error is a warning; how many of them		*/
	uint32_t	plen,				/* the path to the node, whole (malloc, grows)	*/
			psize;
	char		*path;
	size_t		plost;				/* octets of the path a failed realloc lost	*/
	int		nomem;				/* a failed allocation: CFG$VALIDATE - CFG$_NOMEM */
	char		chk[CFG$K_CHECKSZ + 2];		/* ": " and the text of a check routine		*/
} CFG$VAL;

typedef	struct cfg_pmark_t {				/* S_PUSH gives it, S_POP takes it back		*/
	uint32_t	plen;
	size_t		plost;
} CFG$PMARK;

typedef	struct cfg_text_t {
	char		buf[CFG$K_MAXPATH];		/* the text after the path			*/
	uint32_t	len;
	size_t		more;				/* octets that did not fit in BUF: once one did	*/
	int		full,				/* not, nothing more goes in (the loss is at	*/
							/* the end, where the record puts its mark)	*/
			nomem;				/* a value could not be made: CFG$K_NOVALUE shown */
	int		hasval;				/* S_ADDVALUE has put the value of the node at	*/
	uint32_t	vbeg,				/* VBEG						*/
			vlen;
	uint32_t	ncut;				/* the mark of a value shortened (S_ADDVALUE)	*/
	CFG$CUT		cut[1];
} CFG$TEXT;

#define	$TEXTRESET(t)	do { (t)->len = 0; (t)->more = 0; (t)->full = 0; (t)->hasval = 0; (t)->ncut = 0; } while ( 0 )



/*
**  DESCRIPTION: Append to the text of a diagnostic; what does not fit is cut and counted in MORE -
**		the record marks it (CFG$$RECORD).
*/
static void	s_add	(
		CFG$TEXT	*a_t,
	const	char		*a_str,
		uint32_t	a_len
			)
{
	if ( a_t->full )
		{
		a_t->more += a_len;
		return;
		}

	if ( a_len > sizeof(a_t->buf) - a_t->len )
		{
		a_t->more += a_len - (sizeof(a_t->buf) - a_t->len);
		a_len = (uint32_t) (sizeof(a_t->buf) - a_t->len);
		a_t->full = 1;

		while ( a_len && ((a_str[a_len] & 0xC0) == 0x80) )	/* Not in the middle of a UTF-8 character */
			{
			a_len--;
			a_t->more++;
			}
		}

	memcpy(a_t->buf + a_t->len, a_str, a_len);
	a_t->len += a_len;
}

static void	s_adds	(
		CFG$TEXT	*a_t,
	const	char		*a_str
			)
{
	s_add(a_t, a_str, (uint32_t) strlen(a_str));
}

static void	s_addnum	(
		CFG$TEXT	*a_t,
		int64_t		a_val
			)
{
char		l_num[32];
fao_desc_t	l_dsc = $FAO_DESC(l_num);
unsigned short	l_len = 0;

	$FAO("!SQ", &l_len, &l_dsc, a_val);
	s_add(a_t, l_num, l_len);
}

static void	s_addfloat	(
		CFG$TEXT	*a_t,
		double		a_val
			)
{
char		l_num[CFG$K_FLTTXT];

	s_add(a_t, l_num, cfg$$float_text(a_val, l_num));	/* on the stack: nothing can fail	*/
}

/*
**  The value of a node, as in a file. With A_SHORT a long one is shortened to its first CFG$K_MAXVALTXT - 3
**  octets (a string: 44 and its closing quote) and the mark "... (N more octets)", N exact (the closing quote of a string kept and not
**  counted): what follows the value in the text - the length, the range, the words allowed - is what
**  the user needs, and a long value would push it past the end of the record (CFG$K_MAXDIAGTXT).  The
**  mark goes into CUT (the record counts it in MORE).  With A_SHORT the place of the value is noted
**  for CFG$DIAG_GET.  A value that cannot be made (no memory) is shown "(value not shown: no memory)",
**  NOMEM set (CFG$VALIDATE returns CFG$_NOMEM); its length is not known, so MORE does not count it.
**  A value only a little over CFG$K_MAXVALTXT, that the mark would not make shorter, is shown whole.
*/
static void	s_addvalue	(
		CFG$TEXT	*a_t,
		CFG$NODE	*a_n,
		int		a_short
			)
{
char		*l_txt, l_mark[CFG$K_MARKSZ];
fao_desc_t	l_dsc = $FAO_DESC(l_mark);
unsigned short	l_mlen = 0;
uint32_t	l_len, l_beg = a_t->len, l_str = 0, l_keep = 0;

	if ( !(1 & cfg$$text_flat(a_n, 0, &l_txt, &l_len)) )
		{
		a_t->nomem = 1;
		s_adds(a_t, CFG$K_NOVALUE);
		return;
		}

	if ( a_short && (l_len > CFG$K_MAXVALTXT) )
		{
		l_str = (l_txt[0] == '"') && (l_txt[l_len - 1] == '"');
		l_keep = CFG$K_MAXVALTXT - 3 - l_str;

		while ( l_keep && ((l_txt[l_keep] & 0xC0) == 0x80) )		/* Not in the middle of a UTF-8 character */
			l_keep--;

		$FAO("... (!UL more octets)", &l_mlen, &l_dsc, l_len - l_keep - l_str);
		}

	/*
	** Whole: not asked to shorten, or the mark would not make it shorter, or the mark could not be
	** told - no room for it in CUT, or the text would not take it whole (a value is the first thing
	** of its text after " = ", so that does not happen; were it to, S_ADD counts what is lost)
	*/
	if ( !l_mlen || (l_keep + l_mlen + l_str >= l_len) || a_t->full || (a_t->ncut >= $ARRSZ(a_t->cut))
		|| (a_t->len + l_keep + l_mlen + l_str > sizeof(a_t->buf)) )
		s_add(a_t, l_txt, l_len);
	else	{
		s_add(a_t, l_txt, l_keep);
		a_t->cut[a_t->ncut].beg = a_t->len;
		a_t->cut[a_t->ncut].len = l_mlen;
		a_t->cut[a_t->ncut++].lost = l_len - l_keep - l_str;
		s_add(a_t, l_mark, l_mlen);
		s_add(a_t, "\"", l_str);
		}

	free(l_txt);

	if ( a_short && !a_t->full )
		{
		a_t->hasval = 1;
		a_t->vbeg = l_beg;
		a_t->vlen = a_t->len - l_beg;
		}
}



/*
**  DESCRIPTION: Record a diagnostic at a node: the path first, then the rest of the text.  Nothing is
**		cut here: the record takes up to CFG$K_MAXDIAGTXT octets and marks a longer text
**		"... (N more octets)", N counting what was lost before too (A_MORE).
**
**  INPUTS:
**	a_v:		the validation
**	a_sts:		condition value
**	a_n:		the node it is about (its position is taken)
**	a_txt,a_len:	the text after the path, or NULL
**	a_more:		octets of that text lost at its end before (a buffer that was too small)
**	a_cut,a_ncut:	the marks in that text (a value shortened), in its order
**	a_hasval:	the text shows the value of the node at A_VBEG, A_VLEN octets
**
**  The path: a long one is cut in the middle (CFG$$CUTMID), and a part of it lost to a failed
**  realloc (S_PATHADD, PLOST) is marked where it was lost - at its end - "... (N more octets)".
*/
static void	s_diagx	(
		CFG$VAL		*a_v,
		unsigned	a_sts,
		CFG$NODE	*a_n,
	const	char		*a_txt,
		uint32_t	a_len,
		size_t		a_more,
	const	CFG$CUT		*a_cut,
		uint32_t	a_ncut,
		int		a_hasval,
		uint32_t	a_vbeg,
		uint32_t	a_vlen
			)
{
static	const char	s_sfx[] = " - the default is taken";
char		l_all[CFG$K_MAXDIAGPATH + CFG$K_MARKSZ + CFG$K_CHECKSZ + 16];
uint32_t	l_plen;
CFG$ERRIN	l_in = { .sts = a_sts, .srcno = a_n->srcno, .line = a_n->line, .col = a_n->col, .haspos = 1, .text = l_all,
			.more = a_more, .haspath = 1, .node = a_n };
CFG$CUT		l_cut;

	/* The path: a long one (a long key) is cut in the middle - its end names the setting */
	if ( a_v->plen || a_v->plost )
		{
		memset(&l_cut, 0, sizeof(l_cut));
		l_plen = a_v->plen ? cfg$$cutmid(a_v->path, a_v->plen, CFG$K_MAXDIAGPATH, CFG$K_PATHHEAD, l_all, &l_cut) : 0;

		if ( l_cut.lost )
			l_in.cut[l_in.ncut++] = l_cut;

		if ( a_v->plost )
			{
			fao_desc_t	l_dsc = { CFG$K_MARKSZ, 0, 0, l_all + l_plen };
			unsigned short	l_mlen = 0;

			$FAO("... (!UL more octets)", &l_mlen, &l_dsc, (uint32_t) a_v->plost);
			l_in.cut[l_in.ncut].beg = l_plen;
			l_in.cut[l_in.ncut].len = l_mlen;
			l_in.cut[l_in.ncut++].lost = (uint32_t) a_v->plost;
			l_plen += l_mlen;
			}

		l_in.pathlen = l_plen;
		}
	else	{
		memcpy(l_all, "(the file)", 10);
		l_plen = 10;
		}

	if ( a_len > sizeof(l_all) - l_plen )		/* never: TXT is a CFG$TEXT or the buffer of a check */
		{
		l_in.more += a_len - (sizeof(l_all) - l_plen);
		a_len = (uint32_t) (sizeof(l_all) - l_plen);
		}

	if ( a_txt && a_len )
		memcpy(l_all + l_plen, a_txt, a_len);

	for ( uint32_t i = 0; a_txt && (i < a_ncut) && (l_in.ncut < $ARRSZ(l_in.cut)) && (a_cut[i].beg + a_cut[i].len <= a_len); i++ )
		{
		l_in.cut[l_in.ncut] = a_cut[i];
		l_in.cut[l_in.ncut++].beg += l_plen;
		}

	l_in.len = l_plen + a_len;

	if ( a_txt && a_hasval )
		{
		l_in.hasval = 1;
		l_in.vbeg = l_plen + a_vbeg;
		l_in.vlen = a_vlen;
		}

	/*
	** A setting of a CFG$M_FALLBACK entry: not an error but a warning, and the user is told what
	** comes of it - the tail survives a cut (CFG$$RECORD puts the mark before it).
	*/
	if ( a_v->soft && ($SEV(a_sts) == STS$K_ERROR) )
		{
		l_in.sfx = s_sfx;
		l_in.sfxlen = (uint32_t) (sizeof(s_sfx) - 1);
		a_sts = (a_sts & ~0x7U) | STS$K_WARN;
		l_in.sts = a_sts;
		a_v->nsoft++;
		}

	/* The root (or a node the program made) has no position: the beginning of its file */
	if ( !l_in.line )
		l_in.line = l_in.col = 1;

	if ( !a_v->tree->mute )
		cfg$$record(a_v->tree, &l_in);

	a_v->ndiag++;

	if ( ($SEV(a_sts) == STS$K_ERROR) || ($SEV(a_sts) == STS$K_FATAL) )
		a_v->nerrors++;
}

/*
**  DESCRIPTION: Record a diagnostic at a node with the text of a CFG$TEXT (S_DIAGX).
**
**  INPUTS:
**	a_v:	the validation
**	a_sts:	condition value
**	a_n:	the node it is about
**	a_t:	the text after the path (what did not fit in it is counted in MORE), or NULL
*/
static void	s_diag	(
		CFG$VAL		*a_v,
		unsigned	a_sts,
		CFG$NODE	*a_n,
		CFG$TEXT	*a_t
			)
{
	if ( a_t && a_t->nomem )
		a_v->nomem = 1;

	if ( a_t )
		s_diagx(a_v, a_sts, a_n, a_t->buf, a_t->len, a_t->more, a_t->cut, a_t->ncut, a_t->hasval, a_t->vbeg, a_t->vlen);
	else	s_diagx(a_v, a_sts, a_n, NULL, 0, 0, NULL, 0, 0, 0, 0);
}



/*
**  DESCRIPTION: Append octets to the path, which grows as needed: nothing of it is cut here (a long
**		one is shortened in the middle, marked, when a diagnostic shows it - S_DIAGX).  A
**		failed realloc counts the octets in PLOST (the diagnostic tells them) and makes
**		CFG$VALIDATE return CFG$_NOMEM.
*/
static void	s_pathadd	(
		CFG$VAL		*a_v,
	const	char		*a_str,
		uint32_t	a_len
			)
{
char		*l_new;
uint32_t	l_size = a_v->psize;

	/* Once a part is lost, the rest of this path goes with it: the gap is at its end (S_DIAGX) */
	if ( a_v->plost )
		{
		a_v->plost += a_len;
		return;
		}

	if ( a_v->plen + a_len + 1 > l_size )
		{
		while ( l_size < a_v->plen + a_len + 1 )
			l_size = l_size ? l_size * 2 : CFG$K_PATHINI;

		if ( !(l_new = realloc(a_v->path, l_size)) )
			{
			a_v->plost += a_len;
			a_v->nomem = 1;
			return;
			}

		a_v->path = l_new;
		a_v->psize = l_size;
		}

	memcpy(a_v->path + a_v->plen, a_str, a_len);
	a_v->plen += a_len;
	a_v->path[a_v->plen] = '\0';
}



/*
**  DESCRIPTION: The value of the key of a list element into the path when CFG$$TEXT_FLAT has no
**		memory for it: made on the stack - a string in quotes, escaped as CFG$$FORMAT_STRING
**		escapes it, a number as the writer makes it - its form kept (CFG$$INT_TEXT,
**		CFG$$FLOAT_TEXT): the same path as with the heap; a boolean as in a file.
**		Nothing of the key is lost; CFG$VALIDATE returns CFG$_NOMEM.
*/
static void	s_pathkey	(
		CFG$VAL		*a_v,
		CFG$NODE	*a_k
			)
{
char		l_num[CFG$K_INTTXT];			/* the bigger of CFG$K_INTTXT, CFG$K_FLTTXT	*/

	a_v->nomem = 1;

	switch ( a_k->type )
		{
		case	CFG$K_TYPE_STRING:			/* escaped as CFG$$FORMAT_STRING does it	*/
			{
			char		l_esc[256];
			uint32_t	l_el = 0;

			s_pathadd(a_v, "\"", 1);

			for ( uint32_t i = 0; i < a_k->v.s.len; i++ )
				{
				l_el += cfg$$escape_char((unsigned char) a_k->v.s.ptr[i], l_esc + l_el);

				if ( l_el > sizeof(l_esc) - 4 )
					{
					s_pathadd(a_v, l_esc, l_el);
					l_el = 0;
					}
				}

			s_pathadd(a_v, l_esc, l_el);
			s_pathadd(a_v, "\"", 1);
			break;
			}

		case	CFG$K_TYPE_BOOL:
			s_pathadd(a_v, a_k->v.b ? "true" : "false", a_k->v.b ? 4 : 5);
			break;

		case	CFG$K_TYPE_FLOAT:			/* as the writer makes it, on the stack	*/
			s_pathadd(a_v, l_num, cfg$$float_text(a_k->v.f, l_num));
			break;

		default:				/* an integer in the form it was written in	*/
			s_pathadd(a_v, l_num, cfg$$int_text(a_k, l_num));
		}
}



/*
**  DESCRIPTION: Begin a step of the path ("a", ".b", ".[2]", ".[id=9]" - the rest of a step of a
**		list S_SEQ appends); give the old state back for S_POP.
*/
static CFG$PMARK	s_push	(
		CFG$VAL		*a_v,
	const	char		*a_step,
		uint32_t	a_len
			)
{
CFG$PMARK	l_old = { a_v->plen, a_v->plost };

	if ( a_v->plen || a_v->plost )
		s_pathadd(a_v, ".", 1);

	s_pathadd(a_v, a_step, a_len);

	return	l_old;
}

static void	s_pop	(
		CFG$VAL		*a_v,
		CFG$PMARK	a_old
			)
{
	a_v->plen = a_old.plen;
	a_v->plost = a_old.plost;

	if ( a_v->path )
		a_v->path[a_v->plen] = '\0';
}



/*
**  DESCRIPTION: The entry of a table for a setting name: by name (with regard to the case rule of
**		the tree), else the "*" entry, else none.
**
**  RETURNS:
**	the entry, NULL
*/
const CFG$SCHEMA *	cfg$$schema_entry	(
	const	CFG$SCHEMA	*a_table,
		CFG$TREE	*a_tree,
	const	char		*a_name,
		uint32_t	a_len
			)
{
const	CFG$SCHEMA	*l_any = NULL;

	for ( ; a_table && a_table->name; a_table++ )
		{
		if ( (a_table->name[0] == '*') && !a_table->name[1] )
			l_any = a_table;
		else if ( !cfg$$namecmp(a_tree, a_table->name, (uint32_t) strlen(a_table->name), a_name, a_len) )
			return	a_table;
		}

	return	l_any;
}



/*
**  DESCRIPTION: The key of the elements of a list by its element entry: the name of the setting
**		flagged CFG$M_KEY in a group element.
**
**  RETURNS:
**	the name, NULL - no key
*/
const char *	cfg$$schema_key	(
	const	CFG$SCHEMA	*a_elem
			)
{
	if ( !a_elem || (a_elem->type != CFG$K_TYPE_GROUP) )
		return	NULL;

	for ( const CFG$SCHEMA *l_e = a_elem->sub; l_e && l_e->name; l_e++ )
		if ( l_e->flags & CFG$M_KEY )
			return	l_e->name;

	return	NULL;
}



/*
**  DESCRIPTION: Is the schema itself sound?  Programmer's errors are found before any file is
**		blamed, and each one is told: a diagnostic CFG$_SCHEMAENT names the entry by its path
**		in the schema ("ports.[].speed", an element of a list or an array is "[]") and the
**		reason, with the numbers that make it wrong (TheWorks 50-18).
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_BADSCHEMA, CFG$_NOMEM
*/
typedef	struct cfg_seen_t {
	CFG$TREE	*tree;				/* where the diagnostic goes			*/
	const	CFG$SCHEMA	**ent;			/* entries checked already, with		*/
	uint8_t		*inlist;			/* whether as an element of a list		*/
	uint32_t	n,
			max;
	unsigned	sts;				/* CFG$_NOMEM once a growth failed		*/
	const	char	*step[CFG$K_MAXSDEPTH + 1];	/* the path to the entry being checked: a name,	*/
							/* or "[]" for the element of a list, an array	*/
} CFG$SEEN;

static const char *	s_typename	(uint32_t a_type);

/*
**  DESCRIPTION: Add to the text of a diagnostic of the schema; what does not fit is counted, the
**		record marks it "... (N more octets)" (CFG$$RECORD).
*/
static void	s_sput	(
		char		*a_buf,
		uint32_t	*a_len,
		size_t		*a_more,
	const	char		*a_fmt,
			...
			)
{
va_list		l_ap;
int		l_n;
uint32_t	l_room = CFG$K_MAXDIAGTXT - *a_len;

	va_start(l_ap, a_fmt);
	l_n = vsnprintf(a_buf + *a_len, l_room, a_fmt, l_ap);
	va_end(l_ap);

	if ( l_n < 0 )					/* an encoding error: nothing is added (the	*/
		return;					/* formats here are plain - never happens)	*/

	if ( (uint32_t) l_n < l_room )
		{
		*a_len += (uint32_t) l_n;
		return;
		}

	*a_more += (uint32_t) l_n - (l_room - 1);
	*a_len = CFG$K_MAXDIAGTXT - 1;
}

/*
**  DESCRIPTION: Tell a wrong entry of the schema: its path (the steps 1..A_DEPTH) and the reason.
**
**  INPUTS:
**	a_seen:		the path in STEP, the tree for the diagnostic
**	a_depth:	the depth of the wrong entry
**	a_fmt, ...:	the reason (printf)
**
**  RETURNS:
**	CFG$_BADSCHEMA
*/
static unsigned	s_badent	(
		CFG$SEEN	*a_seen,
		int		a_depth,
	const	char		*a_fmt,
			...
			)
{
char		l_txt[CFG$K_MAXDIAGTXT], l_why[CFG$K_MAXDIAGTXT];
uint32_t	l_len = 0;
size_t		l_more = 0;
va_list		l_ap;
int		l_n;
CFG$ERRIN	l_in = { .sts = CFG$_SCHEMAENT };

	if ( a_depth < 1 )
		s_sput(l_txt, &l_len, &l_more, "(the root)");

	for ( int i = 1; i <= a_depth; i++ )
		s_sput(l_txt, &l_len, &l_more, "%s%s", (i > 1) ? "." : "", a_seen->step[i] ? a_seen->step[i] : "(no name)");

	va_start(l_ap, a_fmt);
	l_n = vsnprintf(l_why, sizeof(l_why), a_fmt, l_ap);
	va_end(l_ap);

	if ( l_n < 0 )
		s_sput(l_txt, &l_len, &l_more, ": (the reason could not be formatted)");
	else	{
		s_sput(l_txt, &l_len, &l_more, ": %s", l_why);

		if ( (size_t) l_n >= sizeof(l_why) )	/* the reason itself cut: counted too		*/
			l_more += (size_t) l_n - (sizeof(l_why) - 1);
		}

	l_in.text = l_txt;
	l_in.len = l_len;
	l_in.more = l_more;
	cfg$$record(a_seen->tree, &l_in);

	return	CFG$_BADSCHEMA;
}

static unsigned	s_sound	(
	const	CFG$SCHEMA	*a_e,
	const	char		*a_step,
		int		a_inlist,
		int		a_depth,
		CFG$SEEN	*a_seen
			)
{
const	CFG$SCHEMA	*l_key = NULL;

	a_seen->step[a_depth] = a_step;			/* the depth is never over CFG$K_MAXSDEPTH	*/

	if ( a_depth >= CFG$K_MAXSDEPTH )
		return	s_badent(a_seen, a_depth, "the schema is %d levels deep or deeper", CFG$K_MAXSDEPTH);

	/*
	** Every entry is checked once (for each of the two roles - in a list or not, a key is
	** valid only in the first): a schema that refers to itself, a menu of menus, takes as
	** long as its table is big, not as long as the number of its paths.
	*/
	for ( uint32_t i = 0; i < a_seen->n; i++ )
		if ( (a_seen->ent[i] == a_e) && (a_seen->inlist[i] == (uint8_t) !!a_inlist) )
			return	STS$K_SUCCESS;

	if ( a_seen->n == a_seen->max )
		{
		uint32_t	l_max = a_seen->max ? a_seen->max * 2 : 64;
		const	CFG$SCHEMA	**l_e = realloc(a_seen->ent, l_max * sizeof(*l_e));
		uint8_t		*l_l;

		if ( l_e )
			a_seen->ent = l_e;

		if ( !l_e || !(l_l = realloc(a_seen->inlist, l_max)) )
			return	a_seen->sts = CFG$_NOMEM;

		a_seen->inlist = l_l;
		a_seen->max = l_max;
		}

	a_seen->ent[a_seen->n] = a_e;
	a_seen->inlist[a_seen->n++] = (uint8_t) !!a_inlist;

	if ( !$ISSCALARTYPE(a_e->type) && (a_e->type != CFG$K_TYPE_GROUP) && (a_e->type != CFG$K_TYPE_LIST) && (a_e->type != CFG$K_TYPE_ARRAY) )
		return	s_badent(a_seen, a_depth, "type %u is not a type of a setting (CFG$K_TYPE_*)", a_e->type);

	if ( (a_e->type == CFG$K_TYPE_KWD) && !a_e->kwd )
		return	s_badent(a_seen, a_depth, "a keyword without the table of its words (KWD is NULL)");

	/* A default stands in for a bad value of a scalar - not for a group, a list or the key of an element */
	if ( (a_e->flags & CFG$M_FALLBACK) && !$ISSCALARTYPE(a_e->type) )
		return	s_badent(a_seen, a_depth, "CFG$M_FALLBACK on %s, it is for a scalar only", s_typename(a_e->type));

	if ( (a_e->flags & CFG$M_FALLBACK) && (a_e->flags & CFG$M_KEY) )
		return	s_badent(a_seen, a_depth, "CFG$M_FALLBACK on the key of a list element, a key has no default");

	if ( ((a_e->flags & CFG$M_RANGE) || (a_e->flags & CFG$M_LENGTH) || (a_e->flags & CFG$M_COUNT)) && (a_e->min > a_e->max)
		&& !((a_e->type == CFG$K_TYPE_FLOAT) && (a_e->flags & CFG$M_RANGE)) )
		{
		char	l_fl[48] = "";				/* the flags that use MIN, MAX			*/

		if ( a_e->flags & CFG$M_RANGE )
			strcat(l_fl, "CFG$M_RANGE");

		if ( a_e->flags & CFG$M_LENGTH )
			strcat(l_fl, l_fl[0] ? ", CFG$M_LENGTH" : "CFG$M_LENGTH");

		if ( a_e->flags & CFG$M_COUNT )
			strcat(l_fl, l_fl[0] ? ", CFG$M_COUNT" : "CFG$M_COUNT");

		return	s_badent(a_seen, a_depth, "MIN %lld is greater than MAX %lld (%s)", (long long) a_e->min, (long long) a_e->max, l_fl);
		}

	/* The bounds of a float: finite numbers (an infinity or a NaN cannot be told, nor compared) */
	if ( (a_e->type == CFG$K_TYPE_FLOAT) && (a_e->flags & CFG$M_RANGE) )
		{
		if ( !isfinite(a_e->fmin) || !isfinite(a_e->fmax) )
			return	s_badent(a_seen, a_depth, "a float range with a bound not finite: FMIN %g, FMAX %g", a_e->fmin, a_e->fmax);

		if ( a_e->fmin > a_e->fmax )
			return	s_badent(a_seen, a_depth, "FMIN %g is greater than FMAX %g", a_e->fmin, a_e->fmax);
		}

	if ( (a_e->type == CFG$K_TYPE_LIST) || (a_e->type == CFG$K_TYPE_ARRAY) )
		{
		/* One entry for the elements; of an array - a scalar */
		if ( !a_e->sub )
			return	s_badent(a_seen, a_depth, "%s without the entry for its elements (SUB is NULL)", s_typename(a_e->type));

		if ( (a_e->type == CFG$K_TYPE_ARRAY) && !$ISSCALARTYPE(a_e->sub->type) )
			return	s_badent(a_seen, a_depth, "an array of elements of type %u (%s), an array holds scalars only", a_e->sub->type,
				s_typename(a_e->sub->type));

		return	s_sound(a_e->sub, "[]", a_e->type == CFG$K_TYPE_LIST, a_depth + 1, a_seen);
		}

	if ( a_e->type != CFG$K_TYPE_GROUP )
		return	STS$K_SUCCESS;

	for ( const CFG$SCHEMA *l_s = a_e->sub; l_s && l_s->name; l_s++ )
		{
		/* A key: a scalar of a group that is an element of a list, only one */
		if ( l_s->flags & CFG$M_KEY )
			{
			a_seen->step[a_depth + 1] = l_s->name;	/* A_DEPTH is under CFG$K_MAXSDEPTH here	*/

			if ( !a_inlist )
				return	s_badent(a_seen, a_depth + 1, "a key (CFG$M_KEY) out of an element of a list");

			if ( !$ISSCALARTYPE(l_s->type) )
				return	s_badent(a_seen, a_depth + 1, "a key of type %u (%s), a key is a scalar", l_s->type, s_typename(l_s->type));

			if ( l_key )
				return	s_badent(a_seen, a_depth + 1, "a second key of the element, the first is '%s'", l_key->name);

			if ( (l_s->name[0] == '*') && !l_s->name[1] )
				return	s_badent(a_seen, a_depth + 1, "a key named '*' (any other setting), a key has its own name");

			l_key = l_s;
			}

		if ( !(1 & s_sound(l_s, l_s->name, 0, a_depth + 1, a_seen)) )
			return	(a_seen->sts == CFG$_NOMEM) ? CFG$_NOMEM : CFG$_BADSCHEMA;
		}

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: Name of a type for a diagnostic.
*/
static const char *	s_typename	(
		uint32_t	a_type
			)
{
	switch ( a_type )
		{
		case CFG$K_TYPE_GROUP:	return	"a group";
		case CFG$K_TYPE_LIST:	return	"a list";
		case CFG$K_TYPE_ARRAY:	return	"an array";
		case CFG$K_TYPE_INT:	return	"an integer";
		case CFG$K_TYPE_INT64:	return	"a 64-bit integer";
		case CFG$K_TYPE_FLOAT:	return	"a float";
		case CFG$K_TYPE_BOOL:	return	"a boolean";
		case CFG$K_TYPE_STRING:	return	"a string";
		case CFG$K_TYPE_KWD:	return	"a keyword";
		case CFG$K_TYPE_IPV4:	return	"an IPv4 address";
		case CFG$K_TYPE_IPV6:	return	"an IPv6 address";
		case CFG$K_TYPE_IPADDR:	return	"an IP address";
		case CFG$K_TYPE_MAC:	return	"a MAC address";
		}

	return	"?";
}



/*
**  DESCRIPTION: Does a node have the type an entry asks for?
*/
static int	s_typeok	(
		CFG$NODE		*a_n,
	const	CFG$SCHEMA		*a_e
			)
{
	switch ( a_e->type )
		{
		case CFG$K_TYPE_INT:	return	$ISINTEGER(a_n->type) && (a_n->v.i >= INT32_MIN) && (a_n->v.i <= INT32_MAX);
		case CFG$K_TYPE_INT64:	return	$ISINTEGER(a_n->type);
		case CFG$K_TYPE_FLOAT:	return	(a_n->type == CFG$K_TYPE_FLOAT) || $ISINTEGER(a_n->type);
		}

	if ( $ISSTRTYPE(a_e->type) )
		return	a_n->type == CFG$K_TYPE_STRING;

	return	a_n->type == a_e->type;
}



/*
**  DESCRIPTION: Is a string a MAC address: six pairs of hex digits, ':' or '-' between them?
*/
static int	s_ismac	(
	const	char		*a_s,
		uint32_t	a_len
			)
{
size_t	l_pos;

	return	(1 & $SCAN_FAO("!%M", a_s, a_len, &l_pos, NULL));
}



/*
**  DESCRIPTION: Is a string an address of the kind?
*/
static int	s_isaddr	(
		uint32_t	a_type,
	const	char		*a_s,
		uint32_t	a_len
			)
{
size_t	l_pos;

	if ( a_type == CFG$K_TYPE_MAC )
		return	s_ismac(a_s, a_len);

	if ( (a_type != CFG$K_TYPE_IPV6) && (1 & $SCAN_FAO("!%I", a_s, a_len, &l_pos, NULL)) )
		return	1;

	if ( (a_type != CFG$K_TYPE_IPV4) && (1 & $SCAN_FAO("!%6", a_s, a_len, &l_pos, NULL)) )
		return	1;

	return	0;
}



static void	s_group	(CFG$VAL *a_v, CFG$NODE *a_n, const CFG$SCHEMA *a_e);
static void	s_seq	(CFG$VAL *a_v, CFG$NODE *a_n, const CFG$SCHEMA *a_e);



/*
**  DESCRIPTION: The end of the checks of a node: a bad value of a CFG$M_FALLBACK entry marks the
**		node (CFG$GET_* gives CFG$_FALLBACK for it, the program takes its default).
*/
static void	s_fallen	(
		CFG$VAL		*a_v,
		CFG$NODE	*a_n
			)
{
	if ( a_v->nsoft )
		a_n->flags |= CFG$M_FALLEN;

	a_v->soft = 0;
	a_v->nsoft = 0;
}



/*
**  DESCRIPTION: Forget what an earlier validation found bad: every node of the tree, below A_N.
*/
static void	s_unfall	(
		CFG$NODE	*a_n
			)
{
	a_n->flags &= ~CFG$M_FALLEN;

	for ( CFG$NODE *l_c = a_n->child; l_c; l_c = l_c->next )	/* As deep as S_NODE goes */
		s_unfall(l_c);
}



/*
**  DESCRIPTION: Check one node against its entry.
*/
static void	s_node	(
		CFG$VAL		*a_v,
		CFG$NODE	*a_n,
	const	CFG$SCHEMA	*a_e
			)
{
CFG$TEXT	l_t = { .len = 0 };
uint32_t	l_mlen = 0, l_errs = a_v->hasbase ? a_v->base : a_v->nerrors;
unsigned	l_sts;

	a_v->hasbase = 0;			/* for this node only				*/

	if ( a_e->flags & CFG$M_DEPRECATED )
		s_diag(a_v, CFG$_DEPRECATED, a_n, NULL);

	/* A scalar of a CFG$M_FALLBACK entry (S_SOUND): its errors are warnings, see S_DIAG */
	a_v->soft = !!(a_e->flags & CFG$M_FALLBACK);
	a_v->nsoft = 0;

	if ( !s_typeok(a_n, a_e) )
		{
		s_adds(&l_t, ": ");
		s_adds(&l_t, s_typename(a_e->type));
		s_adds(&l_t, " expected, found ");
		s_adds(&l_t, (($ISINTEGER(a_n->type)) && (a_e->type == CFG$K_TYPE_INT)) ? "a 64-bit integer" : s_typename(a_n->type));
		s_diag(a_v, CFG$_VTYPE, a_n, &l_t);
		s_fallen(a_v, a_n);
		return;					/* not looked into				*/
		}

	/* Integers and floats: the range */
	if ( (a_e->flags & CFG$M_RANGE) && $ISINTEGER(a_e->type) && ((a_n->v.i < a_e->min) || (a_n->v.i > a_e->max)) )
		{
		s_adds(&l_t, " = ");
		s_addvalue(&l_t, a_n, 1);
		s_adds(&l_t, ", allowed ");
		s_addnum(&l_t, a_e->min);
		s_adds(&l_t, "..");
		s_addnum(&l_t, a_e->max);
		s_diag(a_v, CFG$_RANGE, a_n, &l_t);
		}

	if ( (a_e->flags & CFG$M_RANGE) && (a_e->type == CFG$K_TYPE_FLOAT) )
		{
		double	l_f = (a_n->type == CFG$K_TYPE_FLOAT) ? a_n->v.f : (double) a_n->v.i;

		if ( (l_f < a_e->fmin) || (l_f > a_e->fmax) )
			{
			s_adds(&l_t, " = ");
			s_addvalue(&l_t, a_n, 1);
			s_adds(&l_t, ", allowed ");
			s_addfloat(&l_t, a_e->fmin);
			s_adds(&l_t, "..");
			s_addfloat(&l_t, a_e->fmax);
			s_diag(a_v, CFG$_RANGE, a_n, &l_t);
			}
		}

	/* Strings: the length, the keywords, the addresses */
	if ( $ISSTRTYPE(a_e->type) )
		{
		if ( (a_e->flags & CFG$M_LENGTH) && (((int64_t) a_n->v.s.len < a_e->min) || ((int64_t) a_n->v.s.len > a_e->max)) )
			{
			s_adds(&l_t, " = ");
			s_addvalue(&l_t, a_n, 1);
			s_adds(&l_t, " is ");
			s_addnum(&l_t, a_n->v.s.len);
			s_adds(&l_t, " long, allowed ");
			s_addnum(&l_t, a_e->min);
			s_adds(&l_t, "..");
			s_addnum(&l_t, a_e->max);
			s_diag(a_v, CFG$_LENGTH, a_n, &l_t);
			$TEXTRESET(&l_t);
			}

		if ( a_e->type == CFG$K_TYPE_KWD )
			{
			const	CFG$KEYWORD	*l_k;

			for ( l_k = a_e->kwd; l_k->name; l_k++ )
				if ( (strlen(l_k->name) == a_n->v.s.len) && ((a_e->flags & CFG$M_CASEKWD)
					? !memcmp(l_k->name, a_n->v.s.ptr, a_n->v.s.len) : !strncasecmp(l_k->name, a_n->v.s.ptr, a_n->v.s.len)) )
					break;

			if ( !l_k->name )
				{
				s_adds(&l_t, " = ");
				s_addvalue(&l_t, a_n, 1);
				s_adds(&l_t, ", allowed:");

				for ( l_k = a_e->kwd; l_k->name; l_k++ )
					{
					s_adds(&l_t, (l_k == a_e->kwd) ? " " : ", ");
					s_adds(&l_t, l_k->name);
					}

				s_diag(a_v, CFG$_BADKWD, a_n, &l_t);
				}
			}

		if ( (a_e->type >= CFG$K_TYPE_IPV4) && (a_e->type <= CFG$K_TYPE_MAC) && !s_isaddr(a_e->type, a_n->v.s.ptr, a_n->v.s.len) )
			{
			s_adds(&l_t, " = ");
			s_addvalue(&l_t, a_n, 1);
			s_adds(&l_t, " is not ");
			s_adds(&l_t, s_typename(a_e->type));
			s_diag(a_v, CFG$_BADADDR, a_n, &l_t);
			}
		}

	/* Containers: what is inside */
	if ( a_e->type == CFG$K_TYPE_GROUP )
		s_group(a_v, a_n, a_e);
	else if ( (a_e->type == CFG$K_TYPE_LIST) || (a_e->type == CFG$K_TYPE_ARRAY) )
		s_seq(a_v, a_n, a_e);

	/*
	** The program's own check, last: it sees a node that passed the rest, its inside too - but for the
	** values of CFG$M_FALLBACK settings found bad, which are warnings: the routine of a group must test
	** the low bit of what CFG$GET_* gives (CFG$_FALLBACK - take the default, not the value).
	*/
	if ( a_e->check && (a_v->nerrors == l_errs) && !a_v->nsoft )
		{
		/* The buffer is in CFG$VAL, not on the stack of this (recursive) routine: the check comes
		** after the inside of the node, nothing else uses it meanwhile */
		char	*l_m = a_v->chk;
		size_t	l_more = 0;

		l_mlen = 0;
		l_sts = a_e->check(a_n, a_v->arg, l_m + 2, CFG$K_CHECKSZ, &l_mlen);

		/* A FATAL status of the check routine refuses the file even for a CFG$M_FALLBACK entry */
		if ( $SEV(l_sts) == STS$K_FATAL )
			a_v->soft = 0;

		if ( !(1 & l_sts) )
			{
			/* A text longer than the buffer: the routine told its whole length - counted */
			if ( l_mlen > CFG$K_CHECKSZ )
				{
				l_more = l_mlen - CFG$K_CHECKSZ;
				l_mlen = CFG$K_CHECKSZ;
				}

			l_m[0] = ':';
			l_m[1] = ' ';
			s_diagx(a_v, CFG$_CHECK, a_n, l_m, 2 + l_mlen, l_more, NULL, 0, 0, 0, 0);
			}
		}

	s_fallen(a_v, a_n);
}



/*
**  DESCRIPTION: The settings of a group against the table of its entry.
*/
static void	s_group	(
		CFG$VAL		*a_v,
		CFG$NODE	*a_n,
	const	CFG$SCHEMA	*a_e
			)
{
const	CFG$SCHEMA	*l_s;
CFG$NODE		*l_c;
CFG$PMARK		l_old;

	for ( l_c = a_n->child; l_c; l_c = l_c->next )
		{
		if ( !$ISLIVE(l_c) )
			continue;

		l_old = s_push(a_v, l_c->name, l_c->namelen);

		if ( (l_s = cfg$$schema_entry(a_e->sub, a_v->tree, l_c->name, l_c->namelen)) )
			s_node(a_v, l_c, l_s);
		else if ( !(a_e->flags & CFG$M_OPEN) )
			s_diag(a_v, CFG$_UNKNOWN, l_c, NULL);

		s_pop(a_v, l_old);
		}

	/* What must be there */
	for ( l_s = a_e->sub; l_s && l_s->name; l_s++ )
		if ( (l_s->flags & (CFG$M_REQUIRED | CFG$M_KEY)) && !((l_s->name[0] == '*') && !l_s->name[1])
			&& !cfg$$find(a_n, l_s->name, (uint32_t) strlen(l_s->name)) )
			{
			l_old = s_push(a_v, l_s->name, (uint32_t) strlen(l_s->name));
			s_diag(a_v, CFG$_REQUIRED, a_n, NULL);
			s_pop(a_v, l_old);
			}
}



/*
**  DESCRIPTION: The elements of a list or an array against the entry for them; the count; the
**		uniqueness of a key.
*/
static void	s_seq	(
		CFG$VAL		*a_v,
		CFG$NODE	*a_n,
	const	CFG$SCHEMA	*a_e
			)
{
const	char	*l_key = (a_e->type == CFG$K_TYPE_LIST) ? cfg$$schema_key(a_e->sub) : NULL;
uint32_t	l_klen = l_key ? (uint32_t) strlen(l_key) : 0, l_i = 0;
CFG$PMARK	l_old;
CFG$NODE	*l_c, *l_k, *l_d, *l_j;
CFG$TEXT	l_t = { .len = 0 };

	if ( (a_e->flags & CFG$M_COUNT) && (((int64_t) a_n->count < a_e->min) || ((int64_t) a_n->count > a_e->max)) )
		{
		s_adds(&l_t, " has ");
		s_addnum(&l_t, a_n->count);
		s_adds(&l_t, ", allowed ");
		s_addnum(&l_t, a_e->min);
		s_adds(&l_t, "..");
		s_addnum(&l_t, a_e->max);
		s_diag(a_v, CFG$_COUNT, a_n, &l_t);
		}

	for ( l_c = a_n->child; l_c; l_c = l_c->next )
		{
		if ( !$ISLIVE(l_c) )
			continue;

		/* The step: [key=value] when the element has its key, else [n] - into the path, whole */
		l_old = s_push(a_v, "[", 1);

		if ( l_key && (l_c->type == CFG$K_TYPE_GROUP) && (l_k = cfg$$find(l_c, l_key, l_klen))
			&& (l_k->type >= CFG$K_TYPE_INT) && (l_k->type <= CFG$K_TYPE_STRING) )
			{
			char		*l_kt;
			uint32_t	l_ktl;

			s_pathadd(a_v, l_key, l_klen);
			s_pathadd(a_v, "=", 1);

			if ( 1 & cfg$$text_flat(l_k, 0, &l_kt, &l_ktl) )
				{
				s_pathadd(a_v, l_kt, l_ktl);
				free(l_kt);
				}
			else	s_pathkey(a_v, l_k);		/* no memory: the key without the heap	*/
			}
		else	{
			char		l_num[16];
			fao_desc_t	l_dsc = $FAO_DESC(l_num);
			unsigned short	l_nl = 0;

			$FAO("!UL", &l_nl, &l_dsc, l_i);
			s_pathadd(a_v, l_num, l_nl);
			}

		s_pathadd(a_v, "]", 1);

		/* The key first: an element with a key seen before is not offered to the check routine */
		a_v->base = a_v->nerrors;

		/* A key seen before in this list */
		if ( l_key && (l_c->type == CFG$K_TYPE_GROUP) && (l_k = cfg$$find(l_c, l_key, l_klen)) && $ISSCALARTYPE(l_k->type) )
			for ( l_d = a_n->child; l_d && (l_d != l_c); l_d = l_d->next )
				if ( $ISLIVE(l_d) && (l_d->type == CFG$K_TYPE_GROUP) && (l_j = cfg$$find(l_d, l_key, l_klen)) && $ISSCALARTYPE(l_j->type)
					&& (l_j->type == l_k->type || ($ISINTEGER(l_j->type) && $ISINTEGER(l_k->type)))
					&& ($ISINTEGER(l_k->type) ? (l_j->v.i == l_k->v.i)
					: (l_k->type == CFG$K_TYPE_STRING) ? ((l_j->v.s.len == l_k->v.s.len) && !memcmp(l_j->v.s.ptr, l_k->v.s.ptr, l_k->v.s.len))
					: (l_k->type == CFG$K_TYPE_BOOL) ? (!l_j->v.b == !l_k->v.b)
					: !memcmp(&l_j->v.f, &l_k->v.f, sizeof(double))) )
					{
					CFG$TEXT	l_m = { .len = 0 };

					if ( !l_d->line )
						s_adds(&l_m, ", the same as an element added by the program");
					else	{
						s_adds(&l_m, ", the same as line ");
						s_addnum(&l_m, l_d->line);

						/* The other one came from another file */
						if ( l_d->srcno != l_c->srcno )
							{
							s_adds(&l_m, " of ");
							s_adds(&l_m, a_v->tree->src[l_d->srcno]->path);
							}
						}
					s_diag(a_v, CFG$_DUPKEY, l_c, &l_m);
					break;
					}

		a_v->hasbase = 1;
		s_node(a_v, l_c, a_e->sub);
		s_pop(a_v, l_old);
		l_i++;
		}
}



/*
**  DESCRIPTION: Validate a tree by a schema.
**
**  INPUTS:
**	a_tree:		the tree; the record of its diagnostics is started afresh
**	a_schema:	the table of the settings of the root group, ended by a NULL name
**	a_arg:		passed to the check routines of the schema
**
**  OUTPUTS:
**	a_nerr:		number of diagnostics (errors and warnings); may be NULL - CFG$DIAGCOUNT tells
**			them apart
**
**  RETURNS:
**	STS$K_SUCCESS	- the tree matches (there may be DEPRECATED warnings, and bad values of
**			  CFG$M_FALLBACK settings told as warnings: CFG$GET_* gives CFG$_FALLBACK
**			  for them, the program takes its default);
**	CFG$_INVALID	- it does not: the diagnostics are in the tree, for CFG$PUTERRS;
**	CFG$_BADSCHEMA	- the schema itself is wrong (a programmer's error);
**	CFG$_NOMEM	- no memory (for the path of a diagnostic too: its lost octets are counted in it);
**	CFG$_BROKEN, CFG$_BADARG
*/
unsigned	cfg$validate	(
		CFG$TREE	*a_tree,
	const	CFG$SCHEMA	*a_schema,
		void		*a_arg,
		uint32_t	*a_nerr
			)
{
CFG$VAL		*l_v;
CFG$SCHEMA	l_root;
CFG$SEEN	l_seen = { .tree = a_tree, .sts = STS$K_SUCCESS };
unsigned	l_sts;

	if ( !a_tree || !a_schema )
		return	CFG$_BADARG;

	if ( a_tree->broken )
		return	CFG$_BROKEN;

	/* The root is a group whose table is the schema */
	memset(&l_root, 0, sizeof(l_root));
	l_root.name = "";
	l_root.type = CFG$K_TYPE_GROUP;
	l_root.sub = a_schema;

	/* The record starts afresh before the schema is checked: a wrong entry goes into it (SCHEMAENT) */
	cfg$$errclear(a_tree, 0);
	a_tree->ndropped = 0;
	a_tree->ndroperrs = 0;

	l_sts = s_sound(&l_root, "", 0, 0, &l_seen);
	free(l_seen.ent);
	free(l_seen.inlist);

	if ( !(1 & l_sts) )
		{
		if ( a_nerr )				/* BADSCHEMA: the one SCHEMAENT; NOMEM: none	*/
			*a_nerr = a_tree->nerr + a_tree->ndropped;

		return	l_sts;
		}

	if ( !(l_v = calloc(1, sizeof(CFG$VAL))) )
		return	CFG$_NOMEM;

	l_v->tree = a_tree;
	l_v->arg = a_arg;

	s_unfall(a_tree->root);
	s_group(l_v, a_tree->root, &l_root);

	if ( a_nerr )
		*a_nerr = l_v->ndiag;

	l_sts = l_v->nomem ? CFG$_NOMEM : l_v->nerrors ? CFG$_INVALID : STS$K_SUCCESS;
	free(l_v->path);
	free(l_v);

	return	l_sts;
}
