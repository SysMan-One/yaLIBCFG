/*
**  yaLIBCFG test: CFG$WRITE called more than once on one tree (TheWorks 49-131).
**
**  A change written by CFG$WRITE and then undone in the same tree must reach the file at the
**  next CFG$WRITE: the text of the tree is compared with what was written last, not with the
**  text the file had when it was read.
**
**  argv[1] - a work directory (made by CTest).
*/
#include "t_util.h"
#include <sys/stat.h>
#include <unistd.h>

static char	g_dir[512];

static void	put (const char *path, const char *txt)
{
	FILE	*f = fopen(path, "w");

	if ( !f )
		{
		fprintf(stderr, "cannot create %s\n", path);
		exit(2);
		}

	fputs(txt, f);
	fclose(f);
}

static void	expect_file (const char *path, const char *want, int line)
{
	size_t	len = 0;
	char	*got = t_readfile(path, &len);

	g_total++;

	if ( !got || strcmp(got, want) )
		{
		g_fail++;
		fprintf(stderr, "FAIL line %d: %s\n--- want\n%s--- got\n%s---\n", line, path, want, got ? got : "(none)\n");
		}

	free(got);
}

#define	EXPECTF(path, want)	expect_file(path, want, __LINE__)
#define	OK(x)			CHECK((x) & 1, "%s failed", #x)

static CFG$TREE *	load (const char *path)
{
	CFG$TREE	*t = NULL;

	if ( !(1 & cfg$parse_file(path, 0, &t)) )
		{
		fprintf(stderr, "parse of %s failed\n", path);
		cfg$puterrs(t);
		exit(2);
		}

	return t;
}

