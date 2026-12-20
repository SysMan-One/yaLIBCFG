#define	__MODULE__	"CFG_MSG"
#define	__IDENT__	"X.01-07"
#define	__REV__		"1.7.0"
#define	__FAC__		"CFG"

/*
**++
**
**  FACILITY:	yaLIBCFG - configuration trees in the libconfig syntax
**
**  MODULE:	cfg_msg.c
**
**  ABSTRACT:	The message catalogue of the CFG facility; the record of the diagnostics of a
**		parse in the tree and their output.
**
**  DESCRIPTION: The library puts nothing out by itself.  A routine that meets an error in a
**		file records it in the tree (CFG$$ERROR) with the position and returns the
**		condition value; the caller decides whether to show the record (CFG$PUTERRS).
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
**		CFG$_SKIPPED; diagnostics muted during a skip; CFG$ERRCOUNT.
**
**	X.01-04		23-NOV-2026	RRL
**		CFG$_FALLBACK; CFG$DIAGCOUNT - the errors apart from the warnings; a full record gives
**		the place of its last warning to an error (S_SLOT).
**
**	X.01-06		07-DEC-2026	RRL
**		The detail of a diagnostic is kept up to CFG$K_MAXDIAGTXT octets (it was cut silently at
**		160 - TheWorks 50-11): longer ones, and the ones a failed malloc leaves in the record
**		itself, end in "... (N more octets)", a tail that must stay (" - the default is taken")
**		stays (CFG$$RECORD, S_PLAN).  CFG$DIAG_COUNT, CFG$DIAG_GET, CFG$DIAG_MESSAGE - the
**		diagnostics to the program (50-4); CFG$$ERRCLEAR; CFG$_NOMORE, CFG$_TRUNCATED.
**		After the critic: CFG$$CUTMID (a long path, a long file name - shortened in the middle,
**		marked); CFG$PUTERRS keeps the position at the end of a line with a long file name;
**		CFG$DIAG_MESSAGE reserves the mark by its real length, a buffer under CFG$K_MINDIAGBUF is
**		CFG$_BADARG.
**		After the second critic: CFG$CUT - every mark of a cut kept with the record; CFG$$ENDCUT -
**		the end cut (of the record, of CFG$DIAG_MESSAGE) never inside a mark, a mark it takes
**		counted by what it stood for, MORE the sum of the N of all marks (the fallback of the
**		record to INL too); CFG$DIAG_MESSAGE shortens a file name over CFG$K_DIAGFILE in the
**		middle (was: $FAO cut at 65535 octets, no mark).
**		After the third critic: CFG$DIAG_MESSAGE counts the file name in the room it needs only
**		when the name is put in the text (was: always - a name of some 65400 octets with
**		CFG$M_DIAG_NOPOS wrapped the size of the descriptor, the text cut with no mark); a size
**		over 65535 octets (never: the parts are bounded) is CFG$_BADARG.
**
**	X.01-07		20-DEC-2026	RRL
**		CFG$_SCHEMAENT: a wrong entry of the schema, its path and the reason (TheWorks 50-18).
**
**--
*/

#include	<stdlib.h>
#include	<string.h>
#include	<errno.h>

#include	"cfg_int.h"

/*
**  Positional messages take: the detail (length, address), the file (length, address), the
**  line and the column.  OPENIN, READERR, WRITERR take: the file (length, address), errno.
*/
#define	$CFGREC(a_sts, a_txt)	{ .sts = (int) (a_sts), .textl = (unsigned char) (sizeof(a_txt) - 1), .text = a_txt }
#define	$CFGPOS			", !AD line !UL column !UL"

static	const char	s_markfao[] = "... (!UL more octets)";
static	const char	s_midfao[] = "... (!UL more octets) ...";
static	const char	s_sevc[8] = { 'W', 'S', 'E', 'I', 'F', '?', '?', '?' };
static	const char	s_pos[] = $CFGPOS;

/*
**  CFG$PUTERRS: the part of a line of the log that is ours - the text of the message with the
**  detail, the file and the numbers.  $PUTMSG_FAO of StarLet has 2048 octets for the line, its
**  time, thread, place in the code and "%CFG-E-" included; past it the position at the end is lost.
*/
#define	CFG$K_LOGLINE		1792
#define	CFG$K_LOGCTL		160		/* the text of the message itself, the line and column	*/
#define	CFG$K_LOGHEAD		64		/* a long file name: its first octets kept, then its end */
#define	CFG$K_DIAGFILE		4096		/* CFG$DIAG_MESSAGE: a longer file name is cut in the middle */

