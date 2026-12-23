/* Violyx: QBE as a part of the C compiler cc instead of a program of its own (replaces main.c).
 * qbe_compile() takes the intermediate language that system/cc/chibicc/qbegen.c makes and
 * writes the assembly for the x86-64 System V ABI.
 * The rest of this folder is QBE 1.3 (https://c9x.me/compile/), MIT licence, see LICENSE. */
#include "all.h"

Target T;
char debug['Z'+1];

extern Target T_amd64_sysv;

static FILE *outf;

static void
data(Dat *d)
{
	emitdat(d, outf);
	if (d->type == DEnd)
		freeall();
}

static void
func(Fn *fn)
{
	uint n;

	T.abi0(fn);
	fillcfg(fn);
	filluse(fn);
	promote(fn);
	filluse(fn);
	ssa(fn);
	filluse(fn);
	ssacheck(fn);
	fillalias(fn);
	loadopt(fn);
	filluse(fn);
	fillalias(fn);
	coalesce(fn);
	filluse(fn);
	filldom(fn);
	ssacheck(fn);
	gvn(fn);
	fillcfg(fn);
	simplcfg(fn);
	filluse(fn);
	filldom(fn);
	gcm(fn);
	filluse(fn);
	ssacheck(fn);
	if (T.cansel) {
		ifconvert(fn);
		fillcfg(fn);
		filluse(fn);
		filldom(fn);
		ssacheck(fn);
	}
	T.abi1(fn);
	simpl(fn);
	fillcfg(fn);
	filluse(fn);
	T.isel(fn);
	fillcfg(fn);
	filllive(fn);
	fillloop(fn);
	fillcost(fn);
	spill(fn);
	rega(fn);
	fillcfg(fn);
	simpljmp(fn);
	fillcfg(fn);
	assert(fn->rpo[0] == fn->start);
	for (n=0;; n++)
		if (n == fn->nblk-1) {
			fn->rpo[n]->link = 0;
			break;
		} else
			fn->rpo[n]->link = fn->rpo[n+1];
	T.emitfn(fn, outf);
	freeall();
}

static void
dbgfile(char *fn)
{
	(void)fn;
}

int
qbe_compile(FILE *in, FILE *out)
{
	T = T_amd64_sysv;
	outf = out;
	parse(in, "cc", dbgfile, data, func);
	T.emitfin(outf);
	return 0;
}
