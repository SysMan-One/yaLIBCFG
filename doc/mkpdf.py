#!/usr/bin/env python3
"""
**++
**  FACILITY:		yaLIBCFG - configuration trees in the libconfig syntax
**
**  MODULE:		doc/mkpdf.py
**
**  ABSTRACT:		Renders the Programmer's Manual of the library as PDF from its markdown source.
**
**			The manual is in three parts and four appendixes: a part is a level-one heading,
**			a chapter, a routine of the reference and a command of the utility are level two,
**			a section is level three. The document is therefore divided at the part, a routine
**			opens a page of its own, as in an OpenVMS reference manual, and the appendixes are
**			gathered under a part of their own.
**
**			The identification block of the title page is lifted out into metadata, and the
**			notice under it goes on the back of the title page.
**
**			A message of Appendix A is a line in bold with its Explanation and User Action under
**			it; it is made a definition list, which sets it as the message entries of an
**			OpenVMS manual are set.
**
**			The faces are named explicitly: the template of pandoc otherwise reaches for
**			Latin Modern, which not every installation of TeX carries, and the DejaVu family
**			is present everywhere a modern system is. A dollar sign is everywhere in the
**			names of the library and would otherwise open mathematics in LaTeX, so that
**			extension of the markdown reader is turned off.
**
**			Taken from the renderer of the manuals of StarLet (MSCP-Hub, BATCH before it).
**
**  AUTHOR:		StarLet Squad and Ruslan R. Laishev (AKA: BadAss SysMan)
**
**  CREATION DATE:	24-NOV-2026
**
**  MODIFICATION HISTORY:
**
**		24-NOV-2026	RRL	X.01-05 : Initial revision, from the renderer of StarLet.
**
**--
"""

import re
import subprocess
import sys
import tempfile
from pathlib import Path

#  The reader: markdown without the extensions that would take a dollar sign for mathematics
READER = "markdown-tex_math_dollars-tex_math_single_backslash-raw_tex"

#  A manual exists in two languages, and each names its divisions and its title page in its own
#  words. Both vocabularies are recognized so that one renderer serves both.
#  The names of the appendixes, in both languages, and of the part that gathers them
APPENDIX = r"Appendix [A-Z]\.|Приложение [A-Z]\."
APPENDIXES = { "en": "Appendixes", "ru": "Приложения" }

LABELS = {
	"order number":		"order",
	"software version":	"version",
	"revision/update":	"revision",
	"date":			"date",
	"\u043d\u043e\u043c\u0435\u0440 \u0438\u0437\u0434\u0430\u043d\u0438\u044f":	"order",
	"\u0432\u0435\u0440\u0441\u0438\u044f \u043f\u0440\u043e\u0433\u0440\u0430\u043c\u043c\u044b":	"version",
	"\u043f\u0440\u0430\u0432\u043a\u0430":	"revision",
	"\u0434\u0430\u0442\u0430":			"date",
	"num\u00e9ro de commande":	"order",
	"version du logiciel":	"version",
	"r\u00e9vision":		"revision",
}

#  Preamble. The manual is set in a serif face with monospace for everything the reader would type,
#  a running head carrying the chapter, and the identification of the software in the foot.
PREAMBLE = r"""
\usepackage{fancyhdr}
\usepackage{titlesec}
\usepackage{needspace}

\pagestyle{fancy}
\fancyhf{}
\fancyhead[L]{\small\nouppercase{\leftmark}}
\fancyhead[R]{\small\thepage}
\fancyfoot[L]{\footnotesize %(facility)s %(version)s}
\fancyfoot[R]{\footnotesize %(kind)s}
\renewcommand{\headrulewidth}{0.4pt}
\renewcommand{\footrulewidth}{0.4pt}

\fancypagestyle{plain}{%%
	\fancyhf{}%%
	\fancyfoot[L]{\footnotesize %(facility)s %(version)s}%%
	\fancyfoot[R]{\footnotesize %(kind)s}%%
	\renewcommand{\headrulewidth}{0pt}%%
	\renewcommand{\footrulewidth}{0.4pt}}

%%  A chapter, a routine and a command open a page of their own (the report class does it); the
%%  title stands without the word "Chapter", the number is part of it
\titleformat{\chapter}[block]{\normalfont\LARGE\bfseries\raggedright}{}{0pt}{}[\vspace{1ex}\titlerule]
\titlespacing*{\chapter}{0pt}{0pt}{3ex}
\titleformat{\section}{\normalfont\Large\bfseries\raggedright}{}{0pt}{}

%%  A long line of code is folded at the margin instead of running off the page; the plain verbatim
%%  of an example is the folding Verbatim of fvextra too
\usepackage{fvextra}
\RecustomVerbatimEnvironment{verbatim}{Verbatim}{breaklines,breakanywhere,fontsize=\footnotesize}
\DefineVerbatimEnvironment{Highlighting}{Verbatim}{breaklines,breakanywhere,commandchars=\\\{\}}
\fvset{breaklines=true,breakanywhere=true}

%%  A message entry, as in an OpenVMS manual: the message in bold on a line of its own, the
%%  Explanation and the User Action indented under it
\usepackage{enumitem}
\setlist[description]{style=nextline,leftmargin=2em,itemsep=1ex}

%%  A section keeps its title with its first lines
\titlespacing*{\section}{0pt}{2ex plus 1ex minus .2ex}{1ex plus .2ex}
"""