static	EMSG_RECORD	s_msgtab [] = {
	$CFGREC(CFG$_NORMAL,	"NORMAL, normal successful completion"),
	$CFGREC(CFG$_SYNTAX,	"SYNTAX, syntax error: !AD" $CFGPOS),
	$CFGREC(CFG$_UNTERM,	"UNTERM, unterminated !AD" $CFGPOS),
	$CFGREC(CFG$_BADNUM,	"BADNUM, bad number !AD" $CFGPOS),
	$CFGREC(CFG$_BADESC,	"BADESC, bad escape sequence !AD" $CFGPOS),
	$CFGREC(CFG$_DUPNAME,	"DUPNAME, duplicate setting !AD" $CFGPOS),
	$CFGREC(CFG$_MIXARRAY,	"MIXARRAY, array element !AD is not of the type of the first" $CFGPOS),
	$CFGREC(CFG$_INCLUDE,	"INCLUDE, cannot include !AD" $CFGPOS),
	$CFGREC(CFG$_INCDEPTH,	"INCDEPTH, include files nested too deep: !AD" $CFGPOS),
	$CFGREC(CFG$_INCLOOP,	"INCLOOP, file includes itself: !AD" $CFGPOS),
	$CFGREC(CFG$_OPENIN,	"OPENIN, cannot open !AD, errno=!SL"),
	$CFGREC(CFG$_READERR,	"READERR, error reading !AD, errno=!SL"),
	$CFGREC(CFG$_WRITERR,	"WRITERR, error writing !AD, errno=!SL"),
	$CFGREC(CFG$_NOTFOUND,	"NOTFOUND, no setting on the path"),
	$CFGREC(CFG$_BADPATH,	"BADPATH, malformed path"),
	$CFGREC(CFG$_TYPE,	"TYPE, the setting is of another type"),
	$CFGREC(CFG$_EXISTS,	"EXISTS, a setting of that name exists already"),
	$CFGREC(CFG$_BADNAME,	"BADNAME, not a valid setting name"),
	$CFGREC(CFG$_BADARG,	"BADARG, bad argument"),
	$CFGREC(CFG$_NOMEM,	"NOMEM, memory allocation failure"),
	$CFGREC(CFG$_TOOBIG,	"TOOBIG, !AD is too big" $CFGPOS),
	$CFGREC(CFG$_INCTWICE,	"INCTWICE, file included a second time: !AD" $CFGPOS),
	$CFGREC(CFG$_BROKEN,	"BROKEN, the tree comes from a failed parse"),
	$CFGREC(CFG$_INVALID,	"INVALID, the configuration does not match its schema"),
	$CFGREC(CFG$_VTYPE,	"VTYPE, wrong type: !AD" $CFGPOS),
	$CFGREC(CFG$_RANGE,	"RANGE, out of range: !AD" $CFGPOS),
	$CFGREC(CFG$_LENGTH,	"LENGTH, wrong length: !AD" $CFGPOS),
	$CFGREC(CFG$_COUNT,	"COUNT, wrong number of elements: !AD" $CFGPOS),
	$CFGREC(CFG$_BADKWD,	"BADKWD, not an allowed value: !AD" $CFGPOS),
	$CFGREC(CFG$_BADADDR,	"BADADDR, not a valid address: !AD" $CFGPOS),
	$CFGREC(CFG$_REQUIRED,	"REQUIRED, missing setting: !AD" $CFGPOS),
	$CFGREC(CFG$_UNKNOWN,	"UNKNOWN, unknown setting: !AD" $CFGPOS),
	$CFGREC(CFG$_DUPKEY,	"DUPKEY, duplicate key: !AD" $CFGPOS),
	$CFGREC(CFG$_CHECK,	"CHECK, !AD" $CFGPOS),
	$CFGREC(CFG$_DEPRECATED, "DEPRECATED, setting no longer in use: !AD" $CFGPOS),
	$CFGREC(CFG$_MOREERRS,	"MOREERRS, !UL more diagnostic!%S not kept"),
	$CFGREC(CFG$_BADSCHEMA,	"BADSCHEMA, the schema is wrong"),
	$CFGREC(CFG$_CORRECT,	"CORRECT, !AZ is correct: !UL setting!%S, UUID !%U"),
	$CFGREC(CFG$_IDENTICAL,	"IDENTICAL, no differences between !AZ and !AZ"),
	$CFGREC(CFG$_DIFFERENT,	"DIFFERENT, !UL difference!%S between !AZ and !AZ"),
	$CFGREC(CFG$_NOSETTING,	"NOSETTING, no setting !AZ in !AZ"),
	$CFGREC(CFG$_MODIFIED,	"MODIFIED, !AZ set in !AZ"),
	$CFGREC(CFG$_DELETED,	"DELETED, !AZ deleted from !AZ"),
	$CFGREC(CFG$_CANTSET,	"CANTSET, cannot change !AZ in !AZ"),
	$CFGREC(CFG$_OPENOUT,	"OPENOUT, cannot create !AZ, errno=!SL"),
	$CFGREC(CFG$_INCMODIFIED, "INCMODIFIED, a change in an included file cannot go into another file"),
	$CFGREC(CFG$_ARGLONG,	"ARGLONG, argument !UL is longer than !UL octets"),
	$CFGREC(CFG$_SKIPPED,	"SKIPPED, !UL bad setting!%S skipped"),
	$CFGREC(CFG$_FALLBACK,	"FALLBACK, the value of the setting is not usable, the program takes its default"),
	$CFGREC(CFG$_NOMORE,	"NOMORE, no more diagnostics in the tree"),
	$CFGREC(CFG$_TRUNCATED,	"TRUNCATED, the text is cut to the size of the buffer, the cut is marked"),
	$CFGREC(CFG$_SCHEMAENT,	"SCHEMAENT, wrong entry of the schema: !AD")
	};