int	main (int argc, char **argv)
{
	CFG$TREE	*t;
	CFG$NODE	*r, *n, *g;
	char		f[600], inc[600];

	if ( argc < 2 )
		{
		fprintf(stderr, "usage: t_rewrite <work directory>\n");
		return 2;
		}

	snprintf(g_dir, sizeof(g_dir), "%s", argv[1]);
	mkdir(g_dir, 0755);
	snprintf(f, sizeof(f), "%s/rw.cfg", g_dir);
	snprintf(inc, sizeof(inc), "%s/rw-inc.cfg", g_dir);

	cfg$inimsg();

	/* 1. Added by the program, written, deleted, written: the file is as it was (49-131) */
	put(f, "a = 1;\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$add(r, "b", CFG$K_TYPE_INT, &n)); OK(cfg$set_int(n, "", 7));
	OK(cfg$write(t));
	EXPECTF(f, "a = 1;\nb = 7;\n");
	OK(cfg$delete(n));
	OK(cfg$write(t));
	EXPECTF(f, "a = 1;\n");
	cfg$free(t);

	/* 2. A setting of the file deleted, written, then added back with the same value: it is
	**    in the file again (the text equals the text read, but not the one written) */
	put(f, "a = 1;\nb = 2;\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$lookup(r, "b", &n)); OK(cfg$delete(n));
	OK(cfg$write(t));
	EXPECTF(f, "a = 1;\n");
	OK(cfg$add(r, "b", CFG$K_TYPE_INT, &n)); OK(cfg$set_int(n, "", 2));
	OK(cfg$write(t));
	EXPECTF(f, "a = 1;\nb = 2;\n");
	cfg$free(t);

	/* 3. A value changed, written, changed back to what the file had: written again */
	put(f, "a = 1;\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$set_int(r, "a", 5));
	OK(cfg$write(t));
	EXPECTF(f, "a = 5;\n");
	OK(cfg$set_int(r, "a", 1));
	OK(cfg$write(t));
	EXPECTF(f, "a = 1;\n");
	cfg$free(t);

	/* 4. A subtree added, written, deleted, written */
	put(f, "a = 1;\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$add(r, "g", CFG$K_TYPE_GROUP, &g));
	OK(cfg$add(g, "x", CFG$K_TYPE_INT, &n)); OK(cfg$set_int(n, "", 3));
	OK(cfg$add(g, "y", CFG$K_TYPE_STRING, &n)); OK(cfg$set_string(n, "", "z", 1));
	OK(cfg$write(t));
	{
	CFG$TREE	*t2 = load(f);
	int32_t		v = 0;

	OK(cfg$root(t2, &n)); OK(cfg$get_int(n, "g.x", &v));
	CHECK(v == 3, "g.x = %d after the first write", (int) v);
	cfg$free(t2);
	}
	OK(cfg$delete(g));
	OK(cfg$write(t));
	EXPECTF(f, "a = 1;\n");
	cfg$free(t);

	/* 5. A subtree of the file deleted, written, a new one of the same name added, written */
	put(f, "a = 1;\ng = { x = 3; };\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$lookup(r, "g", &g)); OK(cfg$delete(g));
	OK(cfg$write(t));
	EXPECTF(f, "a = 1;\n");
	OK(cfg$add(r, "g", CFG$K_TYPE_GROUP, &g));
	OK(cfg$add(g, "x", CFG$K_TYPE_INT, &n)); OK(cfg$set_int(n, "", 3));
	OK(cfg$write(t));
	{
	CFG$TREE	*t2 = load(f);
	int32_t		v = 0;

	OK(cfg$root(t2, &n)); OK(cfg$get_int(n, "g.x", &v));
	CHECK(v == 3, "g.x = %d after the re-add", (int) v);
	cfg$free(t2);
	}
	cfg$free(t);

	/* 6. A list element with a key: deleted, written, re-added with the same key, written */
	put(f, "ports = ( { id = 1; }, { id = 2; } );\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$lookup(r, "ports.[id=2]", &n)); OK(cfg$delete(n));
	OK(cfg$write(t));
	EXPECTF(f, "ports = ( { id = 1; } );\n");
	OK(cfg$lookup(r, "ports", &g));
	OK(cfg$add(g, NULL, CFG$K_TYPE_GROUP, &n));
	OK(cfg$add(n, "id", CFG$K_TYPE_INT, &n)); OK(cfg$set_int(n, "", 2));
	OK(cfg$write(t));
	{
	CFG$TREE	*t2 = load(f);

	OK(cfg$root(t2, &n));
	CHECK(1 & cfg$lookup(n, "ports.[id=2]", &n), "ports.[id=2] is not in the file after the re-add");
	cfg$free(t2);
	}
	cfg$free(t);

	/* 7. An included file: its change written, undone, written; the main file stays */
	put(inc, "b = 2;\n");
	put(f, "a = 1;\n@include \"rw-inc.cfg\"\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$set_int(r, "b", 9));
	OK(cfg$write(t));
	EXPECTF(inc, "b = 9;\n");
	OK(cfg$set_int(r, "b", 2));
	OK(cfg$write(t));
	EXPECTF(inc, "b = 2;\n");
	EXPECTF(f, "a = 1;\n@include \"rw-inc.cfg\"\n");
	cfg$free(t);

	/* 8. Nothing changed since the last write: the file is not written again (its inode stays) */
	put(f, "a = 1;\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$set_int(r, "a", 2));
	OK(cfg$write(t));
	{
	struct stat	s1, s2;

	stat(f, &s1);
	OK(cfg$write(t));
	stat(f, &s2);
	CHECK(s1.st_ino == s2.st_ino, "the file was written again with nothing changed");
	}
	EXPECTF(f, "a = 2;\n");
	cfg$free(t);

	/* 9. CFG$WRITE_FILE into the main file itself (by its name, by a link), the change undone, CFG$WRITE:
	**    the file has the text of the tree again */
	{
	char	lnk[600];

	snprintf(lnk, sizeof(lnk), "%s/rw-link.cfg", g_dir);
	unlink(lnk);
	CHECK(!symlink("rw.cfg", lnk), "symlink");

	for ( int k = 0; k < 2; k++ )
		{
		put(f, "a = 1;\n");
		t = load(f); cfg$root(t, &r);
		OK(cfg$set_int(r, "a", 5));
		OK(cfg$write_file(t, k ? lnk : f));
		EXPECTF(f, "a = 5;\n");
		OK(cfg$set_int(r, "a", 1));
		OK(cfg$write(t));
		EXPECTF(f, "a = 1;\n");
		cfg$free(t);
		}

	/* Into another file: the main one is not touched, CFG$WRITE then writes the change */
	snprintf(lnk, sizeof(lnk), "%s/rw-other.cfg", g_dir);
	put(f, "a = 1;\n");
	t = load(f); cfg$root(t, &r);
	OK(cfg$set_int(r, "a", 5));
	OK(cfg$write_file(t, lnk));
	EXPECTF(lnk, "a = 5;\n");
	EXPECTF(f, "a = 1;\n");
	OK(cfg$write(t));
	EXPECTF(f, "a = 5;\n");
	cfg$free(t);
	}

	printf("rewrite: %d checks, %d failed\n", g_total, g_fail);
	return g_fail ? 1 : 0;
}