def split_title(text):
	"""Lift the title page out of the body and return it as metadata."""
	lines = text.split("\n")
	meta = {}

	m = re.match(r"^# (.+)$", lines[0])
	meta["title"] = m.group(1) if m else "yaLIBCFG"

	for line in lines[1:12]:
		m = re.match(r"^## (.+)$", line)

		if m:
			meta["kind"] = m.group(1)
			break

	#  An indented line that is not a field of the identification block is the notice - the copyright
	#  and the terms - which goes on the back of the title page; a blank line ends a paragraph of it
	notice = [""]

	for line in lines[:30]:
		if line.strip() == "---":
			break

		m = re.match(r"^\s{4}(\S[^:]*):\s+(.+?)\s*$", line)
		key = LABELS.get(m.group(1).strip().lower()) if m else None

		if key:
			meta[key] = m.group(2)
		elif m:
			continue
		elif line.startswith("    "):
			notice[-1] = (notice[-1] + " " + line.strip()).strip()
		elif not line.strip() and notice[-1]:
			notice.append("")

	meta["notice"] = [para for para in notice if para]

	#  The body starts after the rule that closes the title page
	for i, line in enumerate(lines):
		if line.strip() == "---" and i > 3:
			return meta, "\n".join(lines[i + 1:])

	return meta, text


def back_of_title(paras):
	"""The notice as LaTeX: at the foot of a page of its own, after the title page."""
	SPECIAL = { "\\": r"\textbackslash{}", "&": r"\&", "%": r"\%", "$": r"\$", "#": r"\#",
			"_": r"\_", "{": r"\{", "}": r"\}", "~": r"\textasciitilde{}", "^": r"\textasciicircum{}" }

	text = "\n\n".join("\\noindent " + "".join(SPECIAL.get(c, c) for c in para).replace("(C)", r"\copyright{}")
			for para in paras)

	return "\\thispagestyle{empty}\n\\vspace*{\\fill}\n{\\small\n%s\n}\n\\clearpage\n" % text


def structure(text, lang):
	"""Demote each appendix to a chapter under a part of its own, and drop the rules."""
	out = []
	fence = False
	inapp = False

	for line in text.split("\n"):
		if line.startswith("```"):
			fence = not fence
		elif not fence:
			if line.strip() == "---":
				#  A rule between entries is a page break, which the opening of the entry provides
				continue

			if re.match(r"^# (%s)" % APPENDIX, line):
				if not inapp:
					out += ["# %s {.unnumbered}" % APPENDIXES[lang], ""]
					inapp = True

				line = "#" + line
			elif inapp and re.match(r"^#{2,} ", line):
				line = "#" + line

		out.append(line)

	return "\n".join(out)


def messages(text):
	"""Make a message - a line in bold, its Explanation and User Action under it - a definition list."""
	text = re.sub(r"^(\*\*[A-Z][^\n]*)\n(\*(?:Explanation|Пояснение|User Action|Действия пользователя):\*)", r"\1\n\n:   \2", text, flags=re.M)

	return re.sub(r"(?<!:  )[ \n](\*(?:User Action|Действия пользователя):\*)", r"\n\n    \1", text)


def stars(text):
	"""Keep the star of a family of names (CFG$GET_*, CFG$SET*) and the underscore of a condition
	value (CFG$_FALLBACK) from opening an emphasis.

	In code - a fence or a span between backquotes - the star is left alone."""
	out = []
	fence = False

	for line in text.split("\n"):
		if line.startswith("```"):
			fence = not fence
		elif not fence:
			parts = line.split("`")
			parts[::2] = [re.sub(r"(\b[A-Z]+\$[A-Z0-9_]*)\*(?!\*)", r"\1\\*", p).replace("$_", "$\\_") for p in parts[::2]]
			line = "`".join(parts)

		out.append(line)

	return "\n".join(out)