static	EMSG_RECORD_DESC	s_msgdsc = {
	.msgnr		= (unsigned) $ARRSZ(s_msgtab),
	.facno		= CFG$K_FACNO,
	.msgrec		= s_msgtab,
	.facname	= __FAC__
	};



/*
**  DESCRIPTION: Register the message catalogue of the facility.
**
**  RETURNS:
**	STS$K_SUCCESS	- registered;
**	STS$K_WARN	- registered already (not an error)
*/
unsigned	cfg$inimsg	(void)
{
	return	__util$inimsg(&s_msgdsc);
}



/*
**  DESCRIPTION: The slot of the record for a new diagnostic.  When the record is full, an error
**		takes the place of the last warning kept (the warning is counted as dropped): the
**		warnings of CFG$M_FALLBACK settings must not hide the error that refuses a file.
**
**  RETURNS:
**	the slot, zeroed; NULL - nothing is kept (counted)
*/
static CFG$ERR *	s_slot	(
		CFG$TREE	*a_tree,
		unsigned	a_sts
			)
{
CFG$ERR	*l_err;
int	l_iserr = ($SEV(a_sts) == STS$K_ERROR) || ($SEV(a_sts) == STS$K_FATAL);

	if ( a_tree->nerr >= CFG$K_MAXERRS )
		{
		int	l_w = -1;

		for ( int i = (int) a_tree->nerr - 1; l_iserr && (i >= 0) && (l_w < 0); i-- )
			if ( ($SEV(a_tree->err[i].sts) != STS$K_ERROR) && ($SEV(a_tree->err[i].sts) != STS$K_FATAL) )
				l_w = i;

		a_tree->ndropped++;

		if ( l_w < 0 )
			{
			if ( l_iserr )
				a_tree->ndroperrs++;

			return	NULL;
			}

		/* The warning goes, the rest keeps its order, the error comes last */
		free(a_tree->err[l_w].heap);
		memmove(&a_tree->err[l_w], &a_tree->err[l_w + 1], (a_tree->nerr - (uint32_t) l_w - 1) * sizeof(CFG$ERR));
		a_tree->nerr--;
		}

	l_err = &a_tree->err[a_tree->nerr++];
	memset(l_err, 0, sizeof(CFG$ERR));

	return	l_err;
}



/*
**  DESCRIPTION: Where to cut a text that has to go into A_ROOM octets with the mark "... (N more
**		octets)" after it.  The cut is where a UTF-8 character begins and never inside a mark
**		that is in the text already (a path cut in the middle, a value shortened): it goes
**		back to the beginning of such a mark.  N counts the octets of the text left out - but
**		for a mark left out, the octets it stood for and not the octets of the mark itself -
**		and the octets lost before (A_MORE).  So N + the N of the marks kept is the count of all
**		that is not shown.
**
**  INPUTS:
**	a_text,a_len:	the text
**	a_cut,a_ncut:	the marks in it, in its order
**	a_more:		octets lost after its end before (a buffer that was too small): with them the
**			mark is put even when the text fits
**	a_room:		room for the text kept and the mark (CFG$K_MARKSZ at least)
**
**  OUTPUTS:
**	a_mark:		the mark, CFG$K_MARKSZ octets of room; a_marklen - its length (0 - no cut)
**	a_nkept:	the marks of A_CUT that stay (the first ones)
**	a_n:		N of the mark
**
**  RETURNS:
**	the octets of the text kept
*/
uint32_t	cfg$$endcut	(
	const	char		*a_text,
		uint32_t	a_len,
	const	CFG$CUT		*a_cut,
		uint32_t	a_ncut,
		uint64_t	a_more,
		uint32_t	a_room,
		char		*a_mark,
		uint32_t	*a_marklen,
		uint32_t	*a_nkept,
		uint32_t	*a_n
			)
{
fao_desc_t	l_dsc = { CFG$K_MARKSZ, 0, 0, a_mark };
unsigned short	l_mlen = 0;
uint64_t	l_n = a_more + a_len;
uint32_t	l_keep;

	*a_marklen = *a_n = 0;
	*a_nkept = a_ncut;

	if ( !a_more && (a_len <= a_room) )
		return	a_len;

	/* Room for the mark as long as it can be for this text, the rest is text */
	for ( uint32_t i = 0; i < a_ncut; i++ )
		l_n += a_cut[i].lost;

	$FAO(s_markfao, &l_mlen, &l_dsc, (l_n > UINT32_MAX) ? UINT32_MAX : (uint32_t) l_n);
	l_keep = (a_room > l_mlen) ? a_room - l_mlen : 0;

	if ( l_keep >= a_len )
		l_keep = a_len;
	else	while ( l_keep && ((a_text[l_keep] & 0xC0) == 0x80) )		/* Not in the middle of a UTF-8 character */
			l_keep--;

	/* Not inside a mark: the marks are in the order of the text, a cut only goes back */
	for ( uint32_t i = 0; i < a_ncut; i++ )
		if ( (a_cut[i].beg < l_keep) && (a_cut[i].beg + a_cut[i].len > l_keep) )
			l_keep = a_cut[i].beg;

	l_n = (a_len - l_keep) + a_more;

	for ( uint32_t i = 0; i < a_ncut; i++ )
		if ( a_cut[i].beg + a_cut[i].len > l_keep )
			{
			l_n = l_n - a_cut[i].len + a_cut[i].lost;

			if ( *a_nkept > i )
				*a_nkept = i;
			}

	*a_n = (l_n > UINT32_MAX) ? UINT32_MAX : (uint32_t) l_n;
	l_mlen = 0;
	$FAO(s_markfao, &l_mlen, &l_dsc, *a_n);
	*a_marklen = l_mlen;

	return	l_keep;
}