def widths(text):
	"""Give the columns of a wide table widths after what they hold.

	A pipe table wider than the page gets its widths from the dashes of its separator line, and
	the source writes them all alike: a long Description is then squeezed into a fifth of the page
	beside four short columns. The dashes are redrawn here after the longest cell of each column."""
	lines = text.split("\n")
	i = 0

	while i < len(lines) - 1:
		if lines[i].startswith("|") and re.match(r"^\|(\s*:?-+:?\s*\|)+\s*$", lines[i + 1]):
			j = i + 2

			while j < len(lines) and lines[j].startswith("|"):
				j += 1

			rows = [[c.strip() for c in l.strip().strip("|").split("|")] for l in [lines[i]] + lines[i + 2:j]]

			if max(len(l) for l in lines[i:j]) > 72:
				n = len(rows[0])
				cells = [[r[k] if k < len(r) else "" for r in rows] for k in range(n)]

				#  A column is never narrower than its longest word, so that no word runs into
				#  the next column; what the line of about a hundred characters has left over
				#  goes to the columns after how much more they would take. Capitals and the
				#  faces of the text are wider than a character of the source, hence the slack.
				least = [1.6 * max(len(w) for c in col for w in (c.split() or [""])) + 3 for col in cells]
				want = [max(1.1 * max(len(c) for c in col) + 3, l) for col, l in zip(cells, least)]
				spare = 110 - sum(least)
				more = sum(w - l for w, l in zip(want, least)) or 1
				dash = [int(l + max(spare, 0) * (w - l) / more) if sum(want) > 110 else int(w)
						for w, l in zip(want, least)]
				lines[i + 1] = "|" + "|".join("-" * max(d, 3) for d in dash) + "|"

			i = j
		else:
			i += 1

	return "\n".join(lines)


def build(src, out):
	text = Path(src).read_text(encoding="utf-8")
	meta, body = split_title(text)

	#  The language of a manual is marked by the suffix of its name, and is handed to the typesetter
	#  so that it hyphenates and names its table of contents accordingly. A fourth language costs a
	#  line of the table.
	SUFFIXES = { "_ru": "ru" }

	lang = "en"

	for suffix, code in SUFFIXES.items():
		if suffix in Path(src).stem:
			lang = code
			break

	body = widths(messages(stars(structure(body, lang))))

	with tempfile.TemporaryDirectory() as tmp:
		hdr = Path(tmp) / "preamble.tex"
		hdr.write_text(PREAMBLE % {
				"facility": "yaLIBCFG",
				"version": meta.get("version", "").replace("yaLIBCFG ", ""),
				"kind": meta.get("kind", "")}, encoding="utf-8")

		back = Path(tmp) / "back.tex"
		back.write_text(back_of_title(meta["notice"]) if meta["notice"] else "", encoding="utf-8")

		md = Path(tmp) / "body.md"
		md.write_text(body, encoding="utf-8")

		cmd = [
			"pandoc", "-f", READER, "-o", out,
			"--pdf-engine=xelatex",
			"--toc", "--toc-depth=2",
			"--top-level-division=part",
			"--no-highlight",
			"--tab-stop=8",
			"-V", "documentclass=report",
			"-V", "papersize=a4",
			"-V", "geometry:margin=20mm",
			"-V", "fontsize=10pt",
			"-V", "mainfont=DejaVu Serif",
			"-V", "sansfont=DejaVu Sans",
			"-V", "monofont=DejaVu Sans Mono",
			"-V", "monofontoptions=Scale=0.85",
			#  The template reaches for Latin Modern when no font package is named, and not
			#  every installation of TeX carries it. Naming one that is always present keeps
			#  the template off that path; the faces themselves come from fontspec above.
			"-V", "fontfamily=charter",
			"-V", "colorlinks=true",
			"-V", "linkcolor=black",
			"-V", "toccolor=black",
			"-V", "title=%s" % meta.get("title", "yaLIBCFG"),
			"-V", "subtitle=%s" % meta.get("kind", ""),
			"-V", "author=%s" % meta.get("order", ""),
			"-V", "date=%s   ***   %s" % (meta.get("version", ""), meta.get("date", "")),
			"-V", "lang=%s" % lang,
			"--include-in-header=%s" % hdr,
			"--include-before-body=%s" % back,
			str(md),
		]

		res = subprocess.run(cmd, capture_output=True, text=True)

		if res.returncode:
			sys.stderr.write(res.stdout + res.stderr)
			return 1

		if res.stderr.strip():
			sys.stderr.write(res.stderr)

	print("%%CFG-S-PDF, %s -> %s" % (src, out))

	return 0


if __name__ == "__main__":
	rc = 0

	for pair in sys.argv[1:]:
		src, _, out = pair.partition(":")
		rc |= build(src, out)

	sys.exit(rc)