/*
**  DESCRIPTION: Record a diagnostic in the tree: the detail up to CFG$K_MAXDIAGTXT octets, a longer
**		one cut with the mark "... (N more octets)" before its tail (A_IN->SFX).  A detail
**		over CFG$K_ERRINL octets goes into the heap; when malloc fails, it is cut to the
**		record itself - marked the same way, never silently.  The marks are kept in CUT, MORE
**		is the sum of their N.
**
**  INPUTS:
**	a_tree:		the tree; NULL - nothing to do
**	a_in:		the diagnostic
**
**  IMPLICIT OUTPUTS:
**	a record in ERR of the tree; past CFG$K_MAXERRS the diagnostic is dropped (counted, S_SLOT)
**
**  RETURNS:
**	a_in->sts - so that the caller may return it at once
*/
unsigned	cfg$$record	(
		CFG$TREE	*a_tree,
	const	CFG$ERRIN	*a_in
			)
{
CFG$ERR		*l_err;
char		l_mark[CFG$K_MARKSZ], *l_txt;
uint32_t	l_keep, l_n, l_mlen, l_flen, l_nkept, l_len = (a_in->len > CFG$K_MAXFILE) ? CFG$K_MAXFILE : (uint32_t) a_in->len;
uint64_t	l_more = a_in->more + (a_in->len - l_len), l_sum = 0;

	if ( !a_tree || !(l_err = s_slot(a_tree, a_in->sts)) )
		return	a_in->sts;

	l_keep = cfg$$endcut(a_in->text, l_len, a_in->cut, a_in->ncut, l_more, CFG$K_MAXDIAGTXT - a_in->sfxlen, l_mark, &l_mlen, &l_nkept, &l_n);
	l_flen = l_keep + l_mlen + a_in->sfxlen;

	if ( (l_flen > CFG$K_ERRINL) && !(l_err->heap = malloc(l_flen + 1)) )
		{
		l_keep = cfg$$endcut(a_in->text, l_len, a_in->cut, a_in->ncut, l_more, CFG$K_ERRINL - a_in->sfxlen, l_mark, &l_mlen, &l_nkept, &l_n);
		l_flen = l_keep + l_mlen + a_in->sfxlen;
		}

	l_txt = $CFG_ERRTEXT(l_err);
	memcpy(l_txt, a_in->text, l_keep);
	memcpy(l_txt + l_keep, l_mark, l_mlen);

	if ( a_in->sfxlen )
		memcpy(l_txt + l_keep + l_mlen, a_in->sfx, a_in->sfxlen);

	l_txt[l_flen] = '\0';					/* for a debugger and the tests		*/

	/* The marks: those of the text that stay, the one of this cut */
	for ( uint32_t i = 0; i < l_nkept; i++ )
		{
		l_err->cut[l_err->ncut++] = a_in->cut[i];
		l_sum += a_in->cut[i].lost;
		}

	if ( l_mlen )
		{
		l_err->cut[l_err->ncut].beg = l_keep;
		l_err->cut[l_err->ncut].len = l_mlen;
		l_err->cut[l_err->ncut++].lost = l_n;
		l_sum += l_n;
		}

	l_err->sts = a_in->sts;
	l_err->srcno = (uint16_t) a_in->srcno;
	l_err->haspos = (uint16_t) !!a_in->haspos;
	l_err->line = a_in->line;
	l_err->col = a_in->col;
	l_err->err = a_in->err;
	l_err->len = l_flen;
	l_err->more = (l_sum > UINT32_MAX) ? UINT32_MAX : (uint32_t) l_sum;
	l_err->node = a_in->node;

	/* The path and the value - as far as the cut has left them */
	if ( (l_err->haspath = (uint16_t) !!a_in->haspath) )
		l_err->pathlen = (a_in->pathlen < l_keep) ? a_in->pathlen : l_keep;

	if ( a_in->hasval && (a_in->vbeg + a_in->vlen <= l_keep) )
		{
		l_err->hasval = 1;
		l_err->vbeg = a_in->vbeg;
		l_err->vlen = a_in->vlen;
		}

	return	a_in->sts;
}



/*
**  DESCRIPTION: Shorten a text in the middle to a limit - its beginning and its end stay (the end of
**		a path names the setting, the end of a file name names the file): "<head>... (N more
**		octets) ...<tail>", N the octets left out.  Cut where UTF-8 characters begin.
**
**  INPUTS:
**	a_src,a_len:	the text
**	a_limit:	the most octets of the result (CFG$K_MARKSZ + 8 at least)
**	a_head:		octets of the beginning to keep (less when the limit is tight)
**
**  OUTPUTS:
**	a_out:		the result, A_LIMIT octets of room; not zero-terminated
**	a_cut:		the mark in the result: where, its length, the octets left out (LOST 0 - the
**			text is whole, no mark)
**
**  RETURNS:
**	the length of the result
*/
uint32_t	cfg$$cutmid	(
	const	char		*a_src,
		uint32_t	a_len,
		uint32_t	a_limit,
		uint32_t	a_head,
		char		*a_out,
		CFG$CUT		*a_cut
			)
{
char		l_mark[CFG$K_MARKSZ + 8];
fao_desc_t	l_dsc = $FAO_DESC(l_mark);
unsigned short	l_mlen = 0;
uint32_t	l_head, l_tail, l_room;

	memset(a_cut, 0, sizeof(CFG$CUT));

	if ( a_len <= a_limit )
		{
		memcpy(a_out, a_src, a_len);
		return	a_len;
		}

	/* The mark as long as it can be for this text: N < A_LEN */
	$FAO(s_midfao, &l_mlen, &l_dsc, a_len);
	l_room = (a_limit > l_mlen) ? a_limit - l_mlen : 0;
	l_head = (a_head < l_room / 2) ? a_head : l_room / 2;

	while ( l_head && ((a_src[l_head] & 0xC0) == 0x80) )		/* Not in the middle of a UTF-8 character */
		l_head--;

	l_tail = a_len - (l_room - l_head);

	while ( (l_tail < a_len) && ((a_src[l_tail] & 0xC0) == 0x80) )
		l_tail++;

	a_cut->lost = l_tail - l_head;
	l_mlen = 0;
	$FAO(s_midfao, &l_mlen, &l_dsc, a_cut->lost);
	a_cut->beg = l_head;
	a_cut->len = l_mlen;

	memcpy(a_out, a_src, l_head);
	memcpy(a_out + l_head, l_mark, l_mlen);
	memcpy(a_out + l_head + l_mlen, a_src + l_tail, a_len - l_tail);

	return	l_head + l_mlen + (a_len - l_tail);
}



/*
**  DESCRIPTION: Forget the diagnostics of the tree from one on (their texts in the heap are freed).
**
**  INPUTS:
**	a_tree:		the tree
**	a_from:		the first one to go; 0 - all (the counts of the dropped ones are the caller's)
*/
void	cfg$$errclear	(
		CFG$TREE	*a_tree,
		uint32_t	a_from
			)
{
	for ( uint32_t i = a_from; i < a_tree->nerr; i++ )
		{
		free(a_tree->err[i].heap);
		a_tree->err[i].heap = NULL;
		}

	if ( a_from < a_tree->nerr )
		a_tree->nerr = a_from;
}



/*
**  DESCRIPTION: Record a diagnostic of a source file in the tree.
**
**  INPUTS:
**	a_tree:		the tree
**	a_sts:		condition value, CFG$_*
**	a_srcno:	source file
**	a_line,a_col:	position, from 1
**	a_text,a_len:	the detail (over CFG$K_MAXDIAGTXT - cut, marked: CFG$$RECORD)
**
**  IMPLICIT OUTPUTS:
**	a record in ERR of the tree; past CFG$K_MAXERRS the diagnostic is dropped
**
**  RETURNS:
**	a_sts - so that the caller may return it at once
*/
unsigned	cfg$$error	(
		CFG$TREE	*a_tree,
		unsigned	a_sts,
		uint32_t	a_srcno,
		uint32_t	a_line,
		uint32_t	a_col,
	const	char		*a_text,
		size_t		a_len
			)
{
CFG$ERRIN	l_in = { .sts = a_sts, .srcno = a_srcno, .line = a_line, .col = a_col, .haspos = 1, .text = a_text, .len = a_len };

	/* No tree - a scan of a value of a path (CFG_TREE.C) - or the skip over a bad setting
	** (CFG_PARSE.C), where the lexer meets the same error again and again: nothing to record */
	if ( !a_tree || a_tree->mute )
		return	a_sts;

	return	cfg$$record(a_tree, &l_in);
}



/*
**  DESCRIPTION: Record a failure of a system call on a file (OPENIN, READERR, WRITERR).
**
**  INPUTS:
**	a_tree:		the tree
**	a_sts:		condition value
**	a_what:		file name, zero-terminated (a long one is cut, marked: CFG$$RECORD)
**	a_err:		errno
**
**  RETURNS:
**	a_sts
*/
unsigned	cfg$$syserr	(
		CFG$TREE	*a_tree,
		unsigned	a_sts,
	const	char		*a_what,
		int		a_err
			)
{
CFG$ERRIN	l_in = { .sts = a_sts, .err = a_err, .text = a_what, .len = strlen(a_what) };

	return	cfg$$record(a_tree, &l_in);
}



/*
**  DESCRIPTION: Put out the diagnostics recorded in the tree, in the order they were met.  A file
**		name that would push the position out of the line of the log is shortened in the
**		middle, marked (CFG$$CUTMID); the record keeps it whole.
**
**  INPUTS:
**	a_tree:	the tree; may be NULL - nothing to do
**
**  RETURNS:
**	STS$K_SUCCESS	- always
*/
unsigned	cfg$puterrs	(
		CFG$TREE	*a_tree
			)
{
CFG$ERR		*l_err;
const	char	*l_file;
char		l_fbuf[CFG$K_LOGLINE];
uint32_t	l_flen, l_room;
CFG$CUT		l_fcut;

	if ( !a_tree )
		return	STS$K_SUCCESS;

	for ( uint32_t i = 0; i < a_tree->nerr; i++ )
		{
		l_err = &a_tree->err[i];

		if ( !l_err->haspos )
			{
			$PUTMSG_FAO(l_err->sts, l_err->len, $CFG_ERRTEXT(l_err), l_err->err);
			continue;
			}

		l_file = (l_err->srcno < a_tree->nsrc) ? a_tree->src[l_err->srcno]->path : "?";
		l_flen = (uint32_t) strlen(l_file);

		/*
		** The position ends the line and must stay: a name of the file that would push it past the
		** end of the line of the log is shortened in the middle, "... (N more octets) ...".  The
		** detail is at most CFG$K_MAXDIAGTXT, so the name keeps some 600 octets, its end too.
		** CFG$DIAG_GET gives the name whole (FILE), CFG$DIAG_MESSAGE up to CFG$K_DIAGFILE octets.
		*/
		l_room = CFG$K_LOGLINE - CFG$K_LOGCTL - l_err->len;

		if ( l_flen > l_room )
			{
			l_flen = cfg$$cutmid(l_file, l_flen, l_room, CFG$K_LOGHEAD, l_fbuf, &l_fcut);
			l_file = l_fbuf;
			}

		$PUTMSG_FAO(l_err->sts, l_err->len, $CFG_ERRTEXT(l_err), l_flen, l_file, l_err->line, l_err->col);
		}

	if ( a_tree->ndropped )
		$PUTMSG_FAO(CFG$_MOREERRS, a_tree->ndropped);

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: How many diagnostics the tree holds, and how many bad settings a parse with
**		CFG$M_SKIPERRS skipped.
**
**  OUTPUTS:
**	a_count:	diagnostics, those not kept past CFG$K_MAXERRS too; may be NULL
**	a_skipped:	settings skipped; may be NULL
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_BADARG
*/
unsigned	cfg$errcount	(
		CFG$TREE	*a_tree,
		uint32_t	*a_count,
		uint32_t	*a_skipped
			)
{
	if ( !a_tree )
		return	CFG$_BADARG;

	if ( a_count )
		*a_count = a_tree->nerr + a_tree->ndropped;

	if ( a_skipped )
		*a_skipped = a_tree->nskipped;

	return	STS$K_SUCCESS;
}




/*
**  DESCRIPTION: How many of the diagnostics of the tree are errors and how many are warnings or
**		less - a validation with CFG$M_FALLBACK settings may have both, and only the
**		errors refuse the file.
**
**  OUTPUTS:
**	a_errors:	of severity ERROR or worse, those not kept past CFG$K_MAXERRS too; may be NULL
**	a_warnings:	the others; may be NULL
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_BADARG
*/
unsigned	cfg$diagcount	(
		CFG$TREE	*a_tree,
		uint32_t	*a_errors,
		uint32_t	*a_warnings
			)
{
uint32_t	l_errs = 0;

	if ( !a_tree )
		return	CFG$_BADARG;

	for ( uint32_t i = 0; i < a_tree->nerr; i++ )
		if ( ($SEV(a_tree->err[i].sts) == STS$K_ERROR) || ($SEV(a_tree->err[i].sts) == STS$K_FATAL) )
			l_errs++;

	if ( a_errors )
		*a_errors = l_errs + a_tree->ndroperrs;

	if ( a_warnings )
		*a_warnings = (a_tree->nerr - l_errs) + (a_tree->ndropped - a_tree->ndroperrs);

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: How many diagnostics the tree keeps (CFG$DIAG_GET gives them, from 0) and how many
**		more were met past CFG$K_MAXERRS and not kept (CFG$PUTERRS ends with MOREERRS for
**		them; CFG$DIAGCOUNT tells their severities).
**
**  INPUTS:
**	a_tree:		the tree
**
**  OUTPUTS:
**	a_count:	diagnostics kept; may be NULL
**	a_dropped:	diagnostics not kept; may be NULL
**
**  RETURNS:
**	STS$K_SUCCESS, CFG$_BADARG
*/
unsigned	cfg$diag_count	(
		CFG$TREE	*a_tree,
		uint32_t	*a_count,
		uint32_t	*a_dropped
			)
{
	if ( !a_tree )
		return	CFG$_BADARG;

	if ( a_count )
		*a_count = a_tree->nerr;

	if ( a_dropped )
		*a_dropped = a_tree->ndropped;

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: One diagnostic kept in the tree, in the order CFG$PUTERRS puts them out - its parts
**		apart: the condition value, the detail, the path and the value of a validation, the
**		file and the position, errno.
**
**  INPUTS:
**	a_tree:		the tree
**	a_idx:		from 0
**
**  OUTPUTS:
**	a_diag:		the diagnostic; its pointers are into the tree - valid until the next
**			call that records diagnostics in it (CFG$VALIDATE, CFG$WRITE, CFG$WRITE_FILE)
**			or CFG$FREE
**
**  RETURNS:
**	STS$K_SUCCESS;
**	CFG$_NOMORE	- no diagnostic A_IDX (the end of a walk);
**	CFG$_BADARG
*/
unsigned	cfg$diag_get	(
		CFG$TREE	*a_tree,
		uint32_t	a_idx,
		CFG$DIAG	*a_diag
			)
{
CFG$ERR	*l_err;

	if ( !a_tree || !a_diag )
		return	CFG$_BADARG;

	if ( a_idx >= a_tree->nerr )
		return	CFG$_NOMORE;

	l_err = &a_tree->err[a_idx];
	memset(a_diag, 0, sizeof(CFG$DIAG));

	a_diag->sts = l_err->sts;
	a_diag->text = $CFG_ERRTEXT(l_err);
	a_diag->textlen = l_err->len;
	a_diag->more = l_err->more;
	a_diag->err = l_err->err;
	a_diag->node = l_err->node;

	if ( l_err->haspath )
		{
		a_diag->path = a_diag->text;
		a_diag->pathlen = l_err->pathlen;
		}

	if ( l_err->hasval )
		{
		a_diag->value = a_diag->text + l_err->vbeg;
		a_diag->valuelen = l_err->vlen;
		}

	if ( l_err->haspos )
		{
		a_diag->file = (l_err->srcno < a_tree->nsrc) ? a_tree->src[l_err->srcno]->path : "?";
		a_diag->line = l_err->line;
		a_diag->col = l_err->col;
		}

	return	STS$K_SUCCESS;
}



/*
**  DESCRIPTION: The text of one diagnostic as CFG$PUTERRS puts it out (without the time and the
**		thread the log adds): "out of range: ports.[id=9].mtu = 99999, allowed 64..9216,
**		main.cfg line 12 column 9".  It is formatted from the same catalogue by the same $FAO.
**
**  INPUTS:
**	a_tree:		the tree
**	a_idx:		from 0
**	a_opts:		CFG$M_DIAG_PREFIX - "%CFG-E-RANGE, " in front;
**			CFG$M_DIAG_NOPOS - without ", <file> line <n> column <m>"
**	a_buf,a_bufsz:	the buffer, CFG$K_MINDIAGBUF octets at least; CFG$K_MAXDIAGMSG octets are
**			always enough (a file name over CFG$K_DIAGFILE is shortened in the middle)
**
**  OUTPUTS:
**	a_buf:		the text, zero-terminated; a text longer than the buffer is cut where a
**			UTF-8 character begins and ends in "... (N more octets)"
**	a_len:		its length without the zero; may be NULL
**
**  RETURNS:
**	STS$K_SUCCESS;
**	CFG$_TRUNCATED	- (the low bit set) the text is cut to the buffer, marked;
**	CFG$_NOMORE	- no diagnostic A_IDX;
**	CFG$_NOMEM;
**	CFG$_BADARG	- no tree, no buffer, a buffer under CFG$K_MINDIAGBUF, a condition value not
**			  of the catalogue of CFG
*/
unsigned	cfg$diag_message	(
		CFG$TREE	*a_tree,
		uint32_t	a_idx,
		uint32_t	a_opts,
		char		*a_buf,
		uint32_t	a_bufsz,
		uint32_t	*a_len
			)
{
CFG$ERR			*l_err;
const	EMSG_RECORD	*l_rec = NULL;
const	char		*l_file, *l_body, *l_d1, *l_d2;
char			l_ctl[sizeof(l_rec->text) + 1], l_mark[CFG$K_MARKSZ], *l_out, l_fbuf[CFG$K_DIAGFILE];
uint32_t		l_ctllen, l_olen, l_keep, l_mlen, l_n, l_nkept, l_ncut = 0, l_fnlen, l_doff;
size_t			l_need;
unsigned short		l_flen = 0;
fao_desc_t		l_dsc;
int			l_fas;
unsigned		l_sts = STS$K_SUCCESS;
CFG$CUT			l_cut[CFG$K_MAXCUTS + 1], l_fcut = { 0, 0, 0 };

	if ( a_buf && a_bufsz )
		a_buf[0] = '\0';

	if ( a_len )
		*a_len = 0;

	if ( !a_tree || !a_buf || (a_bufsz < CFG$K_MINDIAGBUF) )
		return	CFG$_BADARG;

	if ( a_idx >= a_tree->nerr )
		return	CFG$_NOMORE;

	l_err = &a_tree->err[a_idx];

	for ( uint32_t i = 0; (i < $ARRSZ(s_msgtab)) && !l_rec; i++ )
		if ( ((unsigned) s_msgtab[i].sts & ~0x7U) == (l_err->sts & ~0x7U) )
			l_rec = &s_msgtab[i];

	if ( !l_rec )
		return	CFG$_BADARG;			/* not a CFG$_ value: not recorded by the library */

	/* The control string: after "MNEMONIC, " unless the prefix is asked for; the position cut off */
	l_body = l_rec->text;
	l_ctllen = l_rec->textl;

	if ( !(a_opts & CFG$M_DIAG_PREFIX) )
		{
		const char	*l_c = memchr(l_body, ',', l_ctllen);

		if ( l_c && ((uint32_t) (l_c - l_body) + 2 <= l_ctllen) )
			{
			l_ctllen -= (uint32_t) (l_c + 2 - l_body);
			l_body = l_c + 2;
			}
		}

	if ( (a_opts & CFG$M_DIAG_NOPOS) && (l_ctllen >= sizeof(s_pos) - 1) && !memcmp(l_body + l_ctllen - (sizeof(s_pos) - 1), s_pos, sizeof(s_pos) - 1) )
		l_ctllen -= (uint32_t) (sizeof(s_pos) - 1);

	memcpy(l_ctl, l_body, l_ctllen);
	l_ctl[l_ctllen] = '\0';

	l_file = (l_err->srcno < a_tree->nsrc) ? a_tree->src[l_err->srcno]->path : "?";
	l_fnlen = (uint32_t) strlen(l_file);

	/* A file name over CFG$K_DIAGFILE is shortened in the middle, marked - the text stays within what
	** $FAO can make (65535 octets) and within CFG$K_MAXDIAGMSG */
	if ( l_err->haspos && !(a_opts & CFG$M_DIAG_NOPOS) && (l_fnlen > CFG$K_DIAGFILE) )
		{
		l_fnlen = cfg$$cutmid(l_file, l_fnlen, CFG$K_DIAGFILE, CFG$K_LOGHEAD, l_fbuf, &l_fcut);
		l_file = l_fbuf;
		}

	/* Room for all of it: the prefix, the control string, the detail, the file name when it is put in
	** (CFG$K_DIAGFILE at most), the numbers - some 5500 octets at most, what $FAO can make */
	l_need = 16 + l_ctllen + l_err->len + 64;

	if ( l_err->haspos && !(a_opts & CFG$M_DIAG_NOPOS) )
		l_need += l_fnlen;

	if ( l_need > 0xFFFF )
		return	CFG$_BADARG;			/* never: the parts above are bounded		*/

	if ( !(l_out = malloc(l_need)) )
		return	CFG$_NOMEM;

	l_olen = 0;

	if ( a_opts & CFG$M_DIAG_PREFIX )
		{
		memcpy(l_out, "%CFG-", 5);
		l_out[5] = s_sevc[$SEV(l_err->sts)];
		l_out[6] = '-';
		l_olen = 7;
		}

	l_dsc.dsc$w_length = (unsigned short) (l_need - l_olen);
	l_dsc.dsc$b_dtype = l_dsc.dsc$b_class = 0;
	l_dsc.dsc$a_pointer = l_out + l_olen;

	if ( !l_err->haspos )
		l_fas = $FAO(l_ctl, &l_flen, &l_dsc, l_err->len, $CFG_ERRTEXT(l_err), l_err->err);
	else if ( a_opts & CFG$M_DIAG_NOPOS )
		l_fas = $FAO(l_ctl, &l_flen, &l_dsc, l_err->len, $CFG_ERRTEXT(l_err));
	else	l_fas = $FAO(l_ctl, &l_flen, &l_dsc, l_err->len, $CFG_ERRTEXT(l_err), l_fnlen, l_file, l_err->line, l_err->col);

	/*
	** The marks in the text made: those of the detail, that of the file name.  The detail is the
	** first directive of every message of the record (!AD), the file name the second; between
	** them and before the detail there is only plain text.
	*/
	l_d1 = strchr(l_ctl, '!');

	if ( l_d1 && !memcmp(l_d1, "!AD", 3) && (1 & l_fas) )
		{
		l_doff = l_olen + (uint32_t) (l_d1 - l_ctl);

		for ( uint32_t i = 0; i < l_err->ncut; i++ )
			{
			l_cut[l_ncut] = l_err->cut[i];
			l_cut[l_ncut++].beg += l_doff;
			}

		if ( l_fcut.lost && (l_d2 = strchr(l_d1 + 3, '!')) && !memcmp(l_d2, "!AD", 3) )
			{
			l_cut[l_ncut] = l_fcut;
			l_cut[l_ncut++].beg += l_doff + l_err->len + (uint32_t) (l_d2 - l_d1 - 3);
			}
		}

	l_olen += l_flen;

	/* A control string that does not format cleanly is marked " [FAO <its status, hex>]" (the log
	** of StarLet marks it with the mnemonic of the status) */
	if ( !(1 & l_fas) && (l_olen + 24 <= l_need) )
		{
		fao_desc_t	l_xdsc = { (unsigned short) (l_need - l_olen), 0, 0, l_out + l_olen };
		unsigned short	l_xlen = 0;

		$FAO(" [FAO !XL]", &l_xlen, &l_xdsc, (unsigned) l_fas);
		l_olen += l_xlen;
		}

	/* Into the buffer of the caller: whole, or cut with the mark - N exact, the marks of the text that
	** the cut takes counted by what they stood for (CFG$$ENDCUT); CFG$K_MINDIAGBUF leaves room for it */
	l_keep = cfg$$endcut(l_out, l_olen, l_cut, l_ncut, 0, a_bufsz - 1, l_mark, &l_mlen, &l_nkept, &l_n);

	if ( l_mlen )
		l_sts = CFG$_TRUNCATED;

	memcpy(a_buf, l_out, l_keep);
	memcpy(a_buf + l_keep, l_mark, l_mlen);
	l_keep += l_mlen;
	a_buf[l_keep] = '\0';
	free(l_out);

	if ( a_len )
		*a_len = l_keep;

	return	l_sts;
}
